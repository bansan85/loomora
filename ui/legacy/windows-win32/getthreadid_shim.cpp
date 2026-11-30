// Link-time shim for the 32-bit (Windows 2000) executable: KERNEL32!GetThreadId, the condition variables,
// and the names of later systems listed at the end of this file (spec 006, decision A).
//
// GetThreadId exists only since Windows Vista / Server 2003 (not on Windows 2000, not on XP x86).
// The loader of an older system refuses an executable whose import table names it. GCC 13's
// libgcc pulls it in: libstdc++.a(eh_alloc.o), the pool used to throw exceptions, needs
// __gthr_win32_mutex_init_function, so the linker takes the whole libgcc.a(gthr-win32.o), and
// that object also holds __gthr_win32_equal(), which calls GetThreadId. This program never calls
// it (no std::thread), but the import would still be in the table.
//
// The two definitions below satisfy the references of gthr-win32.o inside the executable
// (the import-pointer variable that "call *__imp__GetThreadId@4" goes through, and the function
// it points to), so the linker does not take the import from libkernel32.a. The function behaves
// as the real one if it is ever called: it looks GetThreadId up when called (present on newer
// systems) and otherwise asks the kernel for the thread's identifier (NtQueryInformationThread,
// the same information, available since Windows NT 3.1). It uses only GetModuleHandleA and
// GetProcAddress, which the executable imports already, so the import table gains nothing.
// See docs/implementation/adr/0002-win2000-getthreadid-shim.md. Only used by the i686 build (see CMakeLists.txt).

#include <windows.h>

#include <errno.h>

namespace {

#ifdef _WIN64
// 64-bit (XP x64 floor): GetThreadId exists there, only the condition variables below are shimmed, and
// the names of the import entries are not decorated.
#define LOOMORA_IMP(name, bytes) "__imp_" name
#else
#define LOOMORA_IMP(name, bytes) "__imp__" name "@" #bytes
#endif

#ifndef _WIN64
typedef DWORD(WINAPI *GetThreadIdFn)(HANDLE);
typedef LONG(NTAPI *QueryThreadFn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

// THREAD_BASIC_INFORMATION of winternl.h / ntddk.h (32-bit layout).
struct ThreadBasicInformation {
    LONG exitStatus;
    PVOID tebBaseAddress;
    PVOID uniqueProcess; // CLIENT_ID
    PVOID uniqueThread;
    ULONG_PTR affinityMask;
    LONG priority;
    LONG basePriority;
};
#endif // !_WIN64

// FARPROC cannot be cast straight to another function type without a warning
// (-Wcast-function-type); going through void * is accepted by GCC in C++11.
void *Lookup(const char *module, const char *name) {
    const HMODULE handle = GetModuleHandleA(module);
    if (handle == NULL)
        return NULL;
    return reinterpret_cast<void *>(GetProcAddress(handle, name));
}

} // namespace

#ifndef _WIN64
// Global symbol "_GetThreadId@4": what libkernel32.a would define (the stdcall name of the real
// function). The C++ name is different so that it cannot clash with a declaration in <windows.h>.
extern "C" DWORD WINAPI loomoraThreadId(HANDLE thread) __asm__("_GetThreadId@4");

extern "C" DWORD WINAPI loomoraThreadId(HANDLE thread) {
    void *const native = Lookup("kernel32.dll", "GetThreadId");
    if (native != NULL)
        return reinterpret_cast<GetThreadIdFn>(native)(thread);

    // Windows 2000 / XP: the documented behaviour of GetThreadId, 0 on failure.
    void *const query = Lookup("ntdll.dll", "NtQueryInformationThread");
    if (query == NULL)
        return 0;
    ThreadBasicInformation info = ThreadBasicInformation();
    const LONG status = reinterpret_cast<QueryThreadFn>(query)(
        thread, 0 /* ThreadBasicInformation */, &info, sizeof(info), NULL);
    if (status < 0)
        return 0;
    return static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(info.uniqueThread));
}

