"""Poor man's CPU sampler for narc_recomp.exe (no admin needed).

Waits for the game log to show gameplay, then for DURATION seconds suspends
each thread of the process in turn, reads RIP, resumes it. Each sample is
weighted by the thread's cycle count since its previous sample
(QueryThreadCycleTime), so threads blocked in a wait contribute ~nothing.

Usage: py -3 sampler.py <log_path> <trigger_text> <delay_s> <duration_s> <out.json>
"""
import ctypes, ctypes.wintypes as wt, json, sys, time, os

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
winmm = ctypes.WinDLL("winmm")

TH32CS_SNAPTHREAD = 0x4
TH32CS_SNAPPROCESS = 0x2
TH32CS_SNAPMODULE = 0x8
THREAD_ACCESS = 0x0002 | 0x0008 | 0x0800  # SUSPEND_RESUME | GET_CONTEXT | QUERY_LIMITED_INFORMATION
CONTEXT_CONTROL = 0x100001
CTX_SIZE = 1232
CTX_FLAGS_OFF = 0x30
CTX_RIP_OFF = 0xF8
# A 32-bit game (the Win32 build) under WOW64: its own context, not the
# 64-bit one (which would show only the WOW64 transition code).
TH32CS_SNAPMODULE32 = 0x10
WOW64_CONTEXT_CONTROL = 0x10001
WOW64_CTX_SIZE = 0x2CC
WOW64_CTX_EIP_OFF = 0xB8
PROCESS_QUERY_LIMITED_INFORMATION = 0x1000


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ThreadID", wt.DWORD),
                ("th32OwnerProcessID", wt.DWORD), ("tpBasePri", wt.LONG),
                ("tpDeltaPri", wt.LONG), ("dwFlags", wt.DWORD)]


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", wt.DWORD),
                ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
                ("pcPriClassBase", wt.LONG), ("dwFlags", wt.DWORD),
                ("szExeFile", wt.WCHAR * 260)]


class MODULEENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("th32ModuleID", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("GlblcntUsage", wt.DWORD), ("ProccntUsage", wt.DWORD),
                ("modBaseAddr", ctypes.c_void_p), ("modBaseSize", wt.DWORD),
                ("hModule", wt.HMODULE), ("szModule", wt.WCHAR * 256),
                ("szExePath", wt.WCHAR * 260)]


k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.OpenThread.restype = wt.HANDLE
k32.GetThreadContext.argtypes = [wt.HANDLE, ctypes.c_void_p]
k32.SuspendThread.argtypes = [wt.HANDLE]
k32.ResumeThread.argtypes = [wt.HANDLE]
k32.QueryThreadCycleTime.argtypes = [wt.HANDLE, ctypes.POINTER(ctypes.c_uint64)]
k32.CloseHandle.argtypes = [wt.HANDLE]
k32.Wow64GetThreadContext.argtypes = [wt.HANDLE, ctypes.c_void_p]
k32.IsWow64Process.argtypes = [wt.HANDLE, ctypes.POINTER(wt.BOOL)]
k32.OpenProcess.restype = wt.HANDLE


def is_wow64(pid):
    h = k32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    b = wt.BOOL(0)
    if h:
        k32.IsWow64Process(h, ctypes.byref(b))
        k32.CloseHandle(h)
    return bool(b.value)
ntdll = ctypes.WinDLL("ntdll")
ntdll.NtQueryInformationThread.argtypes = [wt.HANDLE, ctypes.c_int, ctypes.c_void_p, wt.ULONG, ctypes.c_void_p]
THREAD_QUERY_INFORMATION = 0x0040


def start_address(tid):
    """The thread's Win32 start routine (ThreadQuerySetWin32StartAddress), so
    the report can name threads by their entry function."""
    h = k32.OpenThread(THREAD_QUERY_INFORMATION, False, tid)
    if not h:
        return 0
    a = ctypes.c_uint64(0)
    ntdll.NtQueryInformationThread(h, 9, ctypes.byref(a), 8, None)
    k32.CloseHandle(h)
    return a.value


