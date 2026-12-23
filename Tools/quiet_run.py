"""Runs a command so that it cannot disturb the desk: on a Windows desktop of its own, which is never shown (its windows
open, but nobody sees them and none takes the focus), at low priority and on a few processors only. The processes the
command starts inherit all three. The output and the exit code are the command's own.

    python Tools/quiet_run.py [--cpus 20-23] ctest --test-dir build/msvc -C Release -j 4

23.12.2026: the tests with an interface (pluginval, renderapp) and the screenshots took the focus from the window the
user was working in.
"""
import ctypes
import subprocess
import sys
from ctypes import wintypes

BELOW_NORMAL = 0x4000
CREATE_UNICODE_ENVIRONMENT = 0x400
GENERIC_ALL = 0x10000000
STARTF_USESHOWWINDOW, STARTF_USESTDHANDLES = 1, 0x100
SW_SHOWNOACTIVATE = 4
INFINITE = 0xFFFFFFFF


class StartupInfo(ctypes.Structure):
    """Win32 STARTUPINFOW."""
    _fields_ = [("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR),
                ("lpTitle", wintypes.LPWSTR), ("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD),
                ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD), ("dwXCountChars", wintypes.DWORD),
                ("dwYCountChars", wintypes.DWORD), ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
                ("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
                ("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE)]


class ProcessInformation(ctypes.Structure):
    """Win32 PROCESS_INFORMATION."""
    _fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE),
                ("dwProcessId", wintypes.DWORD), ("dwThreadId", wintypes.DWORD)]


def cpu_mask(text):
    """The affinity mask of a range such as "20-23", cut to the processors there are (all of them if none is left)."""
    first, _, last = text.partition("-")
    k = ctypes.WinDLL("kernel32")
    count = k.GetActiveProcessorCount(0)
    mask = sum(1 << c for c in range(int(first), int(last or first) + 1) if c < min(count, 64))
    return mask or (1 << min(count, 64)) - 1


def run(command, cpus="20-23"):
    """Runs @p command (a list) on the hidden desktop and returns its exit code."""
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    u = ctypes.WinDLL("user32", use_last_error=True)
    k.GetCurrentProcess.restype = wintypes.HANDLE
    k.GetStdHandle.restype = wintypes.HANDLE
    k.SetPriorityClass.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    k.SetProcessAffinityMask.argtypes = [wintypes.HANDLE, ctypes.c_size_t]
    k.SetHandleInformation.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]
    k.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    k.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    u.CreateDesktopW.restype = wintypes.HANDLE
    u.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD,
                                 ctypes.c_void_p]
    # Priority and processors of this process: every child inherits them.
    k.SetPriorityClass(k.GetCurrentProcess(), BELOW_NORMAL)
    k.SetProcessAffinityMask(k.GetCurrentProcess(), cpu_mask(cpus))
    name = "quiet_run"
    if not u.CreateDesktopW(name, None, None, 0, GENERIC_ALL, None):
        raise ctypes.WinError(ctypes.get_last_error())   # rather not at all than in the user's face
    si = StartupInfo()
    si.cb = ctypes.sizeof(si)
    si.lpDesktop = name
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES
    si.wShowWindow = SW_SHOWNOACTIVATE
    si.hStdInput, si.hStdOutput, si.hStdError = (k.GetStdHandle(wintypes.DWORD(-n & 0xFFFFFFFF)) for n in (10, 11, 12))
    for h in (si.hStdInput, si.hStdOutput, si.hStdError):
        if h:
            k.SetHandleInformation(h, 1, 1)
    pi = ProcessInformation()
    line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
    sys.stdout.flush()
    if not k.CreateProcessW(None, line, None, None, True, BELOW_NORMAL | CREATE_UNICODE_ENVIRONMENT, None, None,
                            ctypes.byref(si), ctypes.byref(pi)):
        raise ctypes.WinError(ctypes.get_last_error())
    k.WaitForSingleObject(pi.hProcess, INFINITE)
    code = wintypes.DWORD()
    k.GetExitCodeProcess(pi.hProcess, ctypes.byref(code))
    return ctypes.c_int32(code.value).value


def main():
    """The command line: an optional --cpus, then the command."""
    args = sys.argv[1:]
    cpus = "20-23"
    if len(args) > 1 and args[0] == "--cpus":
        cpus, args = args[1], args[2:]
    if not args:
        print(__doc__)
        return 2
    return run(args, cpus)


if __name__ == "__main__":
    sys.exit(main())
