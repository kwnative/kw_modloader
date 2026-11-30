/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cpuid.h>
#include <stdint.h>
#include <string.h>
#include "bootstrap.h"
#include "startup_binding.h"
struct startup_gate {
    unsigned char *site, original[5], replacement[5];
    uintptr_t target;
};
static struct startup_gate entry_gate, main_gate;
struct crt_startup_gate {
    unsigned char *site, original[7], replacement[7];
    uintptr_t cookie;
};
static struct crt_startup_gate crt_gate;
static unsigned char *crt_trampoline __attribute__((used));
static void *crt_xsave_area __attribute__((used));
static uint32_t crt_xsave_low __attribute__((used)), crt_xsave_high __attribute__((used));
static int crt_use_xsave __attribute__((used));
static int crt_fallback, crt_ready;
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
static int write_crt_gate(int installing)
{
    DWORD protection, ignored;
    const void *expected = installing ? crt_gate.original : crt_gate.replacement;
    const void *replacement = installing ? crt_gate.replacement : crt_gate.original;
    if (memcmp(crt_gate.site, expected, sizeof(crt_gate.original)) ||
        !VirtualProtect(crt_gate.site, sizeof(crt_gate.original), PAGE_EXECUTE_READWRITE, &protection)) return 0;
    int matches = !memcmp(crt_gate.site, expected, sizeof(crt_gate.original));
    if (matches) {
        memcpy(crt_gate.site, replacement, sizeof(crt_gate.original));
        FlushInstructionCache(GetCurrentProcess(), crt_gate.site, sizeof(crt_gate.original));
    }
    return VirtualProtect(crt_gate.site, sizeof(crt_gate.original), protection, &ignored) && matches;
}
/* Preserve the incoming machine state: this boundary is reached by a jump
 * before the CRT has established its stack frame. XSAVE additionally preserves
 * OS-enabled extended vector state when the platform supports it. */