// The "import address table entry" gthr-win32.o goes through. A constant initializer: no
// start-up code.
extern "C" {
extern GetThreadIdFn const loomoraImpGetThreadId __asm__("__imp__GetThreadId@4");
GetThreadIdFn const loomoraImpGetThreadId = &loomoraThreadId;
}
#endif // !_WIN64

// ---- condition variables (Windows Vista and later) -------------------------------------------------
//
// GCC 13's libstdc++.a(guard.o) (the guard of a function-local static, __cxa_guard_acquire) needs
// __gthr_win32_cond_*, so the linker takes libgcc.a(gthr-win32-cond.o), which imports
// KERNEL32!InitializeConditionVariable, SleepConditionVariableCS, WakeConditionVariable and
// WakeAllConditionVariable: none of them exists before Windows Vista (found by T059, spec 002, once
// tools/check_imports.py read the import table of the objdump of binutils 2.39 and later). They are
// only called when two threads meet on the guard of the same static, which a single-threaded program
// never does. The same technique as above: define the import-address-table entries inside the
// executable. Each function calls the real one when kernel32 has it (Vista and later); otherwise a
// condition variable that is waited on from a loop (as guard.o does) is served by releasing the
// critical section, sleeping 1 ms and taking it again, a spurious wake-up that callers must accept,
// and the wake-up functions do nothing. Only used by the i686 build (Windows 2000 floor).

namespace {

typedef VOID(WINAPI *CondInitFn)(PVOID);
typedef BOOL(WINAPI *CondSleepFn)(PVOID, LPCRITICAL_SECTION, DWORD);
typedef VOID(WINAPI *CondWakeFn)(PVOID);

} // namespace

extern "C" VOID WINAPI loomoraCondInit(PVOID cv) {
    void *const native = Lookup("kernel32.dll", "InitializeConditionVariable");
    if (native != NULL)
        reinterpret_cast<CondInitFn>(native)(cv);
    else
        *static_cast<PVOID *>(cv) = NULL; // CONDITION_VARIABLE_INIT: one zeroed pointer
}

extern "C" BOOL WINAPI loomoraCondSleep(PVOID cv, LPCRITICAL_SECTION section, DWORD milliseconds) {
    void *const native = Lookup("kernel32.dll", "SleepConditionVariableCS");
    if (native != NULL)
        return reinterpret_cast<CondSleepFn>(native)(cv, section, milliseconds);
    LeaveCriticalSection(section);
    Sleep(1);
    EnterCriticalSection(section);
    return TRUE;
}

extern "C" VOID WINAPI loomoraCondWake(PVOID cv) {
    void *const native = Lookup("kernel32.dll", "WakeConditionVariable");
    if (native != NULL)
        reinterpret_cast<CondWakeFn>(native)(cv);
}

extern "C" VOID WINAPI loomoraCondWakeAll(PVOID cv) {
    void *const native = Lookup("kernel32.dll", "WakeAllConditionVariable");
    if (native != NULL)
        reinterpret_cast<CondWakeFn>(native)(cv);
}

extern "C" {
extern CondInitFn const loomoraImpCondInit __asm__(LOOMORA_IMP("InitializeConditionVariable", 4));
CondInitFn const loomoraImpCondInit = &loomoraCondInit;
extern CondSleepFn const loomoraImpCondSleep __asm__(LOOMORA_IMP("SleepConditionVariableCS", 12));
CondSleepFn const loomoraImpCondSleep = &loomoraCondSleep;
extern CondWakeFn const loomoraImpCondWake __asm__(LOOMORA_IMP("WakeConditionVariable", 4));
CondWakeFn const loomoraImpCondWake = &loomoraCondWake;
extern CondWakeFn const loomoraImpCondWakeAll __asm__(LOOMORA_IMP("WakeAllConditionVariable", 4));
CondWakeFn const loomoraImpCondWakeAll = &loomoraCondWakeAll;
}

