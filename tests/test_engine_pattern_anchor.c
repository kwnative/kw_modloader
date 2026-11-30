/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 * Differential checks for unique masked pattern resolution.
 */
#include "../src/engine/engine_address.c"
#include <assert.h>
#include <stdio.h>

static uint32_t random32(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state;
}
int main(void)
{
    unsigned char data[4128], bytes[24], mask[24];
    uint32_t state = 0x9b8d6351u;
    for (unsigned round = 0; round < 10000; ++round) {
        struct engine_symbol pattern = {0};
        unsigned count = 0;
        uint32_t expected = 0;
        size_t length = 4 + random32(&state) % 21;
        for (size_t i = 0; i < sizeof(data); ++i) data[i] = (unsigned char)(random32(&state) >> 24);
        for (size_t i = 0; i < length; ++i) {
            bytes[i] = (unsigned char)(random32(&state) >> 24);
            switch (random32(&state) % 3) { case 0: mask[i] = 0; break; case 1: mask[i] = 0xf0; break; default: mask[i] = 0xff; }
        }
        if (round % 5 == 0) {
            for (size_t i = 0; i < length; ++i) if (mask[i] == 0xff) mask[i] = 0xf0;
            mask[0] = 0xf0;
        } else mask[random32(&state) % length] = 0xff;
        for (unsigned copy = 0; copy < round % 3; ++copy) {
            size_t at = 128 + copy * 2048;
            for (size_t j = 0; j < length; ++j) data[at + j] = (data[at + j] & ~mask[j]) | (bytes[j] & mask[j]);
        }
        memset(&engine, 0, sizeof(engine));
        memset(engine_byte_frequency, 0, sizeof(engine_byte_frequency));
        engine.image = data; engine.section_count = 2;
        engine.sections[0] = (struct engine_section){16, 2048, 0x60000000u};
        engine.sections[1] = (struct engine_section){2064, 2048, round % 7 ? 0x60000000u : 0x40000000u};
        for (unsigned section = 0; section < engine.section_count; ++section)
            if ((engine.sections[section].flags & 0x60000000u) == 0x60000000u)
                for (size_t i = engine.sections[section].start; i < engine.sections[section].start + engine.sections[section].size; ++i)
                    ++engine_byte_frequency[data[i]];
        pattern.bytes = bytes; pattern.mask = mask; pattern.length = (uint32_t)length;
        for (unsigned section = 0; section < engine.section_count && count < 2; ++section) {
            const struct engine_section *s = &engine.sections[section];
            if ((s->flags & 0x60000000u) != 0x60000000u) continue;
            for (size_t i = s->start; i <= s->start + s->size - length; ++i) {
                if (!engine_masked(data + i, bytes, mask, length)) continue;
                expected = (uint32_t)i;
                if (++count > 1) { expected = 0; break; }
            }
        }
        assert(engine_unique_pattern(&pattern) == expected);
    }
    memset(mask, 0, sizeof(mask));
    {
        struct engine_symbol unconstrained = {0};
        unconstrained.bytes = bytes; unconstrained.mask = mask; unconstrained.length = sizeof(mask);
        assert(engine_unique_pattern(&unconstrained) == 0);
    }
    puts("PASS 10000 deterministic unique, absent, ambiguous and partially masked pattern searches");
    return 0;
}
