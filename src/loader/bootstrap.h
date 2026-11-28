/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#ifndef KWMOD_BOOTSTRAP_H
#define KWMOD_BOOTSTRAP_H
#include <windows.h>
void kw_loader_attach(HMODULE module);
void kw_loader_early(void);
void kw_loader_normal(void);
void kw_startup_arm(void);
#endif