// ---- names of later systems used by the posix thread model and the C runtime (i686, posix model) -----
//
// Only the posix thread model of GCC (libwinpthread.a) needs these names, and only the test programs of
// the Windows 2000 build use that model (mingw-w64-win2000-i686-posix-tests.cmake, LOOMORA_MINGW_POSIX_THREADS).
// The shipped executables use the win32 model, which imports none of them (checked by tools/check_imports.py;
// fallbacks.json, win2000-posix-names-shim). The model's library imports names that Windows 2000 does not
// have, and msvcrt.dll of Windows 2000 does not export the 64-bit conversions. The same technique as above:
// the import-address-table entries are defined inside the executable, and each function calls the real one
// when the system has it.
//   - GetTickCount64 (Vista): the milliseconds from QueryPerformanceCounter, which Windows 2000 has,
//     or GetTickCount when that is missing too.
//   - AddVectoredExceptionHandler and RemoveVectoredExceptionHandler (Windows XP): Windows 2000 has no
//     vectored handlers. libwinpthread registers one only in its thread-local-storage callback, to report
//     exceptions raised inside threads; this program raises none on purpose. Add returns a non-null
//     placeholder without registering anything, and Remove returns non-zero.
//   - _strtoll and _strtoull (the C names of strtoll and strtoull, called by the posix runtime and libmingwex;
//     msvcrt.dll of a later version exports them as _strtoi64 and _strtoui64, which Windows 2000 lacks): the
//     conversion, written here: optional white space and sign, base 0 (octal, decimal or hexadecimal from the prefix)
//     or 2 to 36, overflow reported with ERANGE and the limit value.
#if !defined(_WIN64) && defined(LOOMORA_MINGW_POSIX_THREADS)
namespace {

typedef ULONGLONG(WINAPI *GetTickCount64Fn)(void);
typedef PVOID(WINAPI *AddVectoredFn)(ULONG, PVOID);
typedef ULONG(WINAPI *RemoveVectoredFn)(PVOID);

// The value of a digit or letter in bases up to 36; 99 for any other character.
unsigned digitValue(char c) {
    if (c >= '0' && c <= '9')
        return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'z')
        return static_cast<unsigned>(c - 'a') + 10;
    if (c >= 'A' && c <= 'Z')
        return static_cast<unsigned>(c - 'A') + 10;
    return 99;
}

// The magnitude of the number at nptr, read as strtoull reads it. The sign is reported in negative,
// the end in endptr (nptr when no digit is read). On overflow the result is the largest value and
// errno is ERANGE.
unsigned long long convertMagnitude(const char *nptr, char **endptr, int base, bool &negative) {
    const unsigned long long limit = ~0ULL;
    const char *p = nptr;
    negative = false;
    while (*p == ' ' || (*p >= '\t' && *p <= '\r'))
        ++p;
    if (*p == '+' || *p == '-') {
        negative = (*p == '-');
        ++p;
    }
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digitValue(p[2]) < 16) {
        p += 2;
        base = 16;
    } else if (base == 0) {
        base = (p[0] == '0') ? 8 : 10;
    }
    if (base < 2 || base > 36) {
        if (endptr != NULL)
            *endptr = const_cast<char *>(nptr);
        errno = EINVAL;
        return 0;
    }
    const char *const digits = p;
    unsigned long long value = 0;
    bool overflow = false;
    while (digitValue(*p) < static_cast<unsigned>(base)) {
        const unsigned digit = digitValue(*p);
        if (!overflow) {
            if (value > (limit - digit) / static_cast<unsigned>(base))
                overflow = true;
            else
                value = value * static_cast<unsigned>(base) + digit;
        }
        ++p;
    }
    if (endptr != NULL)
        *endptr = const_cast<char *>(p == digits ? nptr : p);
    if (p == digits)
        return 0;
    if (overflow) {
        errno = ERANGE;
        return limit;
    }
    return value;
}

} // namespace

extern "C" ULONGLONG WINAPI loomoraGetTickCount64(void) __asm__("_GetTickCount64@0");

