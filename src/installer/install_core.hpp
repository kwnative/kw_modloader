/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#pragma once
#include "../../tools/bundle_inventory.hpp"
#include <map>
#include <set>
namespace kwmod_install
{
namespace fs = std::filesystem;
struct Entry {
    kwmod_bundle::Record file;
    std::set<std::string> owners;
};
struct Receipt {
    uint64_t generation = 0;
    std::map<std::string, std::string> products;
    std::map<std::string, Entry> files;
};
struct Change {
    std::string path, before, after;
    fs::path source;
};
struct Plan {
    fs::path engine;
    Receipt receipt;
    std::vector<Change> changes;
    std::vector<std::string> retained;
};
fs::path engine_directory(const fs::path &selected);
std::string installation_id(const fs::path &engine);
kwmod_bundle::Inventory verify_payload(const fs::path &payload);
Receipt read_receipt(const fs::path &engine);
Plan plan_install(const fs::path &payload, const fs::path &selected, const std::string &product, const std::string &version);
Plan plan_uninstall(const fs::path &selected, const std::string &product);
void apply(const Plan &plan);
void install(const fs::path &payload, const fs::path &selected, const std::string &product, const std::string &version);
void uninstall(const fs::path &selected, const std::string &product);
void recover(const fs::path &selected);
#ifdef KWMOD_INSTALL_TESTING
extern int test_interrupt_after;
#endif
} // namespace kwmod_install
