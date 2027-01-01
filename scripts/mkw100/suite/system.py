"""Everything of the test suite that depends on the system: Windows, macOS, Linux.

run_tests.py and cases.py only call what is here. A new system, or one that behaves differently, needs changes in this file alone.
"""
from __future__ import annotations

import ctypes
import os
import platform
import shutil
import signal
import subprocess
import sys
from pathlib import Path

WINDOWS = os.name == "nt"
NAME = "windows" if WINDOWS else "macos" if sys.platform == "darwin" else "linux"  # the key in values.json

# The games this project builds. A process of one of these names that the suite did not start is somebody playing, or another test.
GAMES = ("WiiCompiled", "RetroRewind", "RetroRewindItemFever", "ItemFever", "SplitScreen8", "FormulaKart")

# Next to the game's program, in a play folder or a build folder: what a copy of it needs.
LIBRARIES = (".dll", ".dylib", ".so")
FILES = ("dsp_coef.bin", "initial_pipeline_cache.db")
FOLDERS = ("mkw100_assets", "rank_icons", "wii_bootstrap", "riivolution")
MOD_FOLDERS = ("ItemFever", "ItemFeverItems", "RetroRewind6", "SplitScreen8")  # large and only read: linked

ACCESS_VIOLATION = 0xC0000005
IN_PAGE_ERROR = 0xC0000006  # Windows could not read a page of the program or a library from its drive


def program_in(folder: Path, names: tuple[str, ...]) -> Path | None:
    """The game's program in a play folder or a build folder."""
    for name in names:
        for candidate in (folder / (name + (".exe" if WINDOWS else "")), folder / f"{name}.app" / "Contents" / "MacOS" / name):
            if candidate.is_file():
                return candidate
    return None


def copy_if_newer(source: Path, target: Path) -> None:
    """Copies a file unless the copy is there already (same size and time)."""
    have, want = target.stat() if target.exists() else None, source.stat()
    if have is None or have.st_size != want.st_size or abs(have.st_mtime - want.st_mtime) > 2:
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)


def link_folder(source: Path, target: Path) -> None:
    """A link to a folder that is only read. Windows makes junctions without special rights, other systems have symbolic links."""
    if target.exists():
        if target.resolve() == source.resolve():
            return
        unlink_folder(target)
    if WINDOWS:
        subprocess.run(["cmd", "/c", "mklink", "/J", str(target), str(source)], check=True, capture_output=True)
    else:
        target.symlink_to(source, target_is_directory=True)


def is_link(path: Path) -> bool:
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def unlink_folder(path: Path) -> None:
    """Removes the link, never what it points to."""
    if not is_link(path):
        raise OSError(f"{path} is no link")
    if path.is_symlink():
        path.unlink()
    else:
        os.rmdir(path)


def remove_folder(path: Path) -> None:
    """Deletes a folder of the suite's own. Refuses one with links in it, so that nothing behind a link can go."""
    if not path.exists():
        return
    for folder, folders, _ in os.walk(path):
        for name in folders:
            if is_link(Path(folder) / name):
                raise OSError(f"{Path(folder) / name} is a link: not deleting {path}")
    shutil.rmtree(path)


def start(command: list[str], folder: Path, environment: dict[str, str], out: Path, err: Path) -> subprocess.Popen:
    """Starts a game without a console window, its output in two files."""
    options: dict = {}
    if WINDOWS:
        options["creationflags"] = subprocess.CREATE_NO_WINDOW
    with out.open("wb") as out_file, err.open("wb") as err_file:
        return subprocess.Popen(command, cwd=folder, env=environment, stdin=subprocess.DEVNULL, stdout=out_file, stderr=err_file, **options)


def stop(process: subprocess.Popen) -> None:
    if process.poll() is None:
        process.kill()
        process.wait(30)


def drive_gone(code: int | None, *needed: Path) -> bool:
    """True when the drive with the game went away, which is no fault of the game."""
    if WINDOWS and code is not None and code & 0xFFFFFFFF == IN_PAGE_ERROR:
        return True
    if not WINDOWS and code is not None and code == -getattr(signal, "SIGBUS", 0) and not all(p.exists() for p in needed):
        return True
    try:
        return not all(p.exists() for p in needed)
    except OSError:
        return True


def ending(code: int | None) -> str:
    """An exit code in words."""
    if code is None:
        return "did not end"
    if WINDOWS:
        code &= 0xFFFFFFFF
        known = {ACCESS_VIOLATION: "crash, access violation", IN_PAGE_ERROR: "the drive was gone", 0xC0000409: "crash, stopped by the program",
                 0xC00000FD: "crash, stack overflow", 0xC000001D: "crash, illegal instruction"}
        return f"exit code 0x{code:08X} ({known[code]})" if code in known else f"exit code {code}" if code < 0x80000000 else f"exit code 0x{code:08X}"
    if code < 0:
        try:
            return f"signal {signal.Signals(-code).name}"
        except ValueError:
            return f"signal {-code}"
    return f"exit code {code}"


def running_games(own: set[int]) -> list[str]:
    """Names of games that run now and were not started by the suite."""
    try:
        if WINDOWS:
            import csv
            text = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True, errors="replace", timeout=60,
                                  creationflags=subprocess.CREATE_NO_WINDOW).stdout
            rows = [(r[0].removesuffix(".exe"), int(r[1])) for r in csv.reader(text.splitlines()) if len(r) > 1 and r[1].isdigit()]
        else:
            text = subprocess.run(["ps", "-axo", "pid=,comm="], capture_output=True, text=True, errors="replace", timeout=60).stdout
            rows = [(os.path.basename(line.split(None, 1)[1].strip()), int(line.split(None, 1)[0])) for line in text.splitlines() if len(line.split(None, 1)) == 2]
    except (OSError, subprocess.SubprocessError, ValueError):
        return []
    return sorted({name for name, pid in rows if name in GAMES and pid not in own})


def _windows_memory() -> tuple[float, float]:
    class Status(ctypes.Structure):
        _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in "total free page page_free virtual virtual_free extended".split()]
    status = Status()
    status.length = ctypes.sizeof(Status)
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
    return status.total / 2**30, status.free / 2**30


def memory_gb() -> float:
    """The computer's memory in GB, 0 when unknown."""
    try:
        if WINDOWS:
            return _windows_memory()[0]
        return os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 2**30
    except (OSError, ValueError, AttributeError):
        return 0.0


def computer() -> str:
    """The processor, its threads, the memory and the system, for the report. No names of people or computers."""
    cpu = platform.processor() or platform.machine()
    try:
        if WINDOWS:
            import winreg
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
                cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
        elif NAME == "macos":
            cpu = subprocess.run(["sysctl", "-n", "machdep.cpu.brand_string"], capture_output=True, text=True, timeout=20).stdout.strip() or cpu
        else:
            cpu = next((line.split(":", 1)[1].strip() for line in open("/proc/cpuinfo", encoding="utf-8") if line.startswith("model name")), cpu)
    except (OSError, subprocess.SubprocessError, StopIteration):
        pass
    version = f"macOS {platform.mac_ver()[0]}" if NAME == "macos" else f"{platform.system()} {platform.release()} ({platform.version()})"
    return f"{cpu}, {os.cpu_count()} threads, {memory_gb():.0f} GB memory, {version}"
