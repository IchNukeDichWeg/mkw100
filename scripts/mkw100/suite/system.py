"""Everything of the test suite that depends on the system: Windows, macOS, Linux.

run_tests.py and cases.py only call what is here. A new system, or one that behaves differently, needs changes in this file alone.
"""
from __future__ import annotations

import ctypes
import os
import platform
import shutil
import signal
import stat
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


def lock(path: Path):
    """An open file that only one process can have like this, or None. It is free again when the process ends, however it ends."""
    file = path.open("a")
    try:
        if WINDOWS:
            import msvcrt
            file.seek(0)
            msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return file
    except OSError:
        file.close()
        return None


def remove_folder(path: Path, unlink: bool = False) -> None:
    """Deletes a folder of the suite's own. One with links in it is refused, or with `unlink` they go first: nothing behind a link is ever deleted."""
    if not path.exists():
        return
    for folder, folders, _ in os.walk(path):
        for name in list(folders):
            link = Path(folder) / name
            if is_link(link):
                if not unlink:
                    raise OSError(f"{link} is a link: not deleting {path}")
                unlink_folder(link)
                folders.remove(name)

    def writable(function, name, _):  # git's files are read-only on Windows
        os.chmod(name, stat.S_IWRITE | stat.S_IREAD)
        function(name)
    shutil.rmtree(path, **({"onexc": writable} if sys.version_info >= (3, 12) else {"onerror": writable}))


def install_command(checkout: Path, install_root: Path, item_fever: Path) -> list[str] | None:
    """What a player runs to get Retro Rewind with Item Fever's items from a new checkout. None: not written for this system."""
    if not WINDOWS:
        return None
    return ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(checkout / "Install-MKW100.ps1"), "-InstallRoot", str(install_root),
            "-RetroRewind", "auto", "-ItemFeverItems", str(item_fever), "-Jobs", str(max(4, min(16, (os.cpu_count() or 4) * 5 // 8)))]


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


CAN_TAKE_PICTURES = WINDOWS


def picture(process_id: int, path: Path) -> bool:
    """Saves what a game's window shows as a PNG: only that window, also when another one covers it. Windows only so far."""
    if not CAN_TAKE_PICTURES:
        return False
    import struct
    import zlib
    from ctypes import wintypes
    user, gdi = ctypes.windll.user32, ctypes.windll.gdi32
    for function, result, arguments in ((user.GetDC, wintypes.HDC, [wintypes.HWND]), (gdi.CreateCompatibleDC, wintypes.HDC, [wintypes.HDC]),
                                        (gdi.CreateCompatibleBitmap, wintypes.HBITMAP, [wintypes.HDC, ctypes.c_int, ctypes.c_int]),
                                        (gdi.SelectObject, wintypes.HGDIOBJ, [wintypes.HDC, wintypes.HGDIOBJ]), (gdi.DeleteObject, wintypes.BOOL, [wintypes.HGDIOBJ]),
                                        (gdi.DeleteDC, wintypes.BOOL, [wintypes.HDC]), (user.ReleaseDC, ctypes.c_int, [wintypes.HWND, wintypes.HDC]),
                                        (user.PrintWindow, wintypes.BOOL, [wintypes.HWND, wintypes.HDC, wintypes.UINT]),
                                        (gdi.GetDIBits, ctypes.c_int, [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT, ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT])):
        function.restype, function.argtypes = result, arguments
    user.SetProcessDPIAware()
    found: list[int] = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def see(window, _):
        owner = wintypes.DWORD()
        user.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value == process_id and user.IsWindowVisible(window):
            found.append(window)
        return True
    user.EnumWindows(see, 0)
    size, best = wintypes.RECT(), (0, 0, 0)
    for window in found:
        user.GetClientRect(window, ctypes.byref(size))
        best = max(best, (size.right * size.bottom, window, size.right | size.bottom << 16))
    area, window, packed = best
    width, height = packed & 0xFFFF, packed >> 16
    if not area:
        return False
    screen = user.GetDC(None)
    memory, bitmap = gdi.CreateCompatibleDC(screen), gdi.CreateCompatibleBitmap(screen, width, height)
    old = gdi.SelectObject(memory, bitmap)
    done = user.PrintWindow(window, memory, 3)  # only the inside of the window, drawn by the graphics card too
    gdi.SelectObject(memory, old)
    head = ctypes.create_string_buffer(struct.pack("<IiiHHIIiiII", 40, width, -height, 1, 32, 0, 0, 0, 0, 0, 0), 64)
    dots = ctypes.create_string_buffer(width * height * 4)
    done = gdi.GetDIBits(memory, bitmap, 0, height, dots, head, 0) and done
    gdi.DeleteObject(bitmap), gdi.DeleteDC(memory), user.ReleaseDC(None, screen)
    if not done:
        return False
    colours = bytearray(width * height * 3)
    colours[0::3], colours[1::3], colours[2::3] = dots.raw[2:-1:4], dots.raw[1:-1:4], dots.raw[0:-1:4]
    lines = b"".join(b"\0" + colours[y * width * 3:(y + 1) * width * 3] for y in range(height))

    def part(name: bytes, content: bytes) -> bytes:
        return struct.pack(">I", len(content)) + name + content + struct.pack(">I", zlib.crc32(name + content))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress(lines, 6)) + part(b"IEND", b""))
    return True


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
