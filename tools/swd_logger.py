#!/usr/bin/env python3
"""Read-only SWD telemetry logger for C210 firmware.

The logger attaches to the running target without reset or halt, resolves all
required (and optional sequence/thermal diagnostic) variables from the ELF symbol table,
and samples telemetry at a fixed period (default 100 ms). It never calls
flash/erase/reset APIs.
"""

from __future__ import annotations

import argparse
import csv
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_ELF = ROOT / "build" / "release" / "c210.elf"
DEFAULT_OUT_DIR = ROOT / "captures"
DEFAULT_COMPARE_OUT_DIR = ROOT / "captures" / "compare"
DEFAULT_PACK = ROOT / "third_party" / "py32" / "pyocd" / "Puya.PY32F002A_DFP.pack"

FAULT_NAMES = {
    0: "NONE",
    1: "SEN",
    2: "OPN",
    3: "OVP",
    4: "LOV",
    5: "HOT",
    6: "TIM",
    7: "NOH",
    8: "STK",
}

KNOWN_SCENARIOS = ("5v_cold", "12v_cold", "20v_cold", "steady_60s", "quench")

# (csv key, ELF symbol, signed)
SCALAR_FIELDS = [
    ("uptime_ms", "g_dbg_uptime_ms", False),
    ("t_set_c", "g_dbg_setpoint_c", True),
    ("t_tip_c", "g_dbg_tip_c", True),
    ("t_meas_x10", "g_dbg_tip_c_x10", True),
    ("vbus_mv", "g_dbg_vbus_mv", False),
    ("avg_duty_q4", "g_dbg_avg_duty_q4", False),
    ("ctrl_out", "g_dbg_pid_out", False),
    ("max_out", "g_dbg_max_out", False),
    ("duty_target", "g_dbg_duty_target", False),
    ("duty_q4", "g_dbg_duty_q4", False),
    ("duty_cap", "g_dbg_duty_cap", False),
    ("pid_i", "g_dbg_pid_i", True),
    ("power_x10", "g_dbg_power_x10", False),
    ("r_total_mohm", "g_dbg_r_total_mohm", False),
    ("poll_ms", "g_dbg_poll_ms", False),
    ("heat_request", "g_dbg_heat_request", False),
    ("heater_on", "g_dbg_heater_on", False),
    ("sleep_active", "g_dbg_sleep_active", False),
    ("standby_active", "g_dbg_standby_active", False),
    ("boost_active", "g_dbg_boost_active", False),
    ("fault_code", "g_dbg_fault_code", False),
    ("sensor_ok", "g_dbg_sensor_ok", False),
    ("keys", "g_dbg_keys", False),
    ("menu_mode", "g_dbg_menu_mode", False),
    ("heater_duty", "g_dbg_heater_duty", False),
    ("pa3_raw", "g_dbg_pa3_raw", False),
    ("mcu_raw", "g_dbg_mcu_raw", False),
    ("power_limit_w", "g_dbg_power_limit_w", False),
    ("pid_kp", "g_dbg_pid_kp", False),
    ("pid_ki", "g_dbg_pid_ki", False),
    ("pid_kd", "g_dbg_pid_kd", False),
]

# Auto-detected if present in ELF (zero overhead on older ELFs / PID builds).
OPTIONAL_FIELDS = [
    ("ctrl_seq", "g_dbg_ctrl_seq", False),
    ("thermal_hold", "g_dbg_thermal_hold", False),
    ("thermal_over_ms", "g_dbg_thermal_over_ms", False),
    ("thermal_hold_s", "g_dbg_thermal_hold_s", False),
]

TRACE_SYMBOLS = [
    "g_trace_idx",
    "g_trace_count",
    "g_trace_temp_x10",
    "g_trace_out",
    "g_trace_duty",
    "g_trace_i",
]

