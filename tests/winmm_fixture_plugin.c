/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <kwf/plugin.h>
#include <kwf/patch_tools.h>
#include <kwf/patch_query.h>
#include <string.h>
#ifndef KWF_FIXTURE_EARLY
#define KWF_FIXTURE_EARLY 0
#endif
static const struct kwf_context *patch_context;
static const struct kwf_patch_tools *patch_api;
static unsigned char patch_bytes[2] = {17, 34};
static const unsigned char patch_expected[2] = {17, 34}, patch_replacements[2] = {51, 68};
static struct kwf_patch_edit patch_edits[2];
static DWORD WINAPI wrong_thread(void *unused)
{
    (void)unused;
    unsigned char bytes;
    return patch_api->read(patch_context->owner, (uintptr_t)patch_bytes, 1, KWF_PATCH_CURRENT, &bytes) == KWF_BAD_PHASE ? 0 : 1;
}
static uint32_t prepare_patch_tools(const struct kwf_context *context)
{
    patch_context = context;
    patch_api = context->host->service(context->owner, KWF_PATCH_TOOLS_SERVICE, KWF_PATCH_TOOLS_VERSION);
    if (!patch_api || patch_api->size < sizeof(*patch_api) || patch_api->version != KWF_PATCH_TOOLS_VERSION ||
        context->host->service(context->owner, KWF_PATCH_TOOLS_SERVICE, 2))
        return KWF_ERROR;
    struct kwf_patch_report report = {0};
    report.size = sizeof(report);
    for (uint32_t i = 0; i < 2; ++i)
        patch_edits[i] = (struct kwf_patch_edit){sizeof(patch_edits[i]), 1, (uintptr_t)&patch_bytes[i], &patch_expected[i], &patch_replacements[i]};
    if (patch_api->transact(context->owner, patch_edits, 2, KWF_PATCH_APPLY, &report) != KWF_BAD_PHASE ||
        patch_api->reserve_batch(context->owner, patch_edits, 2, &report) != KWF_OK)
        return KWF_ERROR;
    return KWF_OK;
}
static uint32_t activate_patch_tools(void)
{
    struct kwf_patch_report report = {0};
    report.size = sizeof(report);
    void *owner = patch_context->owner;
    if (patch_api->reserve_batch(owner, patch_edits, 2, &report) != KWF_BAD_PHASE ||
        patch_api->transact(owner, patch_edits, 2, KWF_PATCH_APPLY, &report) != KWF_OK || memcmp(patch_bytes, patch_replacements, 2))
        return KWF_ERROR;
    unsigned char original[2];
    struct kwf_patch_record record = {0};
    record.size = sizeof(record);
    if (patch_api->read(NULL, (uintptr_t)patch_bytes, 2, KWF_PATCH_CURRENT, original) != KWF_ERROR ||
        patch_api->read(owner, (uintptr_t)patch_bytes, 2, KWF_PATCH_RECONSTRUCTED, original) != KWF_OK || memcmp(original, patch_expected, 2) ||
        patch_api->inspect(owner, (uintptr_t)patch_bytes, 2, 1, &record) != KWF_OK || !record.provider_id ||
        strcmp(record.provider_id, KWF_FIXTURE_EARLY ? "fixture-early" : "fixture-normal") || record.integrity != KWF_PATCH_MATCH_APPLIED)
        return KWF_ERROR;
    const struct kwf_patch_query *legacy = patch_context->host->service(owner, KWF_PATCH_QUERY_SERVICE, 1);
    struct kwf_patch_info info = {0};
    info.size = sizeof(info);
    if (!legacy || legacy->find(owner, (uintptr_t)patch_bytes, 1, &info) != KWF_OK || !info.written ||
        legacy->original(owner, (uintptr_t)patch_bytes, 1, original) != KWF_OK || original[0] != patch_expected[0])
        return KWF_ERROR;
    HANDLE thread = CreateThread(NULL, 0, wrong_thread, NULL, 0, NULL);
    DWORD code = 1;
    if (!thread)
        return KWF_ERROR;
    DWORD wait = WaitForSingleObject(thread, 5000);
    if (wait == WAIT_OBJECT_0)
        GetExitCodeThread(thread, &code);
    CloseHandle(thread);
    if (wait != WAIT_OBJECT_0 || code || patch_api->transact(owner, patch_edits, 2, KWF_PATCH_RESTORE, &report) != KWF_OK ||
        memcmp(patch_bytes, patch_expected, 2))
        return KWF_ERROR;
    return KWF_OK;
}
static uint32_t prepared, activated, role, probed;
KWF_EXPORT uint32_t KWF_CALL KwPluginEarlyProbe(const struct kwf_context *context)
{
    typedef int(__cdecl * Ready)(void);
    Ready ready = (Ready)(uintptr_t)GetProcAddress((HMODULE)context->game_image, "KwFixtureGlobalsReady");
    const unsigned char before = 0, after = 1;
    if (KWF_FIXTURE_EARLY || !ready || ready() || context->host->reserve(context->owner, context->game_image, 1) != KWF_BAD_PHASE ||
        context->host->write(context->owner, context->game_image, &before, &after, 1) != KWF_BAD_PHASE ||
        context->host->restore(context->owner, context->game_image, 1) != KWF_BAD_PHASE ||
        context->host->publish(context->owner, "fixture.probe", 1, context) != KWF_BAD_PHASE)
        return KWF_ERROR;
    const struct kwf_patch_tools *tools = context->host->service(context->owner, KWF_PATCH_TOOLS_SERVICE, KWF_PATCH_TOOLS_VERSION);
    unsigned char byte;
    if (!tools || tools->read(context->owner, context->game_image, 1, KWF_PATCH_CURRENT, &byte) != KWF_BAD_PHASE)
        return KWF_ERROR;
    ++probed;
    return KWF_OK;
}
static uint32_t KWF_CALL prepare(const struct kwf_context *context)
{
    typedef int(__cdecl * Ready)(void);
    typedef DWORD(__cdecl * Thread)(void);
    HMODULE game = (HMODULE)context->game_image;
    Ready ready = (Ready)(uintptr_t)GetProcAddress(game, "KwFixtureGlobalsReady");
    Thread thread = (Thread)(uintptr_t)GetProcAddress(game, "KwFixtureThread");
    if (!ready || !thread || thread() != GetCurrentThreadId() || context->abi_major != 1 || context->abi_minor != 0 ||
        context->size != sizeof(*context))
        return KWF_ERROR;
    /* Explicit managed startup runs all phases after our fixture globals,
     * matching the pre-existing injector API. Automatic early is before globals. */
    if (!KWF_FIXTURE_EARLY && (probed != 1 || (context->role != KWF_ROLE_HEADLESS && !ready())))
        return KWF_ERROR;
    if (KWF_FIXTURE_EARLY && ready())
        return KWF_ERROR;
    if (prepare_patch_tools(context) != KWF_OK)
        return KWF_ERROR;
    role = context->role;
    ++prepared;
    return KWF_OK;
}
static uint32_t KWF_CALL activate(void)
{
    if (activate_patch_tools() != KWF_OK)
        return KWF_ERROR;
    ++activated;
    return KWF_OK;
}
KWF_EXPORT const struct kwf_plugin *KWF_CALL KwPluginQuery(void)
{
    static const struct kwf_plugin plugin = {sizeof(plugin), 1, 0, 3, 0, KWF_FIXTURE_EARLY ? "fixture-early" : "fixture-normal", prepare, activate};
    return &plugin;
}
KWF_EXPORT uint32_t KWF_CALL KwFixtureStatus(void)
{
    return (prepared << 12) | (activated << 8) | role;
}
