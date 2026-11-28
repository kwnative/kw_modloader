/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "bootstrap.h"
#include "startup_binding.h"
struct startup_gate {
    unsigned char *site, original[5], replacement[5];
    uintptr_t target;
};
static struct startup_gate entry_gate, main_gate;
static int write_gate(struct startup_gate *gate, int installing)
{
    DWORD protection, ignored;
    const void *expected = installing ? gate->original : gate->replacement;
    const void *replacement = installing ? gate->replacement : gate->original;
    if (memcmp(gate->site, expected, 5) || !VirtualProtect(gate->site, 5, PAGE_EXECUTE_READWRITE, &protection))
        return 0;
    int matches = !memcmp(gate->site, expected, 5);
    if (matches) {
        memcpy(gate->site, replacement, 5);
        FlushInstructionCache(GetCurrentProcess(), gate->site, 5);
    }
    int restored = VirtualProtect(gate->site, 5, protection, &ignored) != 0;
    return matches && restored;
}
static void __cdecl process_entry(void)
{
    typedef void(__cdecl * CookieInitialize)(void);
    (void)write_gate(&entry_gate, 0);
    ((CookieInitialize)entry_gate.target)();
    kw_loader_early();
}
static int WINAPI game_main(HINSTANCE instance, HINSTANCE previous, LPSTR arguments, int show)
{
    typedef int(WINAPI * GameMain)(HINSTANCE, HINSTANCE, LPSTR, int);
    (void)write_gate(&main_gate, 0);
    kw_loader_normal();
    return ((GameMain)main_gate.target)(instance, previous, arguments, show);
}
static void prepare_gate(struct startup_gate *gate, unsigned char *image, uint32_t rva, uint32_t target, uintptr_t replacement)
{
    gate->site = image + rva;
    gate->target = (uintptr_t)(image + target);
    memcpy(gate->original, gate->site, 5);
    gate->replacement[0] = 0xe8;
    uint32_t displacement = (uint32_t)(replacement - (uintptr_t)(gate->site + 5));
    memcpy(gate->replacement + 1, &displacement, 4);
}
void kw_startup_arm(void)
{
    unsigned char *image = (unsigned char *)GetModuleHandleW(NULL);
    if (!image || kw_start_u16(image) != 0x5a4d)
        return;
    uint32_t nt = kw_start_u32(image + 60);
    if (nt > 0x100000 || kw_start_u32(image + nt) != 0x4550)
        return;
    uint32_t size = kw_start_u32(image + nt + 24 + 56);
    struct kw_startup_binding binding;
    if (!kw_startup_find(image, size, (uint32_t)(uintptr_t)image, &binding)) {
        OutputDebugStringA("kw_modloader: unsupported automatic startup boundary; explicit startup API remains available\n");
        return;
    }
    prepare_gate(&entry_gate, image, binding.entry_call, binding.entry_target, (uintptr_t)process_entry);
    prepare_gate(&main_gate, image, binding.main_call, binding.main_target, (uintptr_t)game_main);
    if (!write_gate(&entry_gate, 1))
        return;
    if (!write_gate(&main_gate, 1))
        (void)write_gate(&entry_gate, 0);
}
