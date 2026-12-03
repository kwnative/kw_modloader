/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "patch_tools.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(KWF_PATCH_BYTES == KWF_MAX_PATCH_BYTES, "patch metadata geometry differs");
static int valid_span(uintptr_t address, uint32_t length)
{
    return address && length && address <= UINTPTR_MAX - length;
}
static int overlaps(uintptr_t a, uint32_t n, uintptr_t b, uint32_t m)
{
    return a < b + m && b < a + n;
}
uint32_t kwf_patch_read(const struct kwf_registry *registry, const struct kwf_patch_memory *memory, uintptr_t address, uint32_t length, uint32_t view,
                        void *bytes)
{
    if (!registry || !memory || !memory->read || !bytes || !valid_span(address, length) || view > KWF_PATCH_RECONSTRUCTED)
        return KWF_ERROR;
    if (view == KWF_PATCH_CURRENT)
        return memory->read(memory->context, address, bytes, length);
    unsigned char *copy = malloc(length);
    if (!copy)
        return KWF_ERROR;
    uint32_t result = memory->read(memory->context, address, copy, length);
    for (uint32_t i = 0; result == KWF_OK && i < registry->count; ++i) {
        const struct kwf_patch *patch = &registry->patches[i];
        if (!overlaps(address, length, patch->address, patch->length))
            continue;
        unsigned char current[KWF_PATCH_BYTES];
        result = memory->read(memory->context, patch->address, current, patch->length);
        if (result != KWF_OK)
            break;
        if (memcmp(current, patch->written ? patch->replacement : patch->original, patch->length)) {
            result = KWF_CONFLICT;
            break;
        }
        uintptr_t begin = address > patch->address ? address : patch->address;
        uintptr_t end = address + length < patch->address + patch->length ? address + length : patch->address + patch->length;
        memcpy(copy + (begin - address), patch->original + (begin - patch->address), end - begin);
    }
    if (result == KWF_OK)
        memcpy(bytes, copy, length);
    free(copy);
    return result;
}
uint32_t kwf_patch_inspect(const struct kwf_registry *registry, const struct kwf_patch_memory *memory, uintptr_t address, uint32_t length,
                           uint32_t index, struct kwf_patch_record *record, uint32_t *owner)
{
    if (!registry || !memory || !memory->read || !record || record->size < sizeof(*record) || !owner || !valid_span(address, length))
        return KWF_ERROR;
    for (uint32_t i = 0; i < registry->count; ++i) {
        const struct kwf_patch *patch = &registry->patches[i];
        if (!overlaps(address, length, patch->address, patch->length))
            continue;
        if (index) {
            --index;
            continue;
        }
        struct kwf_patch_record value = {0};
        value.size = sizeof(value);
        value.address = patch->address;
        value.length = patch->length;
        value.written = patch->written;
        uint32_t result = memory->read(memory->context, patch->address, value.current, patch->length);
        if (result != KWF_OK)
            return result;
        memcpy(value.original, patch->original, patch->length);
        memcpy(value.replacement, patch->replacement, patch->length);
        if (memcmp(value.current, patch->written ? patch->replacement : patch->original, patch->length))
            value.integrity = KWF_PATCH_FOREIGN_BYTES;
        else
            value.integrity = patch->written ? KWF_PATCH_MATCH_APPLIED : KWF_PATCH_MATCH_RESERVED;
        *record = value;
        *owner = patch->owner;
        return KWF_OK;
    }
    return KWF_UNSUPPORTED;
}
static uint16_t u16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}
static uint32_t u32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static int fits(uint32_t at, uint32_t length, uint32_t size)
{
    return at <= size && length <= size - at;
}
struct pe_view {
    unsigned char *bytes;
    uint32_t size, table, sections;
};
static void pe_close(struct pe_view *pe)
{
    free(pe->bytes);
    pe->bytes = NULL;
}
static uint32_t pe_open(const struct kwf_registry *registry, const struct kwf_patch_memory *memory, const struct kwf_patch_image *image,
                        struct pe_view *pe)
{
    memset(pe, 0, sizeof(*pe));
    if (!image || image->size < sizeof(*image) || !valid_span(image->base, image->image_size) || image->image_size < 64 ||
        image->view > KWF_PATCH_RECONSTRUCTED)
        return KWF_ERROR;
    unsigned char dos[64], header[24], optional_header[64];
    uint32_t result = kwf_patch_read(registry, memory, image->base, sizeof(dos), image->view, dos);
    if (result != KWF_OK)
        return result;
    uint32_t nt = u32(dos + 60);
    if (u16(dos) != 0x5a4d || nt < 64 || !fits(nt, 24, image->image_size))
        return KWF_ERROR;
    result = kwf_patch_read(registry, memory, image->base + nt, sizeof(header), image->view, header);
    if (result != KWF_OK)
        return result;
    uint32_t count = u16(header + 6), optional_size = u16(header + 20);
    if (u32(header) != 0x4550 || u16(header + 4) != 0x14c || !count || count > 96 || optional_size < 96 ||
        !fits(nt + 24, optional_size, image->image_size))
        return KWF_ERROR;
    result = kwf_patch_read(registry, memory, image->base + nt + 24, sizeof(optional_header), image->view, optional_header);
    if (result != KWF_OK)
        return result;
    uint32_t table = nt + 24 + optional_size, table_bytes = count * 40;
    uint32_t header_bytes = u32(optional_header + 60);
    if (u16(optional_header) != 0x10b || u32(optional_header + 56) != image->image_size || header_bytes > image->image_size ||
        !fits(table, table_bytes, header_bytes))
        return KWF_ERROR;
    uint32_t captured = table + table_bytes;
    pe->bytes = malloc(captured);
    if (!pe->bytes)
        return KWF_ERROR;
    result = kwf_patch_read(registry, memory, image->base, captured, image->view, pe->bytes);
    if (result != KWF_OK) {
        pe_close(pe);
        return result;
    }
    pe->size = image->image_size;
    const unsigned char *b = pe->bytes;
    uint32_t optional, headers;
    if (u16(b) != 0x5a4d || u32(b + 60) != nt || u32(b + nt) != 0x4550 || u16(b + nt + 4) != 0x14c)
        goto invalid;
    pe->sections = u16(b + nt + 6);
    optional = u16(b + nt + 20);
    if (pe->sections != count || optional != optional_size || !fits(nt + 24, optional, captured) || u16(b + nt + 24) != 0x10b ||
        u32(b + nt + 24 + 56) != pe->size)
        goto invalid;
    headers = u32(b + nt + 24 + 60);
    pe->table = nt + 24 + optional;
    if (headers != header_bytes || !fits(pe->table, pe->sections * 40, captured))
        goto invalid;
    for (uint32_t i = 0; i < pe->sections; ++i) {
        const unsigned char *s = b + pe->table + i * 40;
        uint32_t start = u32(s + 12), length = u32(s + 8);
        if (!length)
            length = u32(s + 16);
        if (!length || start < headers || !fits(start, length, pe->size))
            goto invalid;
        for (uint32_t j = 0; j < i; ++j) {
            const unsigned char *old = b + pe->table + j * 40;
            uint32_t old_length = u32(old + 8);
            if (!old_length)
                old_length = u32(old + 16);
            if (overlaps(start, length, u32(old + 12), old_length))
                goto invalid;
        }
    }
    return KWF_OK;
invalid:
    pe_close(pe);
    return KWF_ERROR;
}
static struct kwf_patch_section pe_section(const struct pe_view *pe, uint32_t index)
{
    const unsigned char *s = pe->bytes + pe->table + index * 40;
    struct kwf_patch_section result = {sizeof(result), index, u32(s + 12), u32(s + 8), u32(s + 36)};
    if (!result.length)
        result.length = u32(s + 16);
    return result;
}
uint32_t kwf_patch_section_find(const struct kwf_registry *registry, const struct kwf_patch_memory *memory, const struct kwf_patch_image *image,
                                uint32_t rva, uint32_t length, uint32_t required, uint32_t forbidden, struct kwf_patch_section *section)
{
    if (!section || section->size < sizeof(*section) || !length || (required & forbidden))
        return KWF_ERROR;
    struct pe_view pe;
    uint32_t result = pe_open(registry, memory, image, &pe);
    if (result != KWF_OK)
        return result;
    result = KWF_UNSUPPORTED;
    for (uint32_t i = 0; i < pe.sections; ++i) {
        struct kwf_patch_section found = pe_section(&pe, i);
        if ((found.characteristics & required) == required && !(found.characteristics & forbidden) && rva >= found.rva &&
            fits(rva - found.rva, length, found.length)) {
            *section = found;
            result = KWF_OK;
            break;
        }
    }
    pe_close(&pe);
    return result;
}
uint32_t kwf_patch_find_unique(const struct kwf_registry *registry, const struct kwf_patch_memory *memory, const struct kwf_patch_search *search,
                               struct kwf_patch_match *match)
{
    if (!search || search->size < sizeof(*search) || !match || match->size < sizeof(*match) || !search->length || !search->pattern ||
        search->length > search->image.image_size || (search->required_sections & search->forbidden_sections))
        return KWF_ERROR;
    int significant = !search->mask;
    for (uint32_t i = 0; search->mask && i < search->length; ++i)
        significant |= search->mask[i] != 0;
    if (!significant)
        return KWF_ERROR;
    uint32_t end = search->end_rva ? search->end_rva : search->image.image_size;
    if (search->begin_rva >= end || end > search->image.image_size)
        return KWF_ERROR;
    struct kwf_patch_match found = {sizeof(found), 0, 0, 0, 0};
    struct pe_view pe;
    uint32_t result = pe_open(registry, memory, &search->image, &pe);
    if (result != KWF_OK)
        return result;
    for (uint32_t section = 0; section < pe.sections && found.matches < 2; ++section) {
        struct kwf_patch_section s = pe_section(&pe, section);
        if ((s.characteristics & search->required_sections) != search->required_sections || (s.characteristics & search->forbidden_sections))
            continue;
        uint32_t begin = s.rva > search->begin_rva ? s.rva : search->begin_rva;
        uint32_t stop = s.rva + s.length < end ? s.rva + s.length : end;
        if (begin > stop || search->length > stop - begin)
            continue;
        unsigned char *body = malloc(stop - begin);
        if (!body) {
            pe_close(&pe);
            return KWF_ERROR;
        }
        result = kwf_patch_read(registry, memory, search->image.base + begin, stop - begin, search->image.view, body);
        if (result != KWF_OK) {
            free(body);
            pe_close(&pe);
            return result;
        }
        for (uint32_t at = begin; at <= stop - search->length; ++at) {
            uint32_t i = 0;
            for (; i < search->length; ++i)
                if ((body[at - begin + i] ^ search->pattern[i]) & (search->mask ? search->mask[i] : 255U))
                    break;
            if (i != search->length)
                continue;
            if (++found.matches == 1) {
                found.rva = at;
                found.section_index = section;
                found.address = search->image.base + at;
            } else {
                found.rva = 0;
                found.address = 0;
                break;
            }
        }
        free(body);
    }
    pe_close(&pe);
    *match = found;
    return found.matches == 1 ? KWF_OK : found.matches ? KWF_CONFLICT : KWF_UNSUPPORTED;
}

