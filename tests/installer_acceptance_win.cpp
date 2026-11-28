/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "../src/installer/install_core.hpp"
#include "../tools/bundle_format.hpp"
#include "../tools/bundle_stage.hpp"
#include <chrono>
#include <iostream>
#include <thread>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace fs = std::filesystem;
using kwmod_bundle::require;
static unsigned run(const fs::path &exe, const std::wstring &arguments)
{
    std::wstring line = L"\"" + exe.wstring() + L"\" " + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    require(CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child) != FALSE,
            "cannot start acceptance executable");
    const auto waited = WaitForSingleObject(child.hProcess, 180000);
    DWORD code = 1;
    if (waited == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    require(waited == WAIT_OBJECT_0, "acceptance executable did not finish in three minutes; fixture was not killed");
    return code;
}
static std::string get(const fs::path &path)
{
    std::ifstream input(path, std::ios::binary);
    require(bool(input), "missing acceptance file");
    return {std::istreambuf_iterator<char>(input), {}};
}
static void put(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
    require(bool(out), "cannot write acceptance file");
}
static bool registered(const fs::path &engine, const std::string &product)
{
    const auto name =
        fs::u8path("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\KWNative-" + product + "-" + kwmod_install::installation_id(engine))
            .wstring();
    HKEY key = nullptr;
    const bool found = RegOpenKeyExW(HKEY_CURRENT_USER, name.c_str(), 0, KEY_READ, &key) == ERROR_SUCCESS;
    if (key)
        RegCloseKey(key);
    return found;
}
static void uninstall(const fs::path &engine, const std::string &product)
{
    const auto exe = engine / ".kw-install" / fs::u8path("uninstall-" + product + ".exe");
    require(run(exe, L"/S") == 0, "uninstaller launcher failed");
    // NSIS can return from its relocation launcher before the temporary
    // uninstaller finishes. Wait for both the receipt and registration cleanup.
    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        if (!kwmod_install::read_receipt(engine).products.count(product) && !fs::exists(exe) && !registered(engine, product))
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    throw std::runtime_error("uninstaller did not finish; fixture retained");
}
int wmain(int argc, wchar_t **argv)
{
    try {
        require(argc == 2, "Usage: installer_acceptance.exe NEW_RESULTS_DIRECTORY");
        const auto bin = fs::canonical(fs::path(argv[0])).parent_path();
        const auto output = fs::absolute(fs::path(argv[1]));
        require(!fs::exists(output / L"Game space-Игра"), "acceptance game directory must be new");
        fs::create_directories(output);
        const auto game = output / L"Game space-Игра", engine = game / L"RetailExe/1.2";
        fs::create_directories(engine);
        fs::copy_file(fs::canonical(fs::path(argv[0])), engine / "cnc3ep1.dat");
        const auto image = kwmod_bundle::sha256(engine / "cnc3ep1.dat");
        const auto args = L"/S /D=" + game.wstring();
        std::cout << "PHASE fresh Suite install\n" << std::flush;
        require(run(bin / "kw-suite-setup.exe", args) == 0, "Suite setup failed");
        require(registered(engine, "kw-suite") && fs::exists(engine / "plugins/kw_ui.dll"), "Suite registration/payload missing");
        const auto config = engine / "plugins/kw_ui.ini";
        const auto edited = get(config) + "\n; installer acceptance: preserve this setting\n";
        const auto plugin_hash = kwmod_bundle::sha256(engine / "plugins/kw_ui.dll");
        const auto manifest = engine / "plugins/kw_ui.kwplugin";
        const auto edited_manifest = get(manifest) + "\n; installer acceptance: preserve manifest edits\n";
        put(config, edited);
        put(manifest, edited_manifest);
        put(engine / "plugins/kw_ui.dll", "edited managed plugin, never loaded");
        put(engine / "plugins/unowned.dll", "acceptance marker, never loaded");
        std::cout << "PHASE repeat Suite install with custom configuration\n" << std::flush;
        require(run(bin / "kw-suite-setup.exe", args) == 0, "Suite repeat install failed");
        require(get(config) == edited && get(manifest) == edited_manifest && fs::exists(engine / "plugins/kw_ui.ini.defaults") &&
                    kwmod_bundle::sha256(engine / "plugins/kw_ui.dll") == plugin_hash &&
                    get(engine / ".kw-install/preserved/2/plugins/kw_ui.dll") == "edited managed plugin, never loaded",
                "repeat setup lost edits or failed to replace/archive the managed plugin");
        std::cout << "PHASE standalone loader overlay\n" << std::flush;
        require(run(bin / "kw-modloader-setup.exe", args) == 0 && registered(engine, "kw-modloader"), "loader setup failed");
        uninstall(engine, "kw-suite");
        require(fs::exists(engine / "winmm.dll") && !fs::exists(engine / "plugins/kw_ui.dll") && get(config) == edited &&
                    fs::exists(engine / "plugins/unowned.dll") && !fs::exists(manifest) &&
                    get(engine / ".kw-install/preserved/4/plugins/kw_ui.kwplugin") == edited_manifest,
                "Suite uninstall ownership failed");
        put(engine / "winmm.dll", "edited managed loader, never loaded");
        uninstall(engine, "kw-modloader");
        require(!fs::exists(engine / "winmm.dll") && image == kwmod_bundle::sha256(engine / "cnc3ep1.dat") &&
                    get(engine / ".kw-install/preserved/5/winmm.dll") == "edited managed loader, never loaded",
                "loader uninstall changed engine or failed to archive edits");
        put(engine / "winmm.dll", "foreign entry point");
        require(run(bin / "kw-modloader-setup.exe", args) != 0 && get(engine / "winmm.dll") == "foreign entry point",
                "foreign entry point was overwritten");
        fs::copy_file(engine / ".kw-install/receipt.json", output / "final-receipt.json");
        fs::remove_all(game); // Only the generated fake game; never a detected installation.
        std::cout
            << "PASS native installer lifecycle: Unicode, Suite install/repeat, config preservation, shared loader, both uninstallers, registry, foreign DLL\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
