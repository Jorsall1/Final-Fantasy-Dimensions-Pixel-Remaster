// log_mode.cpp -- T56 (Milestone 170), see log_mode.h. PARITY: ENHANCEMENT (the log only).
//
// PARITY-FILE: ENHANCEMENT the port's quiet log (presentation only: what the log file holds)
#include "game/log_mode.h"

#include "platform/platform.h"

#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace ffd::logmode {
namespace {

bool full_ = true;
double last_flush_ = 0.0;
char buf_[64 * 1024];

// A test / tool switch that wants the log: FFD_*_LOG*, FFD_*TRACE* (FFD_LOG_FULL itself is read on its own).
bool LogSwitch() {
    for (const std::string &n : platform::EnvironmentNames()) {
        if (n.compare(0, 4, "FFD_") != 0 || n == "FFD_LOG_FULL") continue;
        if (n.find("_LOG") != std::string::npos || n.find("TRACE") != std::string::npos) return true;
    }
    return false;
}

extern "C" void OnCrash(int sig) {
    std::fflush(stderr);  // (best effort: the buffered lines before the crash)
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

}  // namespace

void Setup(bool automated, bool debug_log) {
    const char *f = std::getenv("FFD_LOG_FULL");
    if (f && *f) full_ = std::strcmp(f, "0") != 0;
    else full_ = automated || debug_log || LogSwitch();
    if (f && *f && !full_ && LogSwitch()) full_ = true;  // (a log switch always gets its lines)
    if (full_) return;
    std::fflush(stdout);
    if (!std::freopen(platform::NullDevicePath(), "w", stdout)) return;
    std::setvbuf(stderr, buf_, _IOFBF, sizeof buf_);
    std::atexit(Flush);
    std::signal(SIGSEGV, OnCrash);
    std::signal(SIGABRT, OnCrash);
    std::signal(SIGFPE, OnCrash);
    std::signal(SIGILL, OnCrash);
    std::fprintf(stderr, "log: quiet (the full log: config.ini debug_log = 1)\n");
}

bool Full() { return full_; }

void Key(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    if (full_) {
        std::vprintf(fmt, a);
    } else {
        std::vfprintf(stderr, fmt, a);
    }
    va_end(a);
}

void Frame(double now, unsigned long long tick) {
    if (full_) return;
    static const bool canary = std::getenv("FFD_QUIET_CANARY") != nullptr;
    static unsigned long long last_tick = ~0ull;
    if (canary && tick != last_tick) std::fprintf(stderr, "tick %llu\n", tick);
    last_tick = tick;
    if (now - last_flush_ >= 3.0) {
        std::fflush(stderr);
        last_flush_ = now;
    }
}

void Flush() { std::fflush(stderr); }

}  // namespace ffd::logmode