struct staged_edit {
    uintptr_t address;
    uint32_t length;
    unsigned char expected[KWF_PATCH_BYTES], replacement[KWF_PATCH_BYTES];
};
static struct staged_edit *stage(const struct kwf_patch_edit *edits, uint32_t count, struct kwf_patch_report *report)
{
    if (!report || report->size < sizeof(*report))
        return NULL;
    *report = (struct kwf_patch_report){sizeof(*report), UINT32_MAX, KWF_ERROR, 0, 0, 0};
    if (!edits || !count || (uint64_t)count * sizeof(struct staged_edit) > SIZE_MAX)
        return NULL;
    struct staged_edit *copy = malloc((size_t)count * sizeof(*copy));
    if (!copy)
        return NULL;
    for (uint32_t i = 0; i < count; ++i) {
        const struct kwf_patch_edit *e = &edits[i];
        if (e->size < sizeof(*e) || !valid_span(e->address, e->length) || e->length > KWF_PATCH_BYTES || !e->expected || !e->replacement) {
            report->failed_index = i;
            free(copy);
            return NULL;
        }
        copy[i].address = e->address;
        copy[i].length = e->length;
        memcpy(copy[i].expected, e->expected, e->length);
        memcpy(copy[i].replacement, e->replacement, e->length);
        for (uint32_t j = 0; j < i; ++j)
            if (overlaps(copy[j].address, copy[j].length, e->address, e->length)) {
                report->failed_index = i;
                report->failure_status = KWF_CONFLICT;
                free(copy);
                return NULL;
            }
    }
    return copy;
}
uint32_t kwf_patch_reserve_batch(struct kwf_registry *registry, const struct kwf_patch_memory *memory, uint32_t owner,
                                 const struct kwf_patch_edit *edits, uint32_t count, struct kwf_patch_report *report)
{
    struct staged_edit *copy = stage(edits, count, report);
    if (!copy)
        return report && report->size >= sizeof(*report) ? report->failure_status : KWF_ERROR;
    uint32_t result = KWF_ERROR;
    struct kwf_registry candidate = {0};
    if (!registry || !memory || !memory->read || !owner || count > UINT32_MAX - registry->count)
        goto finish;
    uint32_t capacity = registry->count + count;
    if ((uint64_t)capacity * sizeof(*candidate.patches) > SIZE_MAX)
        goto finish;
    candidate.patches = malloc((size_t)capacity * sizeof(*candidate.patches));
    if (!candidate.patches)
        goto finish;
    /* Room for every new entry keeps borrowed candidate pointers stable below. */
    candidate.capacity = capacity;
    candidate.count = registry->count;
    if (registry->count)
        memcpy(candidate.patches, registry->patches, registry->count * sizeof(*candidate.patches));
    for (uint32_t i = 0; i < count; ++i) {
        unsigned char current[KWF_PATCH_BYTES];
        struct staged_edit *e = &copy[i];
        report->failed_index = i;
        struct kwf_patch *existing = kwf_patch_find(&candidate, owner, e->address, e->length);
        result = kwf_reserve(&candidate, owner, e->address, e->length);
        if (result != KWF_OK)
            goto finish;
        result = memory->read(memory->context, e->address, current, e->length);
        if (result != KWF_OK)
            goto finish;
        if (memcmp(current, e->expected, e->length) || (existing && (existing->written || memcmp(existing->original, e->expected, e->length)))) {
            result = KWF_CONFLICT;
            goto finish;
        }
        if (!existing)
            memcpy(kwf_patch_find(&candidate, owner, e->address, e->length)->original, current, e->length);
    }
    kwf_registry_dispose(registry);
    *registry = candidate;
    memset(&candidate, 0, sizeof(candidate));
    report->completed = count;
    report->failed_index = UINT32_MAX;
    result = KWF_OK;
finish:
    report->failure_status = result;
    kwf_registry_dispose(&candidate);
    free(copy);
    return result;
}
uint32_t kwf_patch_transact(struct kwf_registry *registry, const struct kwf_patch_memory *memory, uint32_t owner, const struct kwf_patch_edit *edits,
                            uint32_t count, uint32_t operation, struct kwf_patch_report *report)
{
    struct staged_edit *copy = stage(edits, count, report);
    if (!copy)
        return report && report->size >= sizeof(*report) ? report->failure_status : KWF_ERROR;
    uint32_t result = KWF_ERROR;
    if (!registry || !memory || !memory->read || !memory->write || !owner || operation > KWF_PATCH_RESTORE)
        goto finish;
    for (uint32_t i = 0; i < count; ++i) {
        unsigned char current[KWF_PATCH_BYTES];
        struct staged_edit *e = &copy[i];
        struct kwf_patch *p = kwf_patch_find(registry, owner, e->address, e->length);
        report->failed_index = i;
        if (!p || p->written != operation || memcmp(p->original, e->expected, e->length) ||
            (operation && memcmp(p->replacement, e->replacement, e->length))) {
            result = KWF_CONFLICT;
            goto finish;
        }
        result = memory->read(memory->context, e->address, current, e->length);
        if (result != KWF_OK)
            goto finish;
        if (memcmp(current, operation ? e->replacement : e->expected, e->length)) {
            result = KWF_CONFLICT;
            goto finish;
        }
    }
    for (uint32_t done = 0; done < count; ++done) {
        uint32_t index = operation ? count - 1 - done : done;
        struct staged_edit *e = &copy[index];
        result =
            memory->write(memory->context, e->address, operation ? e->replacement : e->expected, operation ? e->expected : e->replacement, e->length);
        if (result != KWF_OK) {
            report->failed_index = index;
            report->failure_status = result;
            for (uint32_t undo = done; undo; --undo) {
                uint32_t at = operation ? count - undo : undo - 1;
                struct staged_edit *old = &copy[at];
                uint32_t restored = memory->write(memory->context, old->address, operation ? old->expected : old->replacement,
                                                  operation ? old->replacement : old->expected, old->length);
                if (restored == KWF_OK) {
                    kwf_patch_find(registry, owner, old->address, old->length)->written = operation;
                    ++report->rolled_back;
                } else
                    ++report->rollback_failed;
            }
            if (report->rollback_failed)
                result = KWF_PATCH_ROLLBACK_INCOMPLETE;
            free(copy);
            return result;
        }
        struct kwf_patch *p = kwf_patch_find(registry, owner, e->address, e->length);
        if (!operation)
            memcpy(p->replacement, e->replacement, e->length);
        p->written = !operation;
        ++report->completed;
    }
    report->failed_index = UINT32_MAX;
    result = KWF_OK;
finish:
    report->failure_status = result;
    free(copy);
    return result;
}
