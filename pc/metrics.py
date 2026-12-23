"""Linux system telemetry for the firmware's PC screen, without third-party deps."""

from __future__ import annotations

import os
import time
from pathlib import Path

MIB = 1024 * 1024


def _sysconf(name: str, fallback: int) -> int:
    try:
        return int(os.sysconf(name))
    except (ValueError, OSError, AttributeError):
        return fallback


CLK_TCK = _sysconf("SC_CLK_TCK", 100)
PAGE_SIZE = _sysconf("SC_PAGE_SIZE", 4096)
_PSEUDO_FS = {
    "autofs",
    "binfmt_misc",
    "cgroup",
    "cgroup2",
    "configfs",
    "debugfs",
    "devpts",
    "devtmpfs",
    "efivarfs",
    "fusectl",
    "hugetlbfs",
    "mqueue",
    "nsfs",
    "overlay",
    "proc",
    "pstore",
    "rpc_pipefs",
    "securityfs",
    "squashfs",
    "sysfs",
    "tracefs",
}


def _read_text(path: Path) -> str | None:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None


class MetricsCollector:
    """Reads CPU load, temperature, RAM, disk and uptime from /proc and /sys."""

    def __init__(
        self,
        proc_root: str = "/proc",
        sys_root: str = "/sys",
        disk_path: str = "/",
        clock=time.monotonic,
        wall_clock=time.time,
    ):
        self.proc_root = Path(proc_root)
        self.sys_root = Path(sys_root)
        self.disk_path = disk_path
        self.clock = clock
        self.wall_clock = wall_clock
        self._prev_cpu: tuple[int, int] | None = None
        self._prev_net: tuple[str, float, int, int] | None = None
        self._prev_procs: dict[int, int] | None = None
        self._prev_procs_time: float | None = None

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

    def _gpu(self) -> dict | None:
        drm = self.sys_root / "class" / "drm"
        try:
            cards = sorted(p for p in drm.glob("card*") if p.name[4:].isdigit())
        except OSError:
            return None
        for card in cards:
            dev = card / "device"
            if not dev.is_dir():
                continue
            load = temp = None
            used = total = None
            text = _read_text(dev / "gpu_busy_percent")
            if text:
                try:
                    load = max(0.0, min(100.0, float(text.strip())))
                except ValueError:
                    pass
            for hwmon in sorted(dev.glob("hwmon/hwmon*")):
                text = _read_text(hwmon / "temp1_input")
                if not text:
                    continue
                try:
                    value = float(text.strip())
                except ValueError:
                    continue
                if value > 1000:
                    value /= 1000.0
                if 0.0 <= value <= 150.0:
                    temp = round(value, 1)
                    break
            used_text = _read_text(dev / "mem_info_vram_used")
            total_text = _read_text(dev / "mem_info_vram_total")
            try:
                used_bytes = int(used_text.strip()) if used_text else None
                total_bytes = int(total_text.strip()) if total_text else None
            except ValueError:
                used_bytes = total_bytes = None
            if used_bytes is not None and used_bytes >= 0:
                used = used_bytes // MIB
            if total_bytes is not None and total_bytes > 0:
                total = total_bytes // MIB
            data = {
                "load": round(load, 1) if load is not None else None,
                "temp": temp,
                "vram_used": used,
                "vram_total": total,
            }
            if any(value is not None for value in data.values()):
                return data
        return None

    def _network(self) -> dict:
        text = _read_text(self.proc_root / "net" / "dev")
        entries: dict[str, tuple[int, int]] = {}
        if text:
            for line in text.splitlines():
                if ":" not in line:
                    continue
                name, _, rest = line.partition(":")
                name = name.strip()
                fields = rest.split()
                if not name or len(fields) < 9:
                    continue
                try:
                    entries[name] = (int(fields[0]), int(fields[8]))
                except ValueError:
                    continue

        iface = None
        routes = _read_text(self.proc_root / "route")
        if routes:
            for line in routes.splitlines()[1:]:
                parts = line.split()
                if len(parts) >= 2 and parts[1] == "00000000" and parts[0] in entries:
                    iface = parts[0]
                    break
        if iface is None and entries:
            names = [name for name in entries if name != "lo"]
            for name in names:
                state = _read_text(self.sys_root / "class" / "net" / name / "operstate")
                if state and state.strip() == "up":
                    iface = name
                    break
            if iface is None and names:
                iface = names[0]

        if iface is None or iface not in entries:
            self._prev_net = None
            return {"iface": None, "rx_bps": None, "tx_bps": None}

        rx, tx = entries[iface]
        now = self.clock()
        rx_bps = tx_bps = None
        if self._prev_net is not None and self._prev_net[0] == iface:
            _, prev_time, prev_rx, prev_tx = self._prev_net
            elapsed = now - prev_time
            if elapsed > 0:
                rx_bps = round(max(0, rx - prev_rx) / elapsed, 1)
                tx_bps = round(max(0, tx - prev_tx) / elapsed, 1)
        self._prev_net = (iface, now, rx, tx)
        return {"iface": iface, "rx_bps": rx_bps, "tx_bps": tx_bps}

    def _processes(self, limit: int = 5) -> list[dict]:
        try:
            entries = list(self.proc_root.iterdir())
        except OSError:
            return []
        now = self.clock()
        prev = self._prev_procs if self._prev_procs_time is not None else None
        elapsed = now - self._prev_procs_time if prev is not None else 0.0
        snapshot: dict[int, int] = {}
        processes: list[dict] = []
        for entry in entries:
            if not entry.name.isdigit():
                continue
            pid = int(entry.name)
            text = _read_text(entry / "stat")
            if not text:
                continue
            left = text.find("(")
            right = text.rfind(")")
            if left < 0 or right <= left:
                continue
            rest = text[right + 1 :].split()
            if len(rest) < 22:
                continue
            try:
                ticks = int(rest[11]) + int(rest[12])
                rss_pages = int(rest[21])
            except ValueError:
                continue
            snapshot[pid] = ticks
            comm = _read_text(entry / "comm")
            name = (comm or text[left + 1 : right]).strip() or f"pid {pid}"
            cpu = 0.0
            if prev is not None and elapsed > 0:
                delta = max(0, ticks - prev.get(pid, 0))
                cpu = min(100.0, delta / (elapsed * CLK_TCK) * 100.0)
            processes.append(
                {
                    "pid": pid,
                    "name": name[:24],
                    "cpu": round(cpu, 1),
                    "mem_mib": max(0, rss_pages) * PAGE_SIZE // MIB,
                }
            )
        self._prev_procs = snapshot
        self._prev_procs_time = now
        processes.sort(key=lambda p: (-p["cpu"], -p["mem_mib"], p["pid"]))
        return processes[:limit]

    @staticmethod
    def _unescape_mount(value: str) -> str:
        for code, char in (("\\040", " "), ("\\011", "\t"), ("\\012", "\n"), ("\\134", "\\")):
            value = value.replace(code, char)
        return value

    def _disks(self, limit: int = 6) -> list[dict]:
        candidates: list[str] = []

        def add(path: str) -> None:
            if path and path not in candidates:
                candidates.append(path)

        add(self.disk_path)
        add("/")
        mounts = _read_text(self.proc_root / "mounts")
        if mounts:
            for line in mounts.splitlines():
                parts = line.split()
                if len(parts) < 3:
                    continue
                device, mount, fstype = parts[0], self._unescape_mount(parts[1]), parts[2]
                if fstype in _PSEUDO_FS:
                    continue
                if device.startswith("/dev/") or mount == "/":
                    add(mount)

        disks: list[dict] = []
        for path in candidates:
            try:
                st = os.statvfs(path)
            except OSError:
                continue
            total = st.f_blocks * st.f_frsize
            free = st.f_bavail * st.f_frsize
            if total <= 0:
                continue
            disks.append(
                {
                    "path": path,
                    "used_mib": max(0, total - free) // MIB,
                    "total_mib": total // MIB,
                }
            )
            if len(disks) >= limit:
                break
        return disks

    def _clock(self) -> dict:
        """UTC epoch seconds and the PC's local offset at that instant."""
        now = int(self.wall_clock())
        try:
            offset = int(time.localtime(now).tm_gmtoff)
        except (AttributeError, OSError, OverflowError, ValueError):
            offset = -int(time.timezone)
        return {"epoch": now, "offset": offset}

    def collect_extras(self) -> dict:
        """Extended telemetry kept out of the legacy ``system`` object."""
        return {
            "gpu": self._gpu(),
            "network": self._network(),
            "processes": self._processes(),
            "disks": self._disks(),
            "disk": self.disk_path,
            "clock": self._clock(),
        }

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
