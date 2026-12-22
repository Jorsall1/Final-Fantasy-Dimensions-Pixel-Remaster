"""childproc.py -- subprocess.run for the sweeps and harnesses (CLAUDE.md "PARALLEL TESTS" (6)): the child ends with the process that started it
(setpriv --pdeathsig: also when that one is killed) and after a time limit (two hours unless the caller names one)."""
import subprocess
import threading

# T134 (b) (Milestone 196): the sweeps' memory headroom. battle_sweep.py / event_sweep.py run their children from a thread pool (28 jobs);
# while MemAvailable is under 2 GB a new child waits until the ones of this process are down to one (fewer jobs, never none: no deadlock).
# FFD_MEM_FLOOR_MB changes the floor (0: off).
_LOCK = threading.Condition()
_ACTIVE = [0]
FLOOR = int(__import__("os").environ.get("FFD_MEM_FLOOR_MB", "2048"))


def mem_available_mb():
    with open("/proc/meminfo") as f:
        for line in f:
            if line.startswith("MemAvailable:"):
                return int(line.split()[1]) // 1024
    return 1 << 30


def run(cmd, **kw):
    kw.setdefault("timeout", 7200)
    with _LOCK:
        while FLOOR and _ACTIVE[0] >= 1 and mem_available_mb() < FLOOR:
            _LOCK.wait(1.0)
        _ACTIVE[0] += 1
    try:
        return subprocess.run(["setpriv", "--pdeathsig", "KILL"] + list(cmd), **kw)
    finally:
        with _LOCK:
            _ACTIVE[0] -= 1
            _LOCK.notify_all()
