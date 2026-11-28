/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <kwf/loader.h>
#include "bootstrap.h"
typedef uint32_t(KWF_CALL *runtime_initialize_fn)(HMODULE, uint32_t);
static HMODULE loader_module, runtime_module;
static INIT_ONCE runtime_once = INIT_ONCE_STATIC_INIT;
static runtime_initialize_fn initialize_normal, initialize_early;
static uint32_t selected_role = KWF_ROLE_RENDERED, start_result = KWF_BAD_PHASE;
static int early_complete, normal_complete;
static uint32_t early_result;
static BOOL CALLBACK load_runtime(PINIT_ONCE once, PVOID role, PVOID *context)
{
    wchar_t path[MAX_PATH], *end;
    (void)once;
    (void)context;
    selected_role = (uint32_t)(uintptr_t)role;
    start_result = KWF_ERROR;
    DWORD n = GetModuleFileNameW(loader_module, path, MAX_PATH);
    if (!n || n >= MAX_PATH || !(end = wcsrchr(path, L'\\')) || (size_t)(end + 1 - path) + 15 > MAX_PATH)
        return TRUE;
    memcpy(end + 1, L"kw_runtime.dll", sizeof(L"kw_runtime.dll"));
    runtime_module = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (runtime_module) {
        initialize_normal = (runtime_initialize_fn)(uintptr_t)GetProcAddress(runtime_module, "KwFrameworkInitialize");
        initialize_early = (runtime_initialize_fn)(uintptr_t)GetProcAddress(runtime_module, "KwFrameworkInitializeEarly");
    }
    if (!initialize_normal || !initialize_early)
        OutputDebugStringA("kw_modloader: matched WinMM/runtime startup components unavailable\n");
    return TRUE;
}
void kw_loader_attach(HMODULE module)
{
    loader_module = module;
}
static uint32_t advance(uint32_t role, int early)
{
    if (role != KWF_ROLE_RENDERED && role != KWF_ROLE_HEADLESS)
        return KWF_ERROR;
    if (!InitOnceExecuteOnce(&runtime_once, load_runtime, (void *)(uintptr_t)role, NULL) || role != selected_role)
        return KWF_ERROR;
    if (normal_complete)
        return start_result;
    if (early && early_complete)
        return early_result;
    runtime_initialize_fn function = early ? initialize_early : initialize_normal;
    if (!function)
        return start_result;
    uint32_t result = function(loader_module, selected_role);
    if (result != KWF_BAD_PHASE) {
        if (early) {
            early_complete = 1;
            early_result = result;
            start_result = result == KWF_OK ? KWF_BAD_PHASE : result;
        } else {
            normal_complete = 1;
            start_result = result;
        }
    }
    return result;
}
KWF_EXPORT uint32_t KWF_CALL KwFrameworkStart(uint32_t role)
{
    return advance(role, 0);
}
KWF_EXPORT uint32_t KWF_CALL KwFrameworkLoaderStatus(void)
{
    return start_result;
}
KWF_EXPORT uint32_t __stdcall KwFrameworkStartInjected(void *role)
{
    return KwFrameworkStart((uint32_t)(uintptr_t)role);
}
void kw_loader_early(void)
{
    (void)advance(selected_role, 1);
}
void kw_loader_normal(void)
{
    (void)advance(selected_role, 0);
}
