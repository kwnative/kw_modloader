/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#ifndef KWMOD_STARTUP_BINDING_H
#define KWMOD_STARTUP_BINDING_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
struct kw_startup_binding {
    uint32_t entry_call, entry_target, main_call, main_target;
    uint32_t crt_entry, cookie_target;
    int entry_detoured;
};
static uint16_t kw_start_u16(const unsigned char *p)
{
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}
static uint32_t kw_start_u32(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
static int kw_start_span(size_t size, uint32_t offset, size_t length)
{
    return offset <= size && length <= size - offset;
}
static int kw_start_code(const unsigned char *p, size_t size, uint32_t sections, unsigned count, uint32_t rva, size_t length)
{
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *s = p + sections + i * 40;
        uint32_t start = kw_start_u32(s + 12), bytes = kw_start_u32(s + 8);
        if ((kw_start_u32(s + 36) & 0x20000000U) && rva >= start && rva - start <= bytes && length <= bytes - (rva - start) &&
            kw_start_span(size, rva, length))
            return 1;
    }
    return 0;
}
static int kw_start_writable_data(const unsigned char *p, size_t size, uint32_t sections, unsigned count, uint32_t rva, size_t length)
{
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *s = p + sections + i * 40;
        uint32_t start = kw_start_u32(s + 12), bytes = kw_start_u32(s + 8), flags = kw_start_u32(s + 36);
        if ((flags & 0xc0000000U) == 0xc0000000U && !(flags & 0x20000000U) && rva >= start &&
            rva - start <= bytes && length <= bytes - (rva - start) && kw_start_span(size, rva, length)) return 1;
    }
    return 0;
}
/* Pure bounded discovery: PE entry/relative branches plus the unique VC80 CRT
 * WinMain argument/call sequence. No reference address, hash or input API. */
static int kw_startup_find(const void *image, size_t available, uint32_t loaded_base, struct kw_startup_binding *out)
{
    const unsigned char *p = (const unsigned char *)image;
    struct kw_startup_binding result = {0, 0, 0, 0, 0, 0, 0};
    if (!p || !out || available < 64 || kw_start_u16(p) != 0x5a4d)
        return 0;
    uint32_t nt = kw_start_u32(p + 60);
    if (!kw_start_span(available, nt, 24) || kw_start_u32(p + nt) != 0x4550 || kw_start_u16(p + nt + 4) != 0x14c)
        return 0;
    unsigned count = kw_start_u16(p + nt + 6), optional = kw_start_u16(p + nt + 20);
    uint32_t opt = nt + 24;
    if (!count || count > 96 || optional < 96 || !kw_start_span(available, opt, optional) || kw_start_u16(p + opt) != 0x10b)
        return 0;
    uint32_t size = kw_start_u32(p + opt + 56), sections = opt + optional, entry = kw_start_u32(p + opt + 16);
    if (!size || size > available || !kw_start_span(size, sections, (size_t)count * 40) || !kw_start_code(p, size, sections, count, entry, 10))
        return 0;
    if ((p[entry] != 0xe8 && p[entry] != 0xe9) || p[entry + 5] != 0xe9)
        return 0;
    uint32_t cookie = p[entry] == 0xe8 ? entry + 5 + kw_start_u32(p + entry + 1) : 0;
    uint32_t crt = entry + 10 + kw_start_u32(p + entry + 6);
    if ((cookie && !kw_start_code(p, size, sections, count, cookie, 1)) || !kw_start_code(p, size, sections, count, crt, 41))
        return 0;
    if (!cookie) {
        /* The entry call is already detoured. Locate the CRT cookie routine
         * independently, and require the exact relocatable CRT prologue that
         * the alternate gate can safely preserve in its trampoline. */
        static const unsigned char cookie_prefix[] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x10, 0xa1};
        static const unsigned char cookie_suffix[] = {0x83, 0x65, 0xf8, 0, 0x83, 0x65, 0xfc, 0, 0x53, 0x57, 0xbf, 0x4e, 0xe6, 0x40, 0xbb};
        unsigned cookie_matches = 0;
        if (p[crt] != 0x6a || p[crt + 1] != 0x58 || p[crt + 2] != 0x68 || p[crt + 7] != 0xe8)
            return 0;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned char *section = p + sections + i * 40;
            uint32_t start = kw_start_u32(section + 12), bytes = kw_start_u32(section + 8);
            if (!(kw_start_u32(section + 36) & 0x20000000U) || !kw_start_span(size, start, bytes) || bytes < 26)
                continue;
            for (uint32_t j = 0; j <= bytes - 26; ++j) {
                uint32_t at = start + j, address;
                if (memcmp(p + at, cookie_prefix, sizeof(cookie_prefix)) ||
                    memcmp(p + at + 11, cookie_suffix, sizeof(cookie_suffix))) continue;
                address = kw_start_u32(p + at + 7);
                if (address < loaded_base || !kw_start_writable_data(p, size, sections, count, address - loaded_base, 8)) continue;
                cookie = at;
                ++cookie_matches;
            }
        }
        if (cookie_matches != 1) return 0;
        result.entry_detoured = 1;
    }
    static const unsigned char prefix[] = {0xf6, 0x45, 0xc4, 1,    0x74, 6,    0x0f, 0xb7, 0x45, 0xc8,
                                           0xeb, 3,    0x6a, 0x0a, 0x58, 0x50, 0x56, 0x6a, 0,    0x68};
    unsigned matches = 0;
    for (uint32_t n = 0; n < 0x600 && kw_start_code(p, size, sections, count, crt + n, 41); ++n) {
        uint32_t at = crt + n;
        if (memcmp(p + at, prefix, sizeof(prefix)) || kw_start_u32(p + at + 20) != loaded_base || p[at + 24] != 0xe8 || p[at + 29] != 0xa3 ||
            p[at + 34] != 0x83 || p[at + 35] != 0x3d || p[at + 40] != 0)
            continue;
        uint32_t target = at + 29 + kw_start_u32(p + at + 25);
        uint32_t result_global = kw_start_u32(p + at + 30), managed_global = kw_start_u32(p + at + 36);
        if (!kw_start_code(p, size, sections, count, target, 1) || result_global < loaded_base || managed_global < loaded_base ||
            !kw_start_span(size, result_global - loaded_base, 4) || !kw_start_span(size, managed_global - loaded_base, 4))
            continue;
        result.entry_call = entry;
        result.entry_target = cookie;
        result.main_call = at + 24;
        result.main_target = target;
        result.crt_entry = crt;
        result.cookie_target = cookie;
        ++matches;
    }
    if (matches != 1)
        return 0;
    *out = result;
    return 1;
}
#endif
