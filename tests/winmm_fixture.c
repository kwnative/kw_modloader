/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <kwf/loader.h>
static LONG globals_ready;
static DWORD owner_thread;
static unsigned expected_role = KWF_ROLE_RENDERED;
extern IMAGE_DOS_HEADER __ImageBase;
typedef uint32_t(__cdecl *Start)(uint32_t);
typedef uint32_t(__cdecl *Status)(void);
static HMODULE entry(void)
{
    HMODULE result = NULL;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(uintptr_t)timeGetTime,
                       &result);
    return result;
}
static int contains(const char *s, const char *needle)
{
    for (; *s; ++s) {
        const char *a = s, *b = needle;
        while (*a && *b && *a == *b) {
            ++a;
            ++b;
        }
        if (!*b)
            return 1;
    }
    return 0;
}
static void message(const char *text, DWORD size)
{
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, size, &written, NULL);
}
__declspec(dllexport) int __cdecl KwFixtureGlobalsReady(void)
{
    return globals_ready;
}
__declspec(dllexport) DWORD __cdecl KwFixtureThread(void)
{
    return owner_thread;
}
void __cdecl kw_fixture_cookie(void)
{
    owner_thread = GetCurrentThreadId();
    if (contains(GetCommandLineA(), "headless")) {
        expected_role = KWF_ROLE_HEADLESS;
        Start start = (Start)(uintptr_t)GetProcAddress(entry(), "KwFrameworkStart");
        if (!start || start(expected_role) != KWF_OK)
            ExitProcess(20);
    }
}
void __cdecl kw_fixture_globals(void)
{
    globals_ready = 1;
}
int WINAPI kw_fixture_main(HINSTANCE instance, HINSTANCE previous, LPSTR arguments, int show)
{
    (void)previous;
    if (instance != (HINSTANCE)&__ImageBase || !arguments || arguments[0] != 'f' || show != 10)
        return 21;
    HMODULE bootstrap = entry();
    Status status = (Status)(uintptr_t)GetProcAddress(bootstrap, "KwFrameworkLoaderStatus");
    Start start = (Start)(uintptr_t)GetProcAddress(bootstrap, "KwFrameworkStart");
    if (!status || !start || status() != KWF_OK || start(expected_role) != KWF_OK || start(expected_role == 1 ? 2 : 1) != KWF_ERROR)
        return 22;
    HMODULE early = GetModuleHandleW(L"kw_fixture_early.dll"), normal = GetModuleHandleW(L"kw_fixture_normal.dll");
    Status early_status = early ? (Status)(uintptr_t)GetProcAddress(early, "KwFixtureStatus") : NULL;
    Status normal_status = normal ? (Status)(uintptr_t)GetProcAddress(normal, "KwFixtureStatus") : NULL;
    if (!early_status || !normal_status || early_status() != (0x1100U | expected_role) || normal_status() != (0x1100U | expected_role))
        return 23;
    UINT begin = timeBeginPeriod(1);
    DWORD before = timeGetTime();
    Sleep(20);
    DWORD after = timeGetTime();
    UINT end = timeEndPeriod(1);
    if (begin || end || after - before < 5)
        return 24;
    static const char text[] = "PASS WinMM constructor, optional early/default startup, plugin ABI, role isolation and timer forwarding\r\n";
    message(text, sizeof(text) - 1);
    return 0;
}
