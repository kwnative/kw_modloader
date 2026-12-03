/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "../src/core/patch_tools.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BASE ((uintptr_t)0x10000)
struct fixture {
    unsigned char *bytes;
    uint32_t length, calls, fail_at, corrupt, guard_begin, guard_end;
};
static uint32_t read_memory(void *context, uintptr_t address, void *bytes, uint32_t length)
{
    struct fixture *f = context;
    if (address < BASE || address - BASE > f->length || length > f->length - (address - BASE))
        return KWF_ERROR;
    uint32_t at = (uint32_t)(address - BASE);
    if (f->guard_end && at < f->guard_end && f->guard_begin < at + length)
        return KWF_ERROR;
    memcpy(bytes, f->bytes + at, length);
    return KWF_OK;
}
static uint32_t write_memory(void *context, uintptr_t address, const void *expected, const void *replacement, uint32_t length)
{
    struct fixture *f = context;
    unsigned char old[KWF_PATCH_BYTES];
    ++f->calls;
    if (f->calls == f->fail_at) {
        if (f->corrupt)
            f->bytes[16] = 0xee;
        return KWF_ERROR;
    }
    if (read_memory(context, address, old, length) != KWF_OK)
        return KWF_ERROR;
    if (memcmp(old, expected, length))
        return KWF_CONFLICT;
    memcpy(f->bytes + address - BASE, replacement, length);
    return KWF_OK;
}
static void put16(unsigned char *b, uint32_t at, uint16_t value)
{
    b[at] = (unsigned char)value;
    b[at + 1] = (unsigned char)(value >> 8);
}
static void put32(unsigned char *b, uint32_t at, uint32_t value)
{
    for (uint32_t i = 0; i < 4; ++i)
        b[at + i] = (unsigned char)(value >> (8 * i));
}
static uint32_t get32(const unsigned char *b)
{
    return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
static void test_transactions(void)
{
    for (uint32_t operation = 0; operation < 2; ++operation) {
        for (uint32_t failed = 0; failed <= 3; ++failed) {
            unsigned char bytes[128] = {0}, expected = 0, replacements[] = {10, 20, 30};
            struct fixture f = {0};
            f.bytes = bytes;
            f.length = sizeof(bytes);
            struct kwf_patch_memory memory = {&f, read_memory, write_memory};
            struct kwf_registry registry = {0};
            struct kwf_patch_report report = {0};
            report.size = sizeof(report);
            struct kwf_patch_edit edits[3];
            for (uint32_t i = 0; i < 3; ++i)
                edits[i] = (struct kwf_patch_edit){sizeof(edits[i]), 1, BASE + 16 + i * 8, &expected, &replacements[i]};
            assert(kwf_patch_reserve_batch(&registry, &memory, 1, edits, 3, &report) == KWF_OK);
            if (operation)
                assert(kwf_patch_transact(&registry, &memory, 1, edits, 3, KWF_PATCH_APPLY, &report) == KWF_OK);
            f.calls = 0;
            f.fail_at = failed;
            uint32_t status = kwf_patch_transact(&registry, &memory, 1, edits, 3, operation, &report);
            assert(status == (failed ? KWF_ERROR : KWF_OK));
            assert(report.completed == (failed ? failed - 1 : 3));
            assert(report.rolled_back == (failed ? failed - 1 : 0));
            assert(report.failed_index == (failed ? (operation ? 3 - failed : failed - 1) : UINT32_MAX));
            assert(!report.rollback_failed);
            for (uint32_t i = 0; i < 3; ++i) {
                uint32_t written = failed ? operation : !operation;
                assert(registry.patches[i].written == written);
                assert(bytes[16 + i * 8] == (written ? replacements[i] : 0));
            }
            kwf_registry_dispose(&registry);
        }
    }
    unsigned char bytes[128] = {0}, expected = 0, replacement = 9;
    struct fixture f = {0};
    f.bytes = bytes;
    f.length = sizeof(bytes);
    struct kwf_patch_memory memory = {&f, read_memory, write_memory};
    struct kwf_registry registry = {0};
    struct kwf_patch_report report = {0};
    report.size = sizeof(report);
    struct kwf_patch_edit edits[] = {{sizeof(*edits), 1, BASE + 16, &expected, &replacement},
                                     {sizeof(*edits), 1, BASE + 24, &expected, &replacement}};
    bytes[24] = 1;
    assert(kwf_patch_reserve_batch(&registry, &memory, 1, edits, 2, &report) == KWF_CONFLICT);
    assert(!registry.count && !f.calls);
    bytes[24] = 0;
    assert(kwf_patch_reserve_batch(&registry, &memory, 1, edits, 2, &report) == KWF_OK);
    assert(kwf_patch_reserve_batch(&registry, &memory, 2, edits, 2, &report) == KWF_CONFLICT);
    assert(registry.count == 2);
    assert(kwf_patch_reserve_batch(&registry, &memory, 1, edits, 2, &report) == KWF_OK);
    bytes[24] = 1;
    assert(kwf_patch_transact(&registry, &memory, 1, edits, 2, 0, &report) == KWF_CONFLICT);
    assert(!f.calls && bytes[16] == 0);
    bytes[24] = 0;
    f.fail_at = 2;
    f.corrupt = 1;
    assert(kwf_patch_transact(&registry, &memory, 1, edits, 2, 0, &report) == KWF_PATCH_ROLLBACK_INCOMPLETE);
    assert(report.failure_status == KWF_ERROR && report.rollback_failed == 1 && bytes[16] == 0xee);
    assert(registry.patches[0].written);
    unsigned char output[32];
    memset(output, 0x55, sizeof(output));
    assert(kwf_patch_read(&registry, &memory, BASE, sizeof(output), 1, output) == KWF_CONFLICT);
    assert(output[0] == 0x55 && output[16] == 0x55);
    struct kwf_patch_record record = {0};
    record.size = sizeof(record);
    uint32_t owner;
    assert(kwf_patch_inspect(&registry, &memory, BASE, 32, 0, &record, &owner) == KWF_OK);
    assert(owner == 1 && record.integrity == KWF_PATCH_FOREIGN_BYTES && record.current[0] == 0xee);
    assert(kwf_patch_inspect(&registry, &memory, BASE, 32, 1, &record, &owner) == KWF_OK);
    assert(record.address == BASE + 24);
    assert(kwf_patch_inspect(&registry, &memory, BASE, 32, 2, &record, &owner) == KWF_UNSUPPORTED);
    assert(kwf_patch_read(&registry, &memory, UINTPTR_MAX - 2, 4, 0, output) == KWF_ERROR);
    edits[1].address = edits[0].address;
    assert(kwf_patch_reserve_batch(&registry, &memory, 1, edits, 2, &report) == KWF_CONFLICT);
    kwf_registry_dispose(&registry);
    /* Both the expected and replacement data may alias live destinations. */
    f.calls = f.fail_at = f.corrupt = 0;
    memset(bytes, 0, sizeof(bytes));
    bytes[24] = 8;
    edits[0] = (struct kwf_patch_edit){sizeof(*edits), 1, BASE + 16, bytes + 16, bytes + 24};
    edits[1] = (struct kwf_patch_edit){sizeof(*edits), 1, BASE + 24, bytes + 24, bytes + 16};
    assert(kwf_patch_reserve_batch(&registry, &memory, 1, edits, 2, &report) == KWF_OK);
    assert(kwf_patch_transact(&registry, &memory, 1, edits, 2, 0, &report) == KWF_OK);
    assert(bytes[16] == 8 && bytes[24] == 0);
    kwf_registry_dispose(&registry);
    puts("PASS transaction preflight, reservation ownership, failure injection, rollback conflict and aliased inputs");
}
static void test_search(void)
{
    unsigned char bytes[4096] = {0};
    put16(bytes, 0, 0x5a4d);
    put32(bytes, 60, 64);
    put32(bytes, 64, 0x4550);
    put16(bytes, 68, 0x14c);
    put16(bytes, 70, 2);
    put16(bytes, 84, 224);
    put16(bytes, 88, 0x10b);
    put32(bytes, 144, sizeof(bytes));
    put32(bytes, 148, 512);
    const uint32_t table = 312;
    for (uint32_t i = 0; i < 2; ++i) {
        put32(bytes, table + i * 40 + 8, 256);
        put32(bytes, table + i * 40 + 12, 512 + i * 512);
        put32(bytes, table + i * 40 + 36, KWF_SECTION_READ | (i ? KWF_SECTION_WRITE : KWF_SECTION_EXECUTE));
    }
    struct fixture f = {0};
    f.bytes = bytes;
    f.length = sizeof(bytes);
    f.guard_begin = 768;
    f.guard_end = 1024;
    struct kwf_patch_memory memory = {&f, read_memory, write_memory};
    struct kwf_registry registry = {0};
    const unsigned char pattern[] = {0x12, 0x34, 0x56, 0x78}, replacement[] = {0x90, 0x90, 0x90, 0x90};
    memcpy(bytes + 530, pattern, sizeof(pattern));
    struct kwf_patch_search search = {0};
    search.size = sizeof(search);
    search.image = (struct kwf_patch_image){sizeof(search.image), sizeof(bytes), KWF_PATCH_CURRENT, BASE};
    search.required_sections = KWF_SECTION_EXECUTE;
    search.pattern = pattern;
    search.length = sizeof(pattern);
    struct kwf_patch_match match = {0};
    match.size = sizeof(match);
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_OK);
    assert(match.matches == 1 && match.rva == 530);
    memcpy(bytes + 1040, pattern, sizeof(pattern)); /* Non-executable matches do not count. */
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_OK);
    memcpy(bytes + 550, pattern, sizeof(pattern));
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_CONFLICT);
    assert(match.matches == 2 && !match.address);
    search.end_rva = 540;
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_OK);
    search.end_rva = 0;
    memset(bytes + 550, 0, sizeof(pattern));
    unsigned char mask[] = {255, 255, 0, 255};
    search.mask = mask;
    bytes[532] ^= 1;
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_OK);
    bytes[532] ^= 1;
    memset(mask, 0, sizeof(mask));
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_ERROR);
    search.mask = NULL;
    struct kwf_patch_edit edit = {sizeof(edit), sizeof(pattern), BASE + 530, pattern, replacement};
    struct kwf_patch_report report = {0};
    report.size = sizeof(report);
    assert(kwf_patch_reserve_batch(&registry, &memory, 1, &edit, 1, &report) == KWF_OK);
    assert(kwf_patch_transact(&registry, &memory, 1, &edit, 1, 0, &report) == KWF_OK);
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_UNSUPPORTED);
    search.image.view = KWF_PATCH_RECONSTRUCTED;
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_OK);
    bytes[530] = 0xcc;
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_CONFLICT);
    bytes[530] = 0x90;
    assert(kwf_patch_transact(&registry, &memory, 1, &edit, 1, KWF_PATCH_RESTORE, &report) == KWF_OK);
    bytes[530] = 0xaa; /* Unregistered modifications are never synthesized into known originals. */
    kwf_registry_dispose(&registry);
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_UNSUPPORTED);
    memcpy(bytes + 530, pattern, sizeof(pattern));
    struct kwf_patch_section section = {0};
    section.size = sizeof(section);
    assert(kwf_patch_section_find(&registry, &memory, &search.image, 530, 4, KWF_SECTION_EXECUTE, 0, &section) == KWF_OK);
    assert(kwf_patch_section_find(&registry, &memory, &search.image, 766, 4, KWF_SECTION_EXECUTE, 0, &section) == KWF_UNSUPPORTED);
    put32(bytes, table + 40 + 12, 600); /* Overlapping PE sections are rejected. */
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_ERROR);
    put32(bytes, table + 40 + 12, 1024);
    put32(bytes, 60, UINT32_MAX - 8);
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_ERROR);
    kwf_registry_dispose(&registry);
    puts("PASS mapped-PE search, section permissions, ambiguity, masks, inaccessible gaps and verified reconstruction");
}
static void test_engine(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    long size = ftell(file);
    assert(size >= 256 && size <= 256 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *raw = malloc((size_t)size);
    assert(raw && fread(raw, 1, (size_t)size, file) == (size_t)size);
    fclose(file);
    uint32_t nt = get32(raw + 60);
    assert(nt <= (uint32_t)size - 88);
    uint32_t image_size = get32(raw + nt + 24 + 56), headers = get32(raw + nt + 24 + 60);
    assert(image_size && image_size <= 256 * 1024 * 1024 && headers <= image_size && headers <= (uint32_t)size);
    unsigned char *mapped = calloc(1, image_size);
    assert(mapped);
    memcpy(mapped, raw, headers);
    uint32_t sections = raw[nt + 6] | (uint32_t)raw[nt + 7] << 8;
    uint32_t table = nt + 24 + (raw[nt + 20] | (uint32_t)raw[nt + 21] << 8);
    assert(table <= headers && sections <= (headers - table) / 40);
    for (uint32_t i = 0; i < sections; ++i) {
        const unsigned char *s = raw + table + i * 40;
        uint32_t start = get32(s + 12), length = get32(s + 16), offset = get32(s + 20);
        assert(start <= image_size && length <= image_size - start && offset <= (uint32_t)size && length <= (uint32_t)size - offset);
        memcpy(mapped + start, raw + offset, length);
    }
    struct fixture f = {0};
    f.bytes = mapped;
    f.length = image_size;
    struct kwf_patch_memory memory = {&f, read_memory, write_memory};
    struct kwf_registry registry = {0};
    struct kwf_patch_search search = {0};
    search.size = sizeof(search);
    search.image = (struct kwf_patch_image){sizeof(search.image), image_size, KWF_PATCH_CURRENT, BASE};
    search.required_sections = KWF_SECTION_EXECUTE;
    uint32_t entry = get32(raw + nt + 24 + 16);
    assert(entry <= image_size && 64 <= image_size - entry);
    search.pattern = mapped + entry;
    search.length = 64;
    struct kwf_patch_match match = {0};
    match.size = sizeof(match);
    assert(kwf_patch_find_unique(&registry, &memory, &search, &match) == KWF_OK);
    assert(match.rva == entry);
    printf("PASS engine mapped-PE unique entry signature: %s (RVA 0x%x)\n", path, entry);
    free(mapped);
    free(raw);
}
int main(int argc, char **argv)
{
    test_transactions();
    test_search();
    for (int i = 1; i < argc; ++i)
        test_engine(argv[i]);
    return 0;
}
