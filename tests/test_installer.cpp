/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "../src/installer/install_core.hpp"
#include "../tools/bundle_format.hpp"
#include "../tools/bundle_stage.hpp"
#include <chrono>
#include <iostream>
namespace fs = std::filesystem;
using kwmod_bundle::require;
static void put(const fs::path &path, const std::string &value)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << value;
    require(bool(out), "fixture write failed");
}
static std::string get(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
template <class Function> static void rejects(Function function)
{
    bool rejected = false;
    try {
        function();
    } catch (const std::exception &) {
        rejected = true;
    }
    require(rejected, "expected installer refusal");
}
int main()
{
    const auto root =
        fs::temp_directory_path() / ("kw-install-test-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    try {
        const auto game = root / fs::u8path("Game space-Игpa"), engine = game / "RetailExe/1.2", source = root / "source", payload = root / "payload";
        std::string image(70, '\0');
        image[0] = 'M';
        image[1] = 'Z';
        image[60] = 64;
        image[64] = 'P';
        image[65] = 'E';
        image[68] = 0x4c;
        image[69] = 1;
        put(engine / "cnc3ep1.dat", image);
#ifdef _WIN32
        fs::rename(engine / "cnc3ep1.dat", engine / "image.tmp");
        fs::rename(engine / "image.tmp", engine / "CNC3EP1.DAT");
        require(kwmod_install::engine_directory(game) == fs::canonical(engine), "Windows engine filename case alias failed");
        fs::rename(engine / "CNC3EP1.DAT", engine / "image.tmp");
        fs::rename(engine / "image.tmp", engine / "cnc3ep1.dat");
#endif
        put(source / "loader", "loader-v1");
        put(source / "config", "setting=1\n");
        put(source / "plugin", "plugin-v1");
        const auto stage = [&](bool plugin) {
            std::vector<std::string> arguments{"--output", payload.u8string(), "--component",
                                               "fixture",  "--file",           (source / "loader").u8string() + "=winmm.dll"};
            arguments.insert(arguments.end(), {"--file", (source / "loader").u8string() + "=kw_runtime.dll", "--file",
                                               (source / "loader").u8string() + "=kw_engine.dll"});
            if (plugin) {
                arguments.insert(arguments.end(), {"--file", (source / "config").u8string() + "=plugins/test.ini", "--file",
                                                   (source / "plugin").u8string() + "=plugins/test.dll"});
            }
            kwmod_bundle::stage(arguments);
        };
        stage(true);
        require(kwmod_install::engine_directory(game) == fs::canonical(engine), "game root resolution failed");
        kwmod_install::install(payload, game, "kw-suite", "v1");
        require(get(engine / "winmm.dll") == "loader-v1", "fresh install failed");
        // A prior installer owned this same loader under the old filename.
        // Upgrade retires that exact owned file; foreign proxies remain free.
        fs::rename(engine / "winmm.dll", engine / "dinput8.dll");
        auto legacy_receipt = get(engine / ".kw-install/receipt.json");
        const auto legacy_name = legacy_receipt.find("winmm.dll");
        require(legacy_name != std::string::npos, "legacy migration fixture missing entry");
        legacy_receipt.replace(legacy_name, std::string("winmm.dll").size(), "dinput8.dll");
        put(engine / ".kw-install/receipt.json", legacy_receipt);
        kwmod_install::install(payload, game, "kw-suite", "v1-winmm");
        require(!fs::exists(engine / "dinput8.dll") && get(engine / "winmm.dll") == "loader-v1", "owned legacy proxy not migrated");
        put(engine / "dinput8.dll", "another-project");
        put(engine / "dsound.dll", "Tacitus-marker");
        put(engine / "d3d9.dll", "DXVK-marker");
        kwmod_install::install(payload, game, "kw-suite", "v1-winmm");
        require(get(engine / "dinput8.dll") == "another-project" && get(engine / "dsound.dll") == "Tacitus-marker" &&
                    get(engine / "d3d9.dll") == "DXVK-marker", "unrelated proxies changed during migration");
        const auto original = get(engine / ".kw-install/receipt.json");
        kwmod_install::install(payload, game, "kw-suite", "v1");
        require(get(engine / ".kw-install/receipt.json") != original, "receipt generation must distinguish a repeat transaction");
        const auto before_repair = get(engine / ".kw-install/receipt.json");
        fs::remove(engine / "winmm.dll");
        kwmod_install::test_interrupt_after = 0;
        try {
            kwmod_install::install(payload, game, "kw-suite", "v1");
        } catch (int) {
        }
        kwmod_install::test_interrupt_after = -1;
        kwmod_install::recover(game);
        require(!fs::exists(engine / "winmm.dll") && get(engine / ".kw-install/receipt.json") == before_repair,
                "same-payload repair was incorrectly treated as committed");
        kwmod_install::install(payload, game, "kw-suite", "v1");
        put(engine / "plugins/test.ini", "setting=custom\n");
        put(source / "config", "setting=2\n");
        put(source / "loader", "loader-v2");
        stage(true);
        kwmod_install::install(payload, game, "kw-suite", "v2");
        require(get(engine / "plugins/test.ini") == "setting=custom\n" && get(engine / "plugins/test.ini.defaults") == "setting=2\n",
                "config preservation failed");
        const auto before = get(engine / ".kw-install/receipt.json");
        put(source / "loader", "loader-v3");
        stage(true);
        kwmod_install::test_interrupt_after = 0;
        try {
            kwmod_install::install(payload, game, "kw-suite", "v3");
        } catch (int) {
        }
        kwmod_install::test_interrupt_after = -1;
        require(fs::exists(engine / ".kw-install/transaction/journal.json"), "interruption fixture did not leave a journal");
        kwmod_install::recover(game);
        require(get(engine / "winmm.dll") == "loader-v2" && get(engine / ".kw-install/receipt.json") == before, "rollback failed");
        // Process death after receipt publication is a committed operation.
        const auto action_count = kwmod_install::plan_install(payload, game, "kw-suite", "v3").changes.size();
        kwmod_install::test_interrupt_after = int(action_count);
        try {
            kwmod_install::install(payload, game, "kw-suite", "v3");
        } catch (int) {
        }
        kwmod_install::test_interrupt_after = -1;
        kwmod_install::recover(game);
        require(get(engine / "winmm.dll") == "loader-v3", "committed recovery incorrectly rolled back");
        stage(false);
        kwmod_install::install(payload, game, "kw-modloader", "v3");
        kwmod_install::uninstall(game, "kw-suite");
        require(fs::exists(engine / "winmm.dll") && !fs::exists(engine / "plugins/test.dll") && fs::exists(engine / "plugins/test.ini"),
                "shared loader ownership failed");
        kwmod_install::uninstall(game, "kw-modloader");
        require(!fs::exists(engine / "winmm.dll") && get(engine / "cnc3ep1.dat") == image, "uninstall changed game data");
        put(engine / "winmm.dll", "foreign-loader");
        rejects([&] { kwmod_install::install(payload, game, "kw-modloader", "v3"); });
        require(get(engine / "winmm.dll") == "foreign-loader", "foreign DLL overwritten");
        fs::remove(engine / "winmm.dll");
        // A manual identical install remains unowned even after setup succeeds.
        put(engine / "winmm.dll", "loader-v3");
        kwmod_install::install(payload, game, "kw-modloader", "v3");
        kwmod_install::uninstall(game, "kw-modloader");
        require(fs::exists(engine / "winmm.dll"), "manual identical installation was removed");
        rejects([&] { kwmod_install::engine_directory(source); });
        rejects([&] { kwmod_install::plan_install(payload, game, "unrecognized", "v1"); });
        fs::remove(engine / "winmm.dll");
        put(payload / "winmm.dll", "tampered");
        rejects([&] { kwmod_install::plan_install(payload, game, "kw-suite", "v1"); });
        put(payload / "winmm.dll", "loader-v3");
#ifndef _WIN32
        stage(true);
        fs::rename(engine / "plugins", root / "saved-plugins");
        fs::create_directory_symlink(root / "saved-plugins", engine / "plugins");
        rejects([&] { kwmod_install::plan_install(payload, game, "kw-suite", "v4"); });
        fs::remove(engine / "plugins");
        fs::rename(root / "saved-plugins", engine / "plugins");
#endif
        fs::remove_all(root);
        std::cout
            << "PASS installer: Unicode paths, fresh/repeat/upgrade, configs, crash rollback/commit, shared ownership, uninstall, foreign/tampered input\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nFixture retained: " << root.u8string() << '\n';
        return 1;
    }
}
