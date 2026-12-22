"""Linux system telemetry for the firmware's PC screen, without third-party deps."""

from __future__ import annotations

import os
from pathlib import Path

MIB = 1024 * 1024


def _read_text(path: Path) -> str | None:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None


class MetricsCollector:
    """Reads CPU load, temperature, RAM, disk and uptime from /proc and /sys."""

    def __init__(self, proc_root: str = "/proc", sys_root: str = "/sys", disk_path: str = "/"):
        self.proc_root = Path(proc_root)
        self.sys_root = Path(sys_root)
        self.disk_path = disk_path
        self._prev_cpu: tuple[int, int] | None = None

    def _cpu(self) -> float | None:
        text = _read_text(self.proc_root / "stat")
        if not text or not text.startswith("cpu "):
            return None
        fields = text.splitlines()[0].split()[1:9]
        try:
            values = [int(v) for v in fields]
        except ValueError:
            return None
        if len(values) < 4:
            return None
        idle = values[3] + (values[4] if len(values) > 4 else 0)
        total = sum(values)
        prev, self._prev_cpu = self._prev_cpu, (total, idle)
        if prev is None:
            return None
        d_total = total - prev[0]
        d_idle = idle - prev[1]
        if d_total <= 0:
            return None
        load = max(0.0, min(100.0, (d_total - d_idle) * 100.0 / d_total))
        return round(load, 1)

    def _temp(self) -> float | None:
        thermal = self.sys_root / "class" / "thermal"
        try:
            zones = sorted(thermal.glob("thermal_zone*/temp"))
        except OSError:
            return None
        for zone in zones:
            text = _read_text(zone)
            if not text:
                continue
            try:
                value = float(text.strip())
            except ValueError:
                continue
            if value > 1000:
                value /= 1000.0
            if 0.0 <= value <= 150.0:
                return round(value, 1)
        return None

    def _ram(self) -> tuple[int | None, int | None]:
        text = _read_text(self.proc_root / "meminfo")
        if not text:
            return None, None
        info: dict[str, int] = {}
        for line in text.splitlines():
            key, _, rest = line.partition(":")
            parts = rest.split()
            if parts:
                try:
                    info[key.strip()] = int(parts[0])
                except ValueError:
                    pass
        total_kb = info.get("MemTotal")
        if total_kb is None:
            return None, None
        available_kb = info.get("MemAvailable")
        if available_kb is None:
            available_kb = info.get("MemFree", 0) + info.get("Buffers", 0) + info.get("Cached", 0)
        used_kb = max(0, total_kb - available_kb)
        return used_kb // 1024, total_kb // 1024

    def _disk(self) -> tuple[int | None, int | None]:
        try:
            st = os.statvfs(self.disk_path)
        except OSError:
            return None, None
        total = st.f_blocks * st.f_frsize
        free = st.f_bavail * st.f_frsize
        return max(0, total - free) // MIB, total // MIB

    def _uptime(self) -> int | None:
        text = _read_text(self.proc_root / "uptime")
        if not text:
            return None
        try:
            return int(float(text.split()[0]))
        except (ValueError, IndexError):
            return None

    def collect(self) -> dict:
        ram_used, ram_total = self._ram()
        disk_used, disk_total = self._disk()
        return {
            "cpu": self._cpu(),
            "temp": self._temp(),
            "ram_used": ram_used,
            "ram_total": ram_total,
            "disk_used": disk_used,
            "disk_total": disk_total,
            "uptime": self._uptime(),
        }