CSV_COLUMNS = [
    "host_time",
    "elapsed_s",
    "uptime_ms",
    "ctrl_seq",
    "ctrl_mode",
    "t_set_c",
    "t_meas_c",
    "t_meas_x10",
    "t_tip_c",
    "vbus_mv",
    "vbus_v",
    "avg_duty_q4",
    "avg_duty",
    "ctrl_out",
    "ctrl_out_5v_norm",
    "ctrl_out_frac",
    "max_out",
    "duty_target",
    "duty_q4",
    "duty_cap",
    "state",
    "fault_code",
    "fault_name",
    "heat_request",
    "heater_on",
    "sleep_active",
    "standby_active",
    "boost_active",
    "sensor_ok",
    "pid_i",
    "power_x10",
    "power_w",
    "r_total_mohm",
    "poll_ms",
    "pid_kp",
    "pid_ki",
    "pid_kd",
    "keys",
    "menu_mode",
    "heater_duty",
    "pa3_raw",
    "mcu_raw",
    "power_limit_w",
    "thermal_hold",
    "thermal_over_ms",
    "thermal_hold_s",
]

_NM_LINE = re.compile(r"^\s*([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([A-Za-z])\s+(\S+)\s*$")


def find_nm(explicit: str | None) -> str | None:
    if explicit:
        return explicit
    exe = shutil.which("arm-none-eabi-nm")
    if exe:
        return exe
    toolchain = os.environ.get("ARM_GNU_TOOLCHAIN_DIR")
    if toolchain:
        candidate = Path(toolchain) / "bin" / "arm-none-eabi-nm"
        if candidate.is_file():
            return str(candidate)
    return None


def _load_symbols_nm(elf: Path, nm: str) -> dict[str, tuple[int, int, str]]:
    result = subprocess.run(
        [nm, "-S", "-n", str(elf)],
        check=True,
        capture_output=True,
        text=True,
    )
    symbols: dict[str, tuple[int, int, str]] = {}
    for line in result.stdout.splitlines():
        match = _NM_LINE.match(line)
        if not match:
            continue
        addr = int(match.group(1), 16)
        size = int(match.group(2), 16)
        kind = match.group(3)
        name = match.group(4)
        symbols[name] = (addr, size, kind)
    return symbols


def _load_symbols_pyelftools(elf: Path) -> dict[str, tuple[int, int, str]]:
    from elftools.elf.elffile import ELFFile
    from elftools.elf.sections import SymbolTableSection

    symbols: dict[str, tuple[int, int, str]] = {}
    with elf.open("rb") as fh:
        elffile = ELFFile(fh)
        for section in elffile.iter_sections():
            if not isinstance(section, SymbolTableSection):
                continue
            for sym in section.iter_symbols():
                name = sym.name
                if not name:
                    continue
                shndx = sym["st_shndx"]
                if shndx == "SHN_UNDEF":
                    continue
                addr = int(sym["st_value"])
                size = int(sym["st_size"])
                bind = sym["st_info"]["bind"]
                stype = sym["st_info"]["type"]
                if stype == "STT_OBJECT":
                    sec_name = ""
                    if isinstance(shndx, int):
                        sec = elffile.get_section(shndx)
                        sec_name = sec.name if sec else ""
                    if "bss" in sec_name:
                        kind = "B" if bind == "STB_GLOBAL" else "b"
                    else:
                        kind = "D" if bind == "STB_GLOBAL" else "d"
                else:
                    kind = "T" if bind == "STB_GLOBAL" else "t"
                symbols[name] = (addr, size, kind)
    return symbols


def load_symbols(elf: Path, explicit_nm: str | None) -> tuple[dict[str, tuple[int, int, str]], str]:
    if not elf.is_file():
        raise FileNotFoundError(f"ELF not found: {elf}")
    nm = find_nm(explicit_nm)
    if nm:
        try:
            return _load_symbols_nm(elf, nm), f"nm ({nm})"
        except Exception as exc:
            if explicit_nm:
                raise
            print(f"warning: arm-none-eabi-nm failed ({exc}); falling back to pyelftools", file=sys.stderr)
    try:
        return _load_symbols_pyelftools(elf), "pyelftools"
    except ImportError as exc:
        raise FileNotFoundError(
            "neither arm-none-eabi-nm nor pyelftools is available to read ELF symbols"
        ) from exc


