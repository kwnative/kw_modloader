/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 * Executes a synthetic x86 CRT gate under Linux; no game image is executed. */
#define _GNU_SOURCE
#include <sys/mman.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/loader/startup_gate.c"

/* MinGW prepends underscores; expose the names used by its naked wrapper. */
__asm__(".globl _process_crt_entry\n.set _process_crt_entry,process_crt_entry\n"
        ".globl _crt_trampoline\n.set _crt_trampoline,crt_trampoline\n"
        ".globl _crt_use_xsave\n.set _crt_use_xsave,crt_use_xsave\n"
        ".globl _crt_xsave_area\n.set _crt_xsave_area,crt_xsave_area\n"
        ".globl _crt_xsave_low\n.set _crt_xsave_low,crt_xsave_low\n"
        ".globl _crt_xsave_high\n.set _crt_xsave_high,crt_xsave_high\n");

static unsigned char *fixture;
static int early_calls, normal_calls, avx_enabled;
static unsigned protect_calls, fail_protect_call;
static unsigned alloc_calls, fail_alloc_call;
static DWORD mock_last_error;
static int mock_no_sse;
void kw_loader_attach(HMODULE module) { (void)module; }
void kw_loader_early(void)
{
    const uint32_t reset_mxcsr = 0x1f80;
    ++early_calls;
    mock_last_error = 0x789;
    if (avx_enabled) __asm__ volatile("vpxor %%ymm0,%%ymm0,%%ymm0" ::: "xmm0");
    else __asm__ volatile("pxor %%xmm0,%%xmm0" ::: "xmm0");
    __asm__ volatile("fninit\n\tldmxcsr %0" :: "m"(reset_mxcsr) : "memory");
}
void kw_loader_normal(void) { ++normal_calls; }
BOOL IsProcessorFeaturePresent(DWORD feature) { return !mock_no_sse && feature == PF_XMMI_INSTRUCTIONS_AVAILABLE; }
DWORD GetLastError(void) { return mock_last_error; }
void SetLastError(DWORD value) { mock_last_error = value; }
HMODULE GetModuleHandleW(const wchar_t *name) { (void)name; return fixture; }
HANDLE GetCurrentProcess(void) { return NULL; }
BOOL FlushInstructionCache(HANDLE process, const void *p, size_t n) { (void)process; (void)p; (void)n; return 1; }
BOOL VirtualProtect(void *p, size_t n, DWORD protection, DWORD *old)
{
    (void)p; (void)n; (void)protection;
    if (++protect_calls == fail_protect_call) return 0;
    *old = PAGE_EXECUTE_READWRITE; return 1;
}
void *VirtualAlloc(void *p, size_t n, DWORD allocation, DWORD protection)
{
    (void)p; (void)allocation; (void)protection;
    if (++alloc_calls == fail_alloc_call) return NULL;
    void *result = mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return result == MAP_FAILED ? NULL : result;
}
BOOL VirtualFree(void *p, size_t n, DWORD mode) { (void)n; (void)mode; return munmap(p, 4096) == 0; }
void OutputDebugStringA(const char *message) { (void)message; }
static void u16(unsigned char *p, uint16_t v) { memcpy(p, &v, 2); }
static void u32(unsigned char *p, uint32_t v) { memcpy(p, &v, 4); }
static void branch(unsigned char *at, unsigned char opcode, unsigned char *target)
{ at[0] = opcode; u32(at + 1, (uint32_t)(uintptr_t)target - (uint32_t)(uintptr_t)(at + 5)); }

