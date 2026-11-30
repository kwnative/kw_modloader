/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <kwf/plugin.h>
#ifndef KWF_FIXTURE_EARLY
#define KWF_FIXTURE_EARLY 0
#endif
static uint32_t prepared, activated, role, probed;
KWF_EXPORT uint32_t KWF_CALL KwPluginEarlyProbe(const struct kwf_context *context)
{
    typedef int(__cdecl * Ready)(void);
    Ready ready = (Ready)(uintptr_t)GetProcAddress((HMODULE)context->game_image, "KwFixtureGlobalsReady");
    const unsigned char before = 0, after = 1;
    if (KWF_FIXTURE_EARLY || !ready || ready() ||
        context->host->reserve(context->owner, context->game_image, 1) != KWF_BAD_PHASE ||
        context->host->write(context->owner, context->game_image, &before, &after, 1) != KWF_BAD_PHASE ||
        context->host->restore(context->owner, context->game_image, 1) != KWF_BAD_PHASE ||
        context->host->publish(context->owner, "fixture.probe", 1, context) != KWF_BAD_PHASE)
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
    role = context->role;
    ++prepared;
    return KWF_OK;
}
static uint32_t KWF_CALL activate(void)
{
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