def resolve_layout(
    symbols: dict[str, tuple[int, int, str]],
) -> tuple[list[dict[str, Any]], list[str]]:
    required = [symbol for _, symbol, _ in SCALAR_FIELDS] + TRACE_SYMBOLS
    missing = [name for name in required if name not in symbols]
    if missing:
        raise RuntimeError("missing ELF symbols: " + ", ".join(missing))

    layout: list[dict[str, Any]] = []
    optional_present: list[str] = []

    def _add(key: str, symbol: str, signed: bool) -> None:
        addr, size, kind = symbols[symbol]
        if kind not in ("b", "B", "d", "D"):
            raise RuntimeError(f"symbol {symbol} is not initialized/BSS data ({kind})")
        if size not in (1, 2, 4):
            raise RuntimeError(f"unexpected size {size} for symbol {symbol}")
        layout.append(
            {
                "key": key,
                "symbol": symbol,
                "addr": addr,
                "size": size,
                "signed": signed,
            }
        )

    for key, symbol, signed in SCALAR_FIELDS:
        _add(key, symbol, signed)
    for key, symbol, signed in OPTIONAL_FIELDS:
        if symbol in symbols:
            _add(key, symbol, signed)
            optional_present.append(symbol)
    return layout, optional_present


class TelemetryReader:
    """Cluster nearby symbols into minimal contiguous SWD block reads."""

    def __init__(self, target, layout: list[dict[str, Any]], max_gap: int = 32):
        self.target = target
        self.layout = layout
        sorted_items = sorted(layout, key=lambda it: it["addr"])
        clusters: list[tuple[int, int, list[dict[str, Any]]]] = []
        cur_start = sorted_items[0]["addr"] & ~3
        cur_end = (sorted_items[0]["addr"] + sorted_items[0]["size"] + 3) & ~3
        cur_items = [sorted_items[0]]
        for item in sorted_items[1:]:
            it_start = item["addr"] & ~3
            it_end = (item["addr"] + item["size"] + 3) & ~3
            if it_start - cur_end <= max_gap:
                cur_end = max(cur_end, it_end)
                cur_items.append(item)
            else:
                clusters.append((cur_start, cur_end, cur_items))
                cur_start, cur_end, cur_items = it_start, it_end, [item]
        clusters.append((cur_start, cur_end, cur_items))
        self.clusters = clusters

    def read(self) -> dict[str, int]:
        values: dict[str, int] = {}
        for base, end, items in self.clusters:
            raw = bytes(self.target.read_memory_block8(base, end - base))
            for item in items:
                offset = item["addr"] - base
                chunk = raw[offset : offset + item["size"]]
                if len(chunk) != item["size"]:
                    raise RuntimeError(f"short read for {item['symbol']}")
                values[item["key"]] = int.from_bytes(
                    chunk, "little", signed=item["signed"]
                )
        return values


def read_with_retry(reader: TelemetryReader, attempts: int = 3) -> dict[str, int]:
    last_error: Exception | None = None
    for _ in range(attempts):
        try:
            return reader.read()
        except Exception as exc:  # pyOCD transfer errors are transient occasionally
            last_error = exc
            time.sleep(0.02)
    assert last_error is not None
    raise last_error


def state_name(values: dict[str, int]) -> str:
    if values["heat_request"]:
        if values["standby_active"]:
            return "SBY"
        if values["boost_active"]:
            return "BST"
        return "ON"
    if values["sleep_active"]:
        return "SLP"
    return "OFF"