int main(int argc, char **argv)
{
    static const unsigned char prefix[] = {0xf6,0x45,0xc4,1,0x74,6,0x0f,0xb7,0x45,0xc8,0xeb,3,0x6a,0x0a,0x58,0x50,0x56,0x6a,0,0x68};
    static const unsigned char cookie_prefix[] = {0x55,0x8b,0xec,0x83,0xec,0x10,0xa1};
    static const unsigned char cookie_suffix[] = {0x83,0x65,0xf8,0,0x83,0x65,0xfc,0,0x53,0x57,0xbf,0x4e,0xe6,0x40,0xbb};
    unsigned char *nt, *opt, *section, *entry, *crt, *main_pattern, *cookie;
    uint32_t base;
    int bad_cookie = argc > 1 && !strcmp(argv[1], "uninitialized");
    int bad_complement = argc > 1 && !strcmp(argv[1], "bad-complement");
    int bad_layout = argc > 1 && !strcmp(argv[1], "bad-layout");
    int duplicate = argc > 1 && !strcmp(argv[1], "duplicate-cookie");
    int rollback = argc > 1 && !strcmp(argv[1], "rollback");
    int rollback_after_write = argc > 1 && !strcmp(argv[1], "rollback-after-write");
    int rollback_crt = argc > 1 && !strcmp(argv[1], "rollback-crt-after-write");
    int no_state_memory = argc > 1 && !strcmp(argv[1], "state-allocation-fails");
    int no_trampoline_memory = argc > 1 && !strcmp(argv[1], "trampoline-allocation-fails");
    mock_no_sse = argc > 1 && !strcmp(argv[1], "os-without-sse");
    fixture = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(fixture != MAP_FAILED);
    base = (uint32_t)(uintptr_t)fixture;
    u16(fixture, 0x5a4d); u32(fixture + 60, 0x80);
    nt = fixture + 0x80; u32(nt, 0x4550); u16(nt + 4, 0x14c); u16(nt + 6, 2); u16(nt + 20, 0xe0);
    opt = nt + 24; u16(opt, 0x10b); u32(opt + 16, 0x1000); u32(opt + 56, 0x10000);
    section = opt + 0xe0;
    u32(section + 8, 0x4000); u32(section + 12, 0x1000); u32(section + 36, 0x60000000);
    section += 40; u32(section + 8, 0x1000); u32(section + 12, 0x5000); u32(section + 36, 0xc0000000);
    entry = fixture + 0x1000; crt = fixture + 0x2000; main_pattern = crt + 0x100; cookie = fixture + 0x3000;
    branch(entry, 0xe9, fixture + 0x1800); branch(entry + 5, 0xe9, crt);
    crt[0] = 0x6a; crt[1] = 0x58; crt[2] = 0x68; u32(crt + 3, base + 0x5100);
    branch(crt + 7, 0xe8, fixture + 0x3100); crt[12] = 0xc3;
    fixture[0x3100] = 0xc2; fixture[0x3101] = 8; fixture[0x3102] = 0;
    memcpy(cookie, cookie_prefix, sizeof(cookie_prefix)); u32(cookie + 7, base + 0x5000);
    memcpy(cookie + 11, cookie_suffix, sizeof(cookie_suffix));
    u32(fixture + 0x5000, bad_cookie ? 0xbb40e64eU : 0x12345678U);
    u32(fixture + 0x5004, bad_complement ? 0 : (bad_cookie ? ~0xbb40e64eU : ~0x12345678U));
    memcpy(main_pattern, prefix, sizeof(prefix)); u32(main_pattern + 20, base);
    branch(main_pattern + 24, 0xe8, fixture + 0x3200);
    main_pattern[29] = 0xa3; u32(main_pattern + 30, base + 0x5008);
    main_pattern[34] = 0x83; main_pattern[35] = 0x3d; u32(main_pattern + 36, base + 0x500c); main_pattern[40] = 0;
    fixture[0x3200] = 0xb8; u32(fixture + 0x3201, 123); fixture[0x3205] = 0xc2; fixture[0x3206] = 16;
    if (bad_layout) crt[0] ^= 1;
    if (duplicate) memcpy(fixture + 0x3300, cookie, 26);
    if (rollback) fail_protect_call = 3;
    if (rollback_after_write) fail_protect_call = 4;
    if (rollback_crt) fail_protect_call = 2;
    if (no_state_memory) fail_alloc_call = 1;
    if (no_trampoline_memory) {
        unsigned a, b, c, d;
        fail_alloc_call = __get_cpuid(1, &a, &b, &c, &d) && (c & bit_XSAVE) && (c & bit_OSXSAVE) ? 2 : 1;
    }
    unsigned char original_entry[5], original_main[5];
    memcpy(original_entry, entry, 5); memcpy(original_main, main_pattern + 24, 5);
    kw_startup_arm();
    if (bad_layout || duplicate || rollback || rollback_after_write || rollback_crt || no_state_memory || no_trampoline_memory ||
        mock_no_sse) {
        assert(!memcmp(entry, original_entry, 5) && crt[0] == (bad_layout ? (0x6a ^ 1) : 0x6a) &&
               !memcmp(main_pattern + 24, original_main, 5) && !early_calls && !normal_calls);
        puts("PASS detoured CRT startup: unsupported or failed installation leaves original code");
        return 0;
    }
    assert(!memcmp(entry, original_entry, 5) && crt[0] == 0xe9 && main_pattern[24] == 0xe8);
    avx_enabled = crt_use_xsave && (crt_xsave_low & 4u);
    SetLastError(0x1234);
    {
        static const unsigned char expected[32] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,
                                                   17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32};
        unsigned char observed[32];
        uint16_t expected_control = 0x077f, observed_control;
        uint32_t expected_mxcsr = 0x5f80, observed_mxcsr;
        float x87_value;
        if (avx_enabled) {
            __asm__ volatile("fldcw %4\n\tldmxcsr %5\n\tvmovdqu %6,%%ymm0\n\tfld1\n\tcall *%7\n\t"
                             "vmovdqu %%ymm0,%0\n\tfstps %1\n\tfnstcw %2\n\tstmxcsr %3"
                             : "=m"(observed), "=m"(x87_value), "=m"(observed_control), "=m"(observed_mxcsr)
                             : "m"(expected_control), "m"(expected_mxcsr), "m"(expected), "r"(crt)
                             : "eax", "ecx", "edx", "xmm0", "cc", "memory");
        } else {
            __asm__ volatile("fldcw %4\n\tldmxcsr %5\n\tmovdqu %6,%%xmm0\n\tfld1\n\tcall *%7\n\t"
                             "movdqu %%xmm0,%0\n\tfstps %1\n\tfnstcw %2\n\tstmxcsr %3"
                             : "=m"(observed), "=m"(x87_value), "=m"(observed_control), "=m"(observed_mxcsr)
                             : "m"(expected_control), "m"(expected_mxcsr), "m"(expected), "r"(crt)
                             : "eax", "ecx", "edx", "xmm0", "cc", "memory");
        }
        assert(!memcmp(expected, observed, avx_enabled ? 32 : 16) && x87_value == 1.0f && observed_control == expected_control &&
               observed_mxcsr == expected_mxcsr);
    }
    assert(GetLastError() == 0x1234);
    assert(crt[0] == 0x6a && early_calls == !(bad_cookie || bad_complement));
    assert(game_main(NULL, NULL, NULL, 0) == 123);
    assert(normal_calls == !(bad_cookie || bad_complement));
    printf("PASS detoured CRT startup: %s; state=%s\n", (bad_cookie || bad_complement) ? "invalid cookie fails closed" : "early and normal phases",
           avx_enabled ? "AVX" : "x87/XMM");
    return 0;
}
