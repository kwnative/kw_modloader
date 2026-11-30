/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "../src/core/core.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static struct kwf_manifest parse(const char *text)
{
    struct kwf_manifest result;
    assert(kwf_manifest_parse(text, strlen(text), &result));
    return result;
}
int main(void)
{
    struct kwf_manifest items[3];
    uint32_t order[3];
    items[0] = parse("id=normal\nlibrary=normal.dll\nenabled=1\nroles=any\nabi=1\nrequires=early\n");
    items[1] = parse("id=early\nlibrary=early.dll\nenabled=1\nroles=any\nabi=1\nstartup=early\n");
    items[2] = parse("id=independent\nlibrary=independent.dll\nenabled=1\nroles=any\nabi=1\n");
    assert(items[0].startup == KWF_STARTUP_NORMAL);
    items[0] = parse("id=normal\nlibrary=normal.dll\nenabled=1\nroles=any\nabi=1\nrequires=early\nearly_probe=1\n");
    assert(items[0].early_probe == 1 && items[0].startup == KWF_STARTUP_NORMAL);
    assert(kwf_plan_available(items, 3, order) == 3 && order[0] == 1);
    items[1] = parse("id=early\nlibrary=early.dll\nenabled=1\nroles=any\nabi=1\nstartup=early\nrequires=normal\n");
    assert(kwf_plan_available(items, 3, order) == 1 && order[0] == 2);
    items[1] = parse("id=early\nlibrary=early.dll\nenabled=1\nroles=any\nabi=1\nstartup=early\nafter=normal\n");
    assert(kwf_plan_available(items, 3, order) == 1 && order[0] == 2);
    struct kwf_manifest ignored;
    const char *invalid = "id=bad\nlibrary=bad.dll\nenabled=1\nroles=any\nabi=1\nstartup=unknown\n";
    assert(!kwf_manifest_parse(invalid, strlen(invalid), &ignored));
    invalid = "id=bad\nlibrary=bad.dll\nenabled=1\nroles=any\nabi=1\nstartup=early\nearly_probe=1\n";
    assert(!kwf_manifest_parse(invalid, strlen(invalid), &ignored));
    invalid = "id=bad\nlibrary=bad.dll\nenabled=1\nroles=any\nabi=1\nearly_probe=2\n";
    assert(!kwf_manifest_parse(invalid, strlen(invalid), &ignored));
    puts("PASS default/optional startup phases and impossible dependency ordering");
    return 0;
}