extern "C" ULONGLONG WINAPI loomoraGetTickCount64(void) {
    void *const native = Lookup("kernel32.dll", "GetTickCount64");
    if (native != NULL)
        return reinterpret_cast<GetTickCount64Fn>(native)();
    LARGE_INTEGER frequency = LARGE_INTEGER();
    LARGE_INTEGER counter = LARGE_INTEGER();
    if (QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0 && QueryPerformanceCounter(&counter)) {
        const ULONGLONG f = static_cast<ULONGLONG>(frequency.QuadPart);
        const ULONGLONG c = static_cast<ULONGLONG>(counter.QuadPart);
        return (c / f) * 1000 + (c % f) * 1000 / f;
    }
    return GetTickCount();
}

extern "C" PVOID WINAPI loomoraAddVectoredExceptionHandler(ULONG first, PVOID handler)
    __asm__("_AddVectoredExceptionHandler@8");

extern "C" PVOID WINAPI loomoraAddVectoredExceptionHandler(ULONG first, PVOID handler) {
    void *const native = Lookup("kernel32.dll", "AddVectoredExceptionHandler");
    if (native != NULL)
        return reinterpret_cast<AddVectoredFn>(native)(first, handler);
    return reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(1)); // placeholder: nothing is registered
}

extern "C" ULONG WINAPI loomoraRemoveVectoredExceptionHandler(PVOID handler)
    __asm__("_RemoveVectoredExceptionHandler@4");

extern "C" ULONG WINAPI loomoraRemoveVectoredExceptionHandler(PVOID handler) {
    void *const native = Lookup("kernel32.dll", "RemoveVectoredExceptionHandler");
    if (native != NULL)
        return reinterpret_cast<RemoveVectoredFn>(native)(handler);
    return 1; // the placeholder of Add was never registered
}

// cdecl functions of the C runtime: no decoration on the label. Defined here so that the archive members
// of msvcrt.dll for strtoll and strtoull (which import _strtoi64 and _strtoui64) are never taken.
extern "C" long long loomoraStrtoll(const char *nptr, char **endptr, int base) __asm__("_strtoll");

extern "C" long long loomoraStrtoll(const char *nptr, char **endptr, int base) {
    bool negative = false;
    const unsigned long long magnitude = convertMagnitude(nptr, endptr, base, negative);
    const unsigned long long top = 1ULL << 63; // -LLONG_MIN, the largest magnitude of a negative value
    if (negative) {
        if (magnitude > top) {
            errno = ERANGE;
            return static_cast<long long>(top);
        }
        return static_cast<long long>(0ULL - magnitude);
    }
    if (magnitude >= top) {
        errno = ERANGE;
        return static_cast<long long>(top - 1);
    }
    return static_cast<long long>(magnitude);
}

extern "C" unsigned long long loomoraStrtoull(const char *nptr, char **endptr, int base)
    __asm__("_strtoull");

extern "C" unsigned long long loomoraStrtoull(const char *nptr, char **endptr, int base) {
    bool negative = false;
    const unsigned long long magnitude = convertMagnitude(nptr, endptr, base, negative);
    return negative ? 0ULL - magnitude : magnitude;
}

extern "C" {
extern GetTickCount64Fn const loomoraImpGetTickCount64 __asm__(LOOMORA_IMP("GetTickCount64", 0));
GetTickCount64Fn const loomoraImpGetTickCount64 = &loomoraGetTickCount64;
extern AddVectoredFn const loomoraImpAddVectored __asm__(LOOMORA_IMP("AddVectoredExceptionHandler", 8));
AddVectoredFn const loomoraImpAddVectored = &loomoraAddVectoredExceptionHandler;
extern RemoveVectoredFn const loomoraImpRemoveVectored
    __asm__(LOOMORA_IMP("RemoveVectoredExceptionHandler", 4));
RemoveVectoredFn const loomoraImpRemoveVectored = &loomoraRemoveVectoredExceptionHandler;
}
#endif // !_WIN64 && LOOMORA_MINGW_POSIX_THREADS
