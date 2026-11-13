/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#pragma once
#include "install_core.hpp"
namespace kwmod_install
{
bool under_wine();
std::vector<fs::path> discover();
void wine_activation(const fs::path &engine, bool installing);
void result_file(const fs::path &file, const std::map<std::string, std::string> &values);
} // namespace kwmod_install
