// [CHOSEN, not recovered] Frontier logging avoids allocating engine memory and flushes
// every write so the diagnostic survives an immediate abort.

#include "Frontier.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <stdint.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// shared ABI KIT - three per-image constants, parameterized so a second plugin image (SwiffPlayer)
// can reuse this file verbatim with its own log file, env var and banner. The defaults are the
// original RendDX9 literals, so renddx9.cmd - which passes none of these - is byte-for-byte
// unchanged. swiffplayer.cmd passes all three. [RETIRE-WHEN: RW-49] applies to the file as a whole.
#ifndef RD9ABI_LOG_FILENAME
#define RD9ABI_LOG_FILENAME "RendDX9Rebuilt.log"
#endif
#ifndef RD9ABI_FRONTIER_ENV
#define RD9ABI_FRONTIER_ENV "BF2_RENDDX9_FRONTIER"
#endif
#ifndef RD9ABI_LOG_BANNER
#define RD9ABI_LOG_BANNER "RendDX9 replacement"
#endif

namespace renddx9abi {

namespace {

FILE*           s_log       = 0;
#ifdef _WIN32
CRITICAL_SECTION s_lock;
bool            s_lockReady = false;
#else
pthread_mutex_t s_lock      = PTHREAD_MUTEX_INITIALIZER;
bool            s_lockReady = true;
#endif
int             s_trap      = -1;   // -1 unknown, 1 abort, 0 continue

// Per-name call counts. A fixed table, not a map: this runs on the path where the allocator itself
// is under test, and a 128-entry linear scan costs nothing at the rate these are hit.
struct CallCount { const char* name; unsigned int n; };
CallCount    s_counts[128];
unsigned int s_countUsed = 0;

unsigned int bump(const char* name)
{
    for (unsigned int i = 0; i < s_countUsed; ++i)
    {
        // Pointer compare first: every caller passes a string literal, so the common case never
        // reaches strcmp.
        if (s_counts[i].name == name || ::strcmp(s_counts[i].name, name) == 0)
            return ++s_counts[i].n;
    }
    if (s_countUsed < 128)
    {
        s_counts[s_countUsed].name = name;
        s_counts[s_countUsed].n    = 1;
        ++s_countUsed;
    }
    return 1;
}

void ensureLock()
{
#ifdef _WIN32
    if (!s_lockReady)
    {
        ::InitializeCriticalSection(&s_lock);
        s_lockReady = true;
    }
#endif
}

inline void lockLog()
{
#ifdef _WIN32
    ::EnterCriticalSection(&s_lock);
#else
    ::pthread_mutex_lock(&s_lock);
#endif
}

inline void unlockLog()
{
#ifdef _WIN32
    ::LeaveCriticalSection(&s_lock);
#else
    ::pthread_mutex_unlock(&s_lock);
#endif
}

void writeLine(const char* text)
{
#ifdef _WIN32
    // Always to the debugger - that channel works even when the file could not be opened, which is
    // the case a frontier hit during DLL_PROCESS_ATTACH would otherwise vanish into.
    ::OutputDebugStringA(text);
    ::OutputDebugStringA("\n");
#else
    ::fputs(text, stderr);
    ::fputc('\n', stderr);
#endif

    if (s_log)
    {
        ::fputs(text, s_log);
        ::fputc('\n', s_log);
        ::fflush(s_log);
    }
}

void formatPrefix(char* out, size_t cap)
{
#ifdef _WIN32
    SYSTEMTIME t;
    ::GetLocalTime(&t);
    ::_snprintf_s(out, cap, _TRUNCATE, "%02u:%02u:%02u.%03u [%5lu] ",
                  t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                  ::GetCurrentThreadId());
#else
    struct timeval tv;
    ::gettimeofday(&tv, 0);
    struct tm tmLocal;
    ::localtime_r(&tv.tv_sec, &tmLocal);
    ::snprintf(out, cap, "%02u:%02u:%02u.%03u [%5lu] ",
               static_cast<unsigned int>(tmLocal.tm_hour),
               static_cast<unsigned int>(tmLocal.tm_min),
               static_cast<unsigned int>(tmLocal.tm_sec),
               static_cast<unsigned int>(tv.tv_usec / 1000),
               static_cast<unsigned long>(::getpid()));
#endif
}

} // anonymous namespace

bool frontierTrapEnabled()
{
    if (s_trap < 0)
    {
#ifdef _WIN32
        char  value[32];
        DWORD n = ::GetEnvironmentVariableA(RD9ABI_FRONTIER_ENV, value, sizeof(value));
        // Anything other than the exact word "continue" leaves the trap armed. An unset variable,
        // a typo, and a truncated value all mean abort - which is the safe direction.
        s_trap = (n > 0 && n < sizeof(value) && ::_stricmp(value, "continue") == 0) ? 0 : 1;
#else
        const char* value = ::getenv(RD9ABI_FRONTIER_ENV);
        s_trap = (value && ::strcasecmp(value, "continue") == 0) ? 0 : 1;
#endif
    }
    return s_trap != 0;
}

void logOpen()
{
    ensureLock();
    lockLog();
    if (!s_log)
    {
        // The game runs with the game directory as its working directory, so a relative name lands
        // beside BF2.exe where a tester will look for it.
#ifdef _WIN32
        if (::fopen_s(&s_log, RD9ABI_LOG_FILENAME, "w") != 0)
            s_log = 0;
#else
        s_log = ::fopen(RD9ABI_LOG_FILENAME, "w");
#endif

        char prefix[64];
        formatPrefix(prefix, sizeof(prefix));

        char banner[256];
        ::_snprintf_s(banner, sizeof(banner), _TRUNCATE,
                      "%s%s - log opened. Frontier trap: %s.",
                      prefix, RD9ABI_LOG_BANNER, frontierTrapEnabled() ? "ARMED (abort)" : "DISARMED (continue)");
        writeLine(banner);
    }
    unlockLog();
}

void logClose()
{
    if (!s_lockReady)
        return;
    lockLog();
    if (s_log)
    {
        ::fclose(s_log);
        s_log = 0;
    }
    unlockLog();
}

void logf(const char* fmt, ...)
{
    ensureLock();
    lockLog();

    char prefix[64];
    formatPrefix(prefix, sizeof(prefix));

    char body[1024];
    va_list args;
    va_start(args, fmt);
#ifdef _WIN32
    ::_vsnprintf_s(body, sizeof(body), _TRUNCATE, fmt, args);
#else
    ::vsnprintf(body, sizeof(body), fmt, args);
#endif
    va_end(args);

    char line[1152];
    ::_snprintf_s(line, sizeof(line), _TRUNCATE, "%s%s", prefix, body);
    writeLine(line);

    unlockLog();
}

unsigned int addr(const void* p)
{
#ifdef _WIN32
    return static_cast<unsigned int>(reinterpret_cast<UINT_PTR>(p));
#else
    return static_cast<unsigned int>(reinterpret_cast<uintptr_t>(p));
#endif
}

void trace(const char* qualifiedName, const void* self, unsigned int slot)
{
    const unsigned int n = bump(qualifiedName);
    logf("[trace]    %s  this=0x%08X slot=+0x%02X call#%u", qualifiedName, addr(self), slot, n);
}

void frontier(const char* qualifiedName, const void* self, unsigned int slot)
{
    const unsigned int n = bump(qualifiedName);
    logf("[FRONTIER] %s  this=0x%08X slot=+0x%02X call#%u", qualifiedName, addr(self), slot, n);

    if (!frontierTrapEnabled())
        return;

    logf("[FRONTIER] trap armed - aborting. Set %s=continue to walk past this "
         "and keep looking for the next divergence.", RD9ABI_FRONTIER_ENV);
    logClose();

#ifdef _WIN32
    // A debugger gets the break; a bare run gets the abort. Both are unmistakable, which is the
    // whole requirement - what must not happen is execution continuing with a made-up value.
    if (::IsDebuggerPresent())
        ::DebugBreak();
#endif

    ::abort();
}

} // namespace renddx9abi