def build_row(
    values: dict[str, int], host_time: str, elapsed_s: float, ctrl_mode: str
) -> dict[str, str]:
    t_meas_x10 = values["t_meas_x10"]
    vbus_mv = values["vbus_mv"]
    avg_duty_q4 = values["avg_duty_q4"]
    ctrl_out = values["ctrl_out"]
    max_out = values["max_out"]
    fault_code = values["fault_code"]
    power_x10 = values["power_x10"]
    ctrl_frac = (ctrl_out / max_out) if max_out > 0 else 0.0

    return {
        "host_time": host_time,
        "elapsed_s": f"{elapsed_s:.3f}",
        "uptime_ms": str(values["uptime_ms"]),
        "ctrl_seq": str(values["ctrl_seq"]) if "ctrl_seq" in values else "",
        "ctrl_mode": ctrl_mode,
        "t_set_c": str(values["t_set_c"]),
        "t_meas_c": f"{t_meas_x10 / 10.0:.1f}",
        "t_meas_x10": str(t_meas_x10),
        "t_tip_c": str(values["t_tip_c"]),
        "vbus_mv": str(vbus_mv),
        "vbus_v": f"{vbus_mv / 1000.0:.3f}",
        "avg_duty_q4": str(avg_duty_q4),
        "avg_duty": f"{avg_duty_q4 / 19200.0:.5f}",
        "ctrl_out": str(ctrl_out),
        "ctrl_out_5v_norm": f"{ctrl_out / 1000.0:.4f}",
        "ctrl_out_frac": f"{ctrl_frac:.4f}",
        "max_out": str(max_out),
        "duty_target": str(values["duty_target"]),
        "duty_q4": str(values["duty_q4"]),
        "duty_cap": str(values["duty_cap"]),
        "state": state_name(values),
        "fault_code": str(fault_code),
        "fault_name": FAULT_NAMES.get(fault_code, f"UNK{fault_code}"),
        "heat_request": str(values["heat_request"]),
        "heater_on": str(values["heater_on"]),
        "sleep_active": str(values["sleep_active"]),
        "standby_active": str(values["standby_active"]),
        "boost_active": str(values["boost_active"]),
        "sensor_ok": str(values["sensor_ok"]),
        "pid_i": str(values["pid_i"]),
        "power_x10": str(power_x10),
        "power_w": f"{power_x10 / 10.0:.1f}",
        "r_total_mohm": str(values["r_total_mohm"]),
        "poll_ms": str(values["poll_ms"]),
        "pid_kp": str(values["pid_kp"]),
        "pid_ki": str(values["pid_ki"]),
        "pid_kd": str(values["pid_kd"]),
        "keys": str(values["keys"]),
        "menu_mode": str(values["menu_mode"]),
        "heater_duty": str(values["heater_duty"]),
        "pa3_raw": str(values["pa3_raw"]),
        "mcu_raw": str(values["mcu_raw"]),
        "power_limit_w": str(values["power_limit_w"]),
        "thermal_hold": str(values["thermal_hold"]) if "thermal_hold" in values else "",
        "thermal_over_ms": str(values["thermal_over_ms"]) if "thermal_over_ms" in values else "",
        "thermal_hold_s": str(values["thermal_hold_s"]) if "thermal_hold_s" in values else "",
    }


class CaptureStats:
    def __init__(self, has_ctrl_seq: bool):
        self.has_ctrl_seq = has_ctrl_seq
        self.samples = 0
        self.prev_uptime: int | None = None
        self.uptime_resets = 0
        self.prev_seq: int | None = None
        self.unique_steps = 0
        self.duplicate_rows = 0
        self.missed_steps = 0
        self.fault_counts: dict[str, int] = {}
        self.vbus_sum = 0.0
        self.vbus_min: int | None = None
        self.vbus_max: int | None = None
        self.t_set_values: set[int] = set()
        self.power_limit_values: set[int] = set()
        self.pid_gains: set[tuple[int, int, int]] = set()

    def update(self, values: dict[str, int]) -> None:
        self.samples += 1
        uptime = values["uptime_ms"]
        if self.prev_uptime is not None and uptime < self.prev_uptime:
            self.uptime_resets += 1
        self.prev_uptime = uptime

        if self.has_ctrl_seq and "ctrl_seq" in values:
            seq = values["ctrl_seq"] & 0xFF
            if self.prev_seq is None:
                self.unique_steps += 1
            else:
                diff = (seq - self.prev_seq) & 0xFF
                if diff == 0:
                    self.duplicate_rows += 1
                else:
                    self.unique_steps += 1
                    if diff > 1:
                        self.missed_steps += diff - 1
            self.prev_seq = seq

        fc = values["fault_code"]
        if fc != 0:
            name = FAULT_NAMES.get(fc, f"UNK{fc}")
            self.fault_counts[name] = self.fault_counts.get(name, 0) + 1

        vb = values["vbus_mv"]
        self.vbus_sum += vb
        self.vbus_min = vb if self.vbus_min is None else min(self.vbus_min, vb)
        self.vbus_max = vb if self.vbus_max is None else max(self.vbus_max, vb)

        self.t_set_values.add(values["t_set_c"])
        self.power_limit_values.add(values["power_limit_w"])
        self.pid_gains.add((values["pid_kp"], values["pid_ki"], values["pid_kd"]))

    def to_meta(
        self,
        *,
        csv_path: Path,
        elf_path: Path,
        sym_loader: str,
        ctrl_mode: str,
        scenario: str | None,
        label: str,
        period_ms: float,
        duration_s: float,
        optional_present: list[str],
    ) -> dict[str, Any]:
        elf_stat = elf_path.stat()
        elf_mtime = (
            datetime.datetime.fromtimestamp(elf_stat.st_mtime)
            .astimezone()
            .isoformat(timespec="seconds")
        )
        meta: dict[str, Any] = {
            "csv_path": str(csv_path),
            "elf_path": str(elf_path.resolve()),
            "elf_mtime": elf_mtime,
            "symbol_loader": sym_loader,
            "ctrl_mode": ctrl_mode,
            "scenario": scenario,
            "label": label,
            "period_ms": period_ms,
            "requested_duration_s": duration_s,
            "samples": self.samples,
            "optional_symbols": optional_present,
            "ctrl_seq_available": self.has_ctrl_seq,
            "unique_ctrl_seq_steps": self.unique_steps if self.has_ctrl_seq else None,
            "duplicate_rows": self.duplicate_rows if self.has_ctrl_seq else None,
            "missed_ctrl_steps": self.missed_steps if self.has_ctrl_seq else None,
            "uptime_resets": self.uptime_resets,
            "fault_events": self.fault_counts,
            "vbus_mv_min": self.vbus_min,
            "vbus_mv_max": self.vbus_max,
            "vbus_mv_mean": round(self.vbus_sum / self.samples, 1) if self.samples else None,
            "t_set_values_c": sorted(self.t_set_values),
            "power_limit_values_w": sorted(self.power_limit_values),
            "pid_gains": [
                {"kp": kp, "ki": ki, "kd": kd} for kp, ki, kd in sorted(self.pid_gains)
            ],
        }
        return meta


