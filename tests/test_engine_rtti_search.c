/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 * Compare sparse RTTI discovery with the previous exhaustive implementation. */
#include "../src/engine/engine_address.c"
#include <assert.h>
#include <stdio.h>
static uint32_t reference_rtti(const struct engine_symbol *symbol)
{
    uint32_t i, j, k, descriptor = 0, locator = 0, result = 0;
    size_t n = strlen(symbol->name) + 1U;
    for (i = 0; i < engine.section_count; ++i) {
        const struct engine_section *s = &engine.sections[i];
        if (!(s->flags & 0x40000000U) || (s->flags & 0x20000000U) || s->size < n)
            continue;
        for (j = 8; j + n <= s->size; ++j)
            if (engine.image[s->start + j] == '.' && !memcmp(engine.image + s->start + j, symbol->name, n)) {
                if (descriptor)
                    return 0;
                descriptor = engine.base + s->start + j - 8U;
            }
    }
    if (!descriptor)
        return 0;
    for (i = 0; i < engine.section_count; ++i) {
        const struct engine_section *s = &engine.sections[i];
        if (!(s->flags & 0x40000000U) || (s->flags & 0xa0000000U) || s->size < 20)
            continue;
        for (j = 0; j + 20 <= s->size; j += 4) {
            const unsigned char *p = engine.image + s->start + j;
            if (engine_u32(p) != 0 || engine_u32(p + 4) != symbol->argument || engine_u32(p + 8) != 0 || engine_u32(p + 12) != descriptor ||
                !engine_va_span(engine_u32(p + 16), 16))
                continue;
            if (locator)
                return 0;
            locator = engine.base + s->start + j;
        }
    }
    if (!locator)
        return 0;
    for (i = 0; i < engine.section_count; ++i) {
        const struct engine_section *s = &engine.sections[i];
        if (!(s->flags & 0x40000000U) || (s->flags & 0xa0000000U) || s->size < 8)
            continue;
        for (k = 0; k + 8 <= s->size; k += 4)
            if (engine_u32(engine.image + s->start + k) == locator && engine_executable(engine_u32(engine.image + s->start + k + 4))) {
                if (result)
                    return 0;
                result = engine.base + s->start + k + 4;
            }
    }
    return result;
}
static uint32_t next_random(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state;
}
static void put32(unsigned char *bytes, uint32_t at, uint32_t value)
{
    memcpy(bytes + at, &value, 4);
}
int main(void)
{
    unsigned char bytes[1024];
    uint32_t random = 0x7137a55u;
    const char name[] = ".?AVFixture@@";
    struct engine_symbol symbol = {.kind = ENGINE_RTTI, .argument = 4, .name = name};
    for (unsigned trial = 0; trial < 10000; ++trial) {
        for (unsigned i = 0; i < sizeof(bytes); ++i)
            bytes[i] = (unsigned char)(next_random(&random) >> 24);
        memset(&engine, 0, sizeof(engine));
        engine.image = bytes;
        engine.size = sizeof(bytes);
        engine.base = 0x10000;
        engine.section_count = 3;
        engine.sections[0] = (struct engine_section){32, 96, 0x60000000};
        engine.sections[1] = (struct engine_section){160, 384, 0x40000000};
        engine.sections[2] = (struct engine_section){576, 448, 0xc0000000};
        unsigned variant = trial % 11;
        uint32_t literal = variant == 10 ? 544 - sizeof(name) : 584 + next_random(&random) % (1024 - 584 - sizeof(name) + 1);
        memcpy(bytes + literal, name, sizeof(name));
        memset(bytes + 192, 0, 20);
        put32(bytes, 196, symbol.argument);
        put32(bytes, 204, engine.base + literal - 8);
        put32(bytes, 208, engine.base + 800);
        put32(bytes, 320, engine.base + 192);
        put32(bytes, 324, engine.base + 64);
        if (variant == 1)
            bytes[literal] = '!';
        if (variant == 2)
            memcpy(bytes + 480, name, sizeof(name));
        if (variant == 3)
            memcpy(bytes + 224, bytes + 192, 20);
        if (variant == 4)
            memcpy(bytes + 352, bytes + 320, 8);
        if (variant == 5)
            put32(bytes, 208, engine.base + 1017);
        if (variant == 6)
            put32(bytes, 196, symbol.argument + 4);
        if (variant == 7)
            engine.sections[2].flags = 0x80000000;
        if (variant == 8)
            engine.sections[1].flags |= 0x80000000;
        if (variant == 9)
            put32(bytes, 324, engine.base + 600);
        uint32_t expected = reference_rtti(&symbol);
        assert(engine_rtti(&symbol) == expected);
        if (!variant || variant == 10)
            assert(expected == engine.base + 324);
        else
            assert(!expected);
    }
    puts("PASS 10000 RTTI searches: exact names, duplicate names/locators/vtables, section permissions, pointer bounds and end-of-section names");
    return 0;
}
