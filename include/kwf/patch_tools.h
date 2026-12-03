/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: MIT
 */
#ifndef KWF_PATCH_TOOLS_H
#define KWF_PATCH_TOOLS_H
#include <kwf/plugin.h>
#ifdef __cplusplus
extern "C" {
#endif
#define KWF_PATCH_TOOLS_SERVICE "kwf.patch-tools"
#define KWF_PATCH_TOOLS_VERSION 1U
#define KWF_PATCH_BYTES 64U
#define KWF_PATCH_CURRENT 0U
#define KWF_PATCH_RECONSTRUCTED 1U
#define KWF_PATCH_APPLY 0U
#define KWF_PATCH_RESTORE 1U
#define KWF_PATCH_ROLLBACK_INCOMPLETE 0x100U
#define KWF_PATCH_MATCH_RESERVED 0U
#define KWF_PATCH_MATCH_APPLIED 1U
#define KWF_PATCH_FOREIGN_BYTES 2U
#define KWF_SECTION_EXECUTE 0x20000000U
#define KWF_SECTION_READ 0x40000000U
#define KWF_SECTION_WRITE 0x80000000U
struct kwf_patch_image {
    uint32_t size, image_size, view;
    uintptr_t base;
};
struct kwf_patch_section {
    uint32_t size, index, rva, length, characteristics;
};
struct kwf_patch_search {
    uint32_t size;
    struct kwf_patch_image image;
    uint32_t required_sections, forbidden_sections, begin_rva, end_rva, length;
    const unsigned char *pattern, *mask; /* NULL mask means exact bytes; otherwise bit masks. */
};
struct kwf_patch_match {
    uint32_t size, matches, rva, section_index; /* matches=2 means at least two. */
    uintptr_t address;
};
struct kwf_patch_record {
    uint32_t size, length, written, integrity, provider_state;
    uintptr_t address;
    const char *provider_id; /* Borrowed process-lifetime string, never registry storage. */
    unsigned char original[KWF_PATCH_BYTES], current[KWF_PATCH_BYTES], replacement[KWF_PATCH_BYTES];
};
struct kwf_patch_edit {
    uint32_t size, length;
    uintptr_t address;
    const void *expected, *replacement;
};
struct kwf_patch_report {
    uint32_t size, failed_index, failure_status, completed, rolled_back, rollback_failed;
};
struct kwf_patch_tools {
    uint32_t size, version;
    /* All calls: registered plugin, startup/engine owner thread, never early probe.
     * RECONSTRUCTED replaces verified broker-owned spans with their saved bytes.
     * Unreserved memory is current memory, not a certified clean executable.
     * A foreign change to a covered reservation causes CONFLICT. */
    uint32_t(KWF_CALL *read)(void *owner, uintptr_t address, uint32_t length, uint32_t view, void *bytes);
    /* Enumerate overlaps with index 0..N-1. UNSUPPORTED ends enumeration.
     * Inspect exposes historical/current bytes even when integrity is FOREIGN. */
    uint32_t(KWF_CALL *inspect)(void *owner, uintptr_t address, uint32_t length, uint32_t index, struct kwf_patch_record *record);
    uint32_t(KWF_CALL *find_unique)(void *owner, const struct kwf_patch_search *search, struct kwf_patch_match *match);
    uint32_t(KWF_CALL *section)(void *owner, const struct kwf_patch_image *image, uint32_t rva, uint32_t length, uint32_t required,
                                uint32_t forbidden, struct kwf_patch_section *section);
    /* Prepare only: all-or-none reservations, including exact expected-byte checks. */
    uint32_t(KWF_CALL *reserve_batch)(void *owner, const struct kwf_patch_edit *edits, uint32_t count, struct kwf_patch_report *report);
    /* Activation or later: preflight the entire batch before writing. RESTORE
     * walks reverse order. Failure undoes completed changes only while their
     * bytes still match our write; it never overwrites a foreign change.
     * Rollback failure is explicit and ownership records are retained.
     * This is not cross-thread atomicity: callers must quiesce executing code. */
    uint32_t(KWF_CALL *transact)(void *owner, const struct kwf_patch_edit *edits, uint32_t count, uint32_t operation,
                                 struct kwf_patch_report *report);
};
#ifdef __cplusplus
}
#endif
#endif