static void __cdecl __attribute__((used)) process_crt_entry(void)
{
    uint32_t cookie[2];
    DWORD last_error = GetLastError();
    if (!write_crt_gate(0)) {
        OutputDebugStringA("kw_modloader: CRT startup gate changed; plugin startup skipped\n");
        SetLastError(last_error);
        return;
    }
    if (!crt_fallback) { SetLastError(last_error); return; }
    /* Do not assume that another entry detour ran the security initializer.
     * If it did not, preserve the early-phase contract by skipping plugins. */
    memcpy(cookie, (const void *)crt_gate.cookie, sizeof(cookie));
    if (cookie[0] == 0xbb40e64eU || !(cookie[0] & 0xffff0000U) || cookie[1] != ~cookie[0]) {
        OutputDebugStringA("kw_modloader: security cookie not initialized; plugin startup skipped\n");
        SetLastError(last_error);
        return;
    }
    kw_loader_early();
    crt_ready = 1;
    SetLastError(last_error);
}
static void __attribute__((naked, used)) crt_entry(void)
{
    __asm__ volatile("pushfl\n\tpushal\n\tmovl %esp,%ebx\n\tcmpl $0,_crt_use_xsave\n\tje 1f\n\t"
                     "movl _crt_xsave_area,%ecx\n\tmovl _crt_xsave_low,%eax\n\tmovl _crt_xsave_high,%edx\n\t"
                     "xsave (%ecx)\n\tcall _process_crt_entry\n\t"
                     "movl _crt_xsave_area,%ecx\n\tmovl _crt_xsave_low,%eax\n\tmovl _crt_xsave_high,%edx\n\t"
                     "xrstor (%ecx)\n\tjmp 2f\n"
                     "1:\tsubl $528,%esp\n\tandl $-16,%esp\n\tfxsave (%esp)\n\tcall _process_crt_entry\n\tfxrstor (%esp)\n"
                     "2:\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\tjmp *_crt_trampoline");
}
static int WINAPI game_main(HINSTANCE instance, HINSTANCE previous, LPSTR arguments, int show)
{
    typedef int(WINAPI * GameMain)(HINSTANCE, HINSTANCE, LPSTR, int);
    (void)write_gate(&main_gate, 0);
    if (!crt_fallback || crt_ready)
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
static int prepare_crt_state(unsigned feature_ecx)
{
    unsigned eax, ebx, ecx, edx, low, high;
    if (!(feature_ecx & bit_XSAVE) || !(feature_ecx & bit_OSXSAVE)) return 1;
    if (__get_cpuid_max(0, NULL) < 0x0d) return 0;
    __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    __cpuid_count(0x0d, 0, eax, ebx, ecx, edx);
    if ((low & 3u) != 3u || (low & ~eax) || (high & ~edx) || ebx < 576u || ebx > 1024u * 1024u) return 0;
    crt_xsave_area = VirtualAlloc(NULL, ebx, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!crt_xsave_area || ((uintptr_t)crt_xsave_area & 63u)) return 0;
    crt_xsave_low = low;
    crt_xsave_high = high;
    crt_use_xsave = 1;
    return 1;
}
static void release_crt_state(void)
{
    if (crt_xsave_area) VirtualFree(crt_xsave_area, 0, MEM_RELEASE);
    crt_xsave_area = NULL;
    crt_use_xsave = 0;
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
    if (binding.entry_detoured) {
        unsigned eax, ebx, ecx, edx;
        DWORD ignored;
        uint32_t displacement;
        if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx) || !(edx & bit_FXSAVE) || !(edx & bit_SSE) ||
            !IsProcessorFeaturePresent(PF_XMMI_INSTRUCTIONS_AVAILABLE)) return;
        if (!prepare_crt_state(ecx)) { release_crt_state(); return; }
        crt_gate.site = image + binding.crt_entry;
        crt_gate.cookie = (uintptr_t)kw_start_u32(image + binding.cookie_target + 7);
        memcpy(crt_gate.original, crt_gate.site, sizeof(crt_gate.original));
        crt_trampoline = VirtualAlloc(NULL, 12, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!crt_trampoline) { release_crt_state(); return; }
        memcpy(crt_trampoline, crt_gate.original, sizeof(crt_gate.original));
        crt_trampoline[7] = 0xe9;
        displacement = (uint32_t)((uintptr_t)(crt_gate.site + 7) - (uintptr_t)(crt_trampoline + 12));
        memcpy(crt_trampoline + 8, &displacement, 4);
        FlushInstructionCache(GetCurrentProcess(), crt_trampoline, 12);
        if (!VirtualProtect(crt_trampoline, 12, PAGE_EXECUTE_READ, &ignored)) {
            VirtualFree(crt_trampoline, 0, MEM_RELEASE); crt_trampoline = NULL; release_crt_state(); return;
        }
        crt_gate.replacement[0] = 0xe9;
        displacement = (uint32_t)((uintptr_t)crt_entry - (uintptr_t)(crt_gate.site + 5));
        memcpy(crt_gate.replacement + 1, &displacement, 4);
        crt_gate.replacement[5] = crt_gate.replacement[6] = 0x90;
        crt_fallback = 1;
        if (!write_crt_gate(1)) {
            crt_fallback = 0;
            if (memcmp(crt_gate.site, crt_gate.replacement, sizeof(crt_gate.replacement)) || write_crt_gate(0)) {
                VirtualFree(crt_trampoline, 0, MEM_RELEASE); crt_trampoline = NULL; release_crt_state();
            }
            return;
        }
        if (!write_gate(&main_gate, 1)) {
            int main_restored = memcmp(main_gate.site, main_gate.replacement, sizeof(main_gate.replacement)) || write_gate(&main_gate, 0);
            if (write_crt_gate(0)) { VirtualFree(crt_trampoline, 0, MEM_RELEASE); crt_trampoline = NULL; release_crt_state(); }
            if (main_restored) crt_fallback = 0;
        }
        return;
    }
    if (!write_gate(&entry_gate, 1))
        return;
    if (!write_gate(&main_gate, 1))
        (void)write_gate(&entry_gate, 0);
}