def sanitize_label(label: str) -> str:
    safe = re.sub(r"[^A-Za-z0-9_.-]+", "_", label).strip("_")
    return safe or "capture"


def open_session(unique_id: str | None):
    from pyocd.core.helpers import ConnectHelper

    if not DEFAULT_PACK.is_file():
        raise FileNotFoundError(f"CMSIS pack not found: {DEFAULT_PACK}")

    session = ConnectHelper.session_with_chosen_probe(
        blocking=False,
        unique_id=unique_id,
        project_dir=str(ROOT),
        target_override="py32f002ax5",
        pack=[str(DEFAULT_PACK)],
        frequency=1_000_000,
        connect_mode="attach",
        auto_unlock=False,
        resume_on_disconnect=True,
        reset_type="emulated",
        options={
            "cache.enable_memory": False,
            "cache.enable_register": False,
            "load.post_reset": "emulated",
        },
    )
    if session is None:
        raise RuntimeError("no pyOCD probe found")
    return session


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Read-only SWD telemetry logger for C210 firmware"
    )
    parser.add_argument(
        "--elf",
        type=Path,
        default=DEFAULT_ELF,
        help=f"ELF used to resolve symbols (default: {DEFAULT_ELF})",
    )
    parser.add_argument("--nm", default=None, help="path to arm-none-eabi-nm")
    parser.add_argument("--uid", default=None, help="probe unique ID substring")
    parser.add_argument(
        "--scenario",
        default=None,
        help=(
            "comparison scenario name (e.g. "
            + ", ".join(KNOWN_SCENARIOS)
            + "); puts output in captures/compare/<scenario>_<mode>_<timestamp>.csv"
        ),
    )
    parser.add_argument(
        "--label",
        default=None,
        help="optional label appended to the CSV filename",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=None,
        help="output directory (default: captures/compare if --scenario else captures)",
    )
    parser.add_argument(
        "--period-ms",
        type=float,
        default=100.0,
        help="sample period in milliseconds (default: 100)",
    )
    parser.add_argument(
        "--duration",
        type=float,
        default=0.0,
        help="capture duration in seconds (0 = until Ctrl+C)",
    )
    parser.add_argument(
        "--symbols-only",
        action="store_true",
        help="resolve and print symbols, then exit without connecting",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.period_ms <= 0:
        print("--period-ms must be positive", file=sys.stderr)
        return 2

    symbols, sym_loader = load_symbols(args.elf, args.nm)
    layout, optional_present = resolve_layout(symbols)
    ctrl_mode = "PID"

    if args.symbols_only:
        print(f"ELF: {args.elf}")
        print(f"Symbol loader: {sym_loader}")
        print(f"Detected ctrl_mode: {ctrl_mode}")
        print(f"Optional symbols present: {', '.join(optional_present) or '(none)'}")
        reader = TelemetryReader(None, layout)
        cluster_desc = ", ".join(
            f"0x{b:08x}..0x{e:08x} ({e - b} B)" for b, e, _ in reader.clusters
        )
        print(f"Block reads ({len(reader.clusters)}): {cluster_desc}")
        for item in layout:
            print(
                f"{item['symbol']}: 0x{item['addr']:08x} "
                f"({item['size']} B, {'signed' if item['signed'] else 'unsigned'})"
            )
        for name in TRACE_SYMBOLS:
            addr, size, kind = symbols[name]
            print(f"{name}: 0x{addr:08x} ({size} B, {kind})")
        return 0

    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    if args.scenario:
        scenario = sanitize_label(args.scenario)
        out_dir = (args.out_dir or DEFAULT_COMPARE_OUT_DIR).resolve()
        suffix = f"_{sanitize_label(args.label)}" if args.label else ""
        filename = f"{scenario}_{ctrl_mode}_{stamp}{suffix}.csv"
        label = args.label or scenario
    else:
        scenario = None
        out_dir = (args.out_dir or DEFAULT_OUT_DIR).resolve()
        label = args.label or "capture"
        filename = f"{stamp}_{sanitize_label(label)}.csv"

    out_dir.mkdir(parents=True, exist_ok=True)
    out_path = out_dir / filename
    meta_path = out_path.with_suffix(".meta.json")

    session = open_session(args.uid)
    print(f"Attached read-only (no reset/halt/erase). ELF: {args.elf}")
    print(
        f"Mode: {ctrl_mode} | Loader: {sym_loader} | "
        f"Symbols: {len(layout)} scalar ({len(optional_present)} optional) + {len(TRACE_SYMBOLS)} trace"
    )
    print(f"CSV: {out_path}")

    period_s = args.period_ms / 1000.0
    stats = CaptureStats(has_ctrl_seq="g_dbg_ctrl_seq" in optional_present)
    start = time.monotonic()
    next_tick = start
    try:
        with session:
            target = session.target
            reader = TelemetryReader(target, layout)
            with out_path.open("w", newline="", encoding="utf-8") as csv_file:
                writer = csv.DictWriter(csv_file, fieldnames=CSV_COLUMNS)
                writer.writeheader()
                csv_file.flush()
                while True:
                    if args.duration > 0 and (time.monotonic() - start) >= args.duration:
                        break
                    values = read_with_retry(reader)
                    now_mono = time.monotonic()
                    host_time = (
                        datetime.datetime.now()
                        .astimezone()
                        .isoformat(timespec="milliseconds")
                    )
                    row = build_row(values, host_time, now_mono - start, ctrl_mode)
                    writer.writerow(row)
                    csv_file.flush()
                    stats.update(values)
                    next_tick += period_s
                    delay = next_tick - time.monotonic()
                    if delay > 0:
                        time.sleep(delay)
                    else:
                        next_tick = time.monotonic()
    except KeyboardInterrupt:
        print("\nInterrupted by user.")
    finally:
        meta = stats.to_meta(
            csv_path=out_path,
            elf_path=args.elf,
            sym_loader=sym_loader,
            ctrl_mode=ctrl_mode,
            scenario=scenario,
            label=label,
            period_ms=args.period_ms,
            duration_s=args.duration,
            optional_present=optional_present,
        )
        meta_path.write_text(json.dumps(meta, indent=2, ensure_ascii=False), encoding="utf-8")
        print(f"Captured {stats.samples} samples -> {out_path}")
        print(f"Metadata -> {meta_path}")
        if stats.uptime_resets:
            print(f"WARNING: detected {stats.uptime_resets} uptime_ms reset(s)!")
        if stats.fault_counts:
            print(f"WARNING: fault events observed: {stats.fault_counts}")
        if stats.has_ctrl_seq:
            print(
                f"Control ticks: unique={stats.unique_steps}, "
                f"dup_rows={stats.duplicate_rows}, missed={stats.missed_steps}"
            )
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