def find_pid(name):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    e = PROCESSENTRY32W(); e.dwSize = ctypes.sizeof(e)
    pid = None
    ok = k32.Process32FirstW(snap, ctypes.byref(e))
    while ok:
        if e.szExeFile.lower() == name:
            pid = e.th32ProcessID
        ok = k32.Process32NextW(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return pid


def threads_of(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    e = THREADENTRY32(); e.dwSize = ctypes.sizeof(e)
    out = []
    ok = k32.Thread32First(snap, ctypes.byref(e))
    while ok:
        if e.th32OwnerProcessID == pid:
            out.append(e.th32ThreadID)
        ok = k32.Thread32Next(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return out


def modules_of(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid)
    e = MODULEENTRY32W(); e.dwSize = ctypes.sizeof(e)
    out = []
    ok = k32.Module32FirstW(snap, ctypes.byref(e))
    while ok:
        out.append((e.szModule, e.modBaseAddr, e.modBaseSize))
        ok = k32.Module32NextW(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return out


def main():
    log_path, trigger, delay, duration, out_path = sys.argv[1], sys.argv[2], float(sys.argv[3]), float(sys.argv[4]), sys.argv[5]

    pid = None
    while pid is None:
        pid = find_pid("narc_recomp.exe")
        time.sleep(0.5)
    print(f"pid {pid}; waiting for '{trigger}' in log", flush=True)
    while True:
        try:
            with open(log_path, "r", encoding="utf-8", errors="replace") as f:
                if trigger in f.read():
                    break
        except OSError:
            pass
        if find_pid("narc_recomp.exe") != pid:
            print("game exited before trigger", flush=True); return
        time.sleep(1)
    print(f"trigger seen; sampling starts in {delay}s", flush=True)
    time.sleep(delay)

    mods = modules_of(pid)
    wow = is_wow64(pid)
    if wow:
        print("32-bit process: sampling its WOW64 context", flush=True)
    raw = (ctypes.c_char * (CTX_SIZE + 16))()
    addr = (ctypes.addressof(raw) + 15) & ~15
    handles, last_cyc, starts = {}, {}, {}
    samples = {}  # (tid, rip) -> [count, cycles]
    winmm.timeBeginPeriod(1)
    t_end = time.perf_counter() + duration
    next_refresh = 0
    n = 0
    while time.perf_counter() < t_end:
        if time.perf_counter() >= next_refresh:
            if find_pid("narc_recomp.exe") != pid:
                print("game exited during sampling", flush=True); break
            for tid in threads_of(pid):
                if tid not in handles:
                    h = k32.OpenThread(THREAD_ACCESS, False, tid)
                    if h:
                        handles[tid] = h
                        starts[tid] = start_address(tid)
                        c = ctypes.c_uint64(); k32.QueryThreadCycleTime(h, ctypes.byref(c))
                        last_cyc[tid] = c.value
            next_refresh = time.perf_counter() + 1.0
        for tid, h in list(handles.items()):
            c = ctypes.c_uint64()
            if not k32.QueryThreadCycleTime(h, ctypes.byref(c)):
                k32.CloseHandle(h); del handles[tid]; continue
            dc = c.value - last_cyc[tid]; last_cyc[tid] = c.value
            if dc == 0:
                continue  # waited the whole interval
            if k32.SuspendThread(h) == 0xFFFFFFFF:
                continue
            if wow:
                ctypes.c_uint32.from_address(addr).value = WOW64_CONTEXT_CONTROL
                ok = k32.Wow64GetThreadContext(h, addr)
            else:
                ctypes.c_uint32.from_address(addr + CTX_FLAGS_OFF).value = CONTEXT_CONTROL
                ok = k32.GetThreadContext(h, addr)
            k32.ResumeThread(h)
            if not ok:
                continue
            if wow:
                rip = ctypes.c_uint32.from_address(addr + WOW64_CTX_EIP_OFF).value
            else:
                rip = ctypes.c_uint64.from_address(addr + CTX_RIP_OFF).value
            s = samples.setdefault((tid, rip), [0, 0])
            s[0] += 1; s[1] += dc
            n += 1
        time.sleep(0.001)
    winmm.timeEndPeriod(1)
    for h in handles.values():
        k32.CloseHandle(h)
    json.dump({"pid": pid, "duration": duration, "modules": mods,
               "starts": {str(t): a for t, a in starts.items()},
               "samples": [[t, r, c, cy] for (t, r), (c, cy) in samples.items()]},
              open(out_path, "w"))
    print(f"{n} samples written to {out_path}", flush=True)


if __name__ == "__main__":
    main()
