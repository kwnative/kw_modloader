/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace kwmod_bundle
{
struct Record {
    std::string name, hash;
    uint64_t size = 0;
};
struct Inventory {
    std::string component;
    std::vector<Record> records;
};
std::string path_key(const std::string &name);
std::string relative_name(const std::string &name);
Inventory inventory(const std::filesystem::path &root);
std::string manifest(const Inventory &info);
} // namespace kwmod_bundle
