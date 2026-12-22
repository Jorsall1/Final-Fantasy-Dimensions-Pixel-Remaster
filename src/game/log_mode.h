// log_mode.h -- T56 (Milestone 170): the game's log while the user plays is QUIET. PARITY: ENHANCEMENT (presentation: the log only).
//
// Full log (every line, as before): FFD_LOG_FULL=1, any FFD_*_LOG* / FFD_*TRACE* switch, config.ini debug_log = 1, or an automated run
// (--replay / --auto-quit: tests, tools, sweeps, the Windows start check) unless FFD_LOG_FULL=0 says otherwise.
// Quiet: the ordinary lines (stdout) go to the null device; the log (stderr: ffd.log on Windows) keeps the start-up lines (Key), the
// warnings and errors (stderr) and the crash details, written buffered and flushed every few seconds, on exit and on a crash.
#pragma once

namespace ffd::logmode {

// Decides the mode once, after the log file is opened. `automated`: --replay / --auto-quit; `debug_log`: config.ini's row.
void Setup(bool automated, bool debug_log);
bool Full();
// A line both logs keep (start-up facts: version, screen, display rate, FPS Cap, vsync, window mode; a setting changed in Config).
void Key(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
// Once a frame: flushes the quiet log every few seconds (FFD_QUIET_CANARY=1: a line every tick into the quiet log -> the
// quiet-log check must fail).
void Frame(double now, unsigned long long tick);
void Flush();

}  // namespace ffd::logmode
