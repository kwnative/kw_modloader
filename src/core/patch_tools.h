/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#ifndef KWF_PATCH_TOOLS_CORE_H
#define KWF_PATCH_TOOLS_CORE_H
#include "core.h"
#include <kwf/patch_tools.h>
struct kwf_patch_memory {
    void *context;
    uint32_t (*read)(void *context, uintptr_t address, void *bytes, uint32_t length);
    uint32_t (*write)(void *context, uintptr_t address, const void *expected, const void *replacement, uint32_t length);
};
uint32_t kwf_patch_read(const struct kwf_registry *, const struct kwf_patch_memory *, uintptr_t, uint32_t, uint32_t, void *);
uint32_t kwf_patch_inspect(const struct kwf_registry *, const struct kwf_patch_memory *, uintptr_t, uint32_t, uint32_t, struct kwf_patch_record *,
                           uint32_t *);
uint32_t kwf_patch_find_unique(const struct kwf_registry *, const struct kwf_patch_memory *, const struct kwf_patch_search *,
                               struct kwf_patch_match *);
uint32_t kwf_patch_section_find(const struct kwf_registry *, const struct kwf_patch_memory *, const struct kwf_patch_image *, uint32_t, uint32_t,
                                uint32_t, uint32_t, struct kwf_patch_section *);
uint32_t kwf_patch_reserve_batch(struct kwf_registry *, const struct kwf_patch_memory *, uint32_t, const struct kwf_patch_edit *, uint32_t,
                                 struct kwf_patch_report *);
uint32_t kwf_patch_transact(struct kwf_registry *, const struct kwf_patch_memory *, uint32_t, const struct kwf_patch_edit *, uint32_t, uint32_t,
                            struct kwf_patch_report *);
#endif
