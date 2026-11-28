/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <kwf/plugin.h>
static DWORD WINAPI timers(void *unused)
{
    (void)unused;
    for (unsigned i = 0; i < 10000; ++i)
        if (!timeGetTime())
            return 1;
    return 0;
}
int main(void)
{
    HMODULE proxy = NULL;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(uintptr_t)timeGetTime,
                       &proxy);
    typedef uint32_t(__cdecl * Status)(void);
    Status status = proxy ? (Status)(uintptr_t)GetProcAddress(proxy, "KwFrameworkLoaderStatus") : NULL;
    if (!status || status() != KWF_BAD_PHASE)
        return 1;
    HANDLE threads[8];
    for (unsigned i = 0; i < 8; ++i)
        if (!(threads[i] = CreateThread(NULL, 0, timers, NULL, 0, NULL)))
            return 2;
    WaitForMultipleObjects(8, threads, TRUE, 10000);
    for (unsigned i = 0; i < 8; ++i) {
        DWORD result;
        GetExitCodeThread(threads[i], &result);
        CloseHandle(threads[i]);
        if (result)
            return 3;
    }
    TIMECAPS caps;
    MMTIME now;
    if (timeGetDevCaps(&caps, sizeof(caps)) || timeGetSystemTime(&now, sizeof(now)) || timeBeginPeriod(1) || timeEndPeriod(1))
        return 4;
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (!n || n + 11 >= MAX_PATH)
        return 5;
    memcpy(path + n, L"\\winmm.dll", sizeof(L"\\winmm.dll"));
    HMODULE real = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!real || real == proxy)
        return 6;
    unsigned names = 0;
#define KW_WINMM_NAME(index, name, lookup)                                                                                                           \
    if (GetProcAddress(real, lookup)) {                                                                                                              \
        ++names;                                                                                                                                     \
        if (!GetProcAddress(proxy, lookup))                                                                                                          \
            return 7;                                                                                                                                \
    }
#define KW_WINMM_ORDINAL(index, number)                                                                                                              \
    if (GetProcAddress(real, (LPCSTR)(uintptr_t)number) && !GetProcAddress(proxy, (LPCSTR)(uintptr_t)number))                                        \
        return 8;
#include "../src/loader/winmm_exports.inc"
#undef KW_WINMM_NAME
#undef KW_WINMM_ORDINAL
    if (status() != KWF_BAD_PHASE)
        return 9;
    printf("PASS WinMM %u named exports, legacy ordinals, stack cleanup, concurrent first use, unrelated process stays inactive\n", names);
    return 0;
}
