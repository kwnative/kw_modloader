/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "bootstrap.h"
#define KW_WINMM_NAME(index, name, lookup) +1
#define KW_WINMM_ORDINAL(index, number) +1
enum {
    KW_WINMM_EXPORT_COUNT = 0
#include "winmm_exports.inc"
};
#undef KW_WINMM_NAME
#undef KW_WINMM_ORDINAL
FARPROC kw_winmm_targets[KW_WINMM_EXPORT_COUNT];
static const char *const export_names[] = {
#define KW_WINMM_NAME(index, name, lookup) lookup,
#define KW_WINMM_ORDINAL(index, number) (const char *)(uintptr_t)number,
#include "winmm_exports.inc"
#undef KW_WINMM_NAME
#undef KW_WINMM_ORDINAL
};
static INIT_ONCE real_once = INIT_ONCE_STATIC_INIT;
static HMODULE self_module, real_module;
static void __attribute__((noreturn)) missing_export(void)
{
    OutputDebugStringA("kw_modloader: requested WinMM export unavailable in system DLL\n");
    RaiseException(0xc0000139U, EXCEPTION_NONCONTINUABLE, 0, NULL);
    TerminateProcess(GetCurrentProcess(), 0xc0000139U);
    for (;;) {
    }
}
static BOOL CALLBACK load_real(PINIT_ONCE once, PVOID argument, PVOID *context)
{
    wchar_t path[MAX_PATH];
    (void)once;
    (void)argument;
    (void)context;
    UINT size = GetSystemDirectoryW(path, MAX_PATH);
    if (size && size + 11 < MAX_PATH) {
        memcpy(path + size, L"\\winmm.dll", sizeof(L"\\winmm.dll"));
        real_module = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (real_module == self_module)
            real_module = NULL;
    }
    for (unsigned i = 0; i < KW_WINMM_EXPORT_COUNT; ++i) {
        FARPROC function = real_module ? GetProcAddress(real_module, export_names[i]) : NULL;
        kw_winmm_targets[i] = function ? function : (FARPROC)missing_export;
    }
    return TRUE;
}
void kw_winmm_resolve_all(void)
{
    DWORD error = GetLastError();
    InitOnceExecuteOnce(&real_once, load_real, NULL, NULL);
    SetLastError(error);
}
#define KW_STRING_(value) #value
#define KW_STRING(value) KW_STRING_(value)
/* Tail jumps preserve the system function's calling convention and stack cleanup.
 * The resolved fast path contains no plugin work, locks or export lookups. */
#define KW_STUB(index, name)                                                                                                                         \
    __attribute__((naked)) void kw_winmm_proxy_##name(void)                                                                                          \
    {                                                                                                                                                \
        __asm__ volatile(                                                                                                                            \
            "cmpl $0,_kw_winmm_targets+4*" KW_STRING(index) "\n\t"                                                                                   \
                                                            "jne 1f\n\tpushfl\n\tpushal\n\tcall _kw_winmm_resolve_all\n\tpopal\n\tpopfl\n\t"         \
                                                            "1: jmp *_kw_winmm_targets+4*" KW_STRING(index));                                        \
    }
#define KW_WINMM_NAME(index, name, lookup) KW_STUB(index, name)
#define KW_ORDINAL(index, number) KW_STUB(index, ordinal##number)
#define KW_WINMM_ORDINAL(index, number) KW_ORDINAL(index, number)
#include "winmm_exports.inc"
#undef KW_WINMM_NAME
#undef KW_WINMM_ORDINAL
extern IMAGE_DOS_HEADER __ImageBase;
/* Constructors run under the loader lock: only capture state and arm the two
 * bounded engine callbacks. Neither runtime nor plugin DLLs load here. */
static void __attribute__((constructor)) arm_loader(void)
{
    self_module = (HMODULE)&__ImageBase;
    kw_loader_attach(self_module);
    kw_startup_arm();
}
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(module);
    return TRUE;
}
