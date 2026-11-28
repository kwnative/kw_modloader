/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "install_platform.hpp"
#include "../../tools/bundle_format.hpp"
#include <fstream>
#include <regex>
#include <sstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace kwmod_install
{
using kwmod_bundle::require;
bool under_wine()
{
#ifdef _WIN32
    return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
#else
    return false;
#endif
}
#ifdef _WIN32
class Key
{
  public:
    HKEY value = nullptr;
    ~Key()
    {
        if (value)
            RegCloseKey(value);
    }
};
static std::wstring registry_string(HKEY root, const wchar_t *name, bool *present = nullptr)
{
    DWORD type = 0, bytes = 0;
    bool ok = RegQueryValueExW(root, name, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS && type == REG_SZ && bytes >= 2 && bytes <= 65536;
    std::wstring result(ok ? bytes / 2 : 0, L'\0');
    ok = ok && !(bytes & 1) && RegQueryValueExW(root, name, nullptr, &type, reinterpret_cast<BYTE *>(result.data()), &bytes) == ERROR_SUCCESS;
    if (present)
        *present = ok;
    if (!ok)
        return {};
    while (!result.empty() && !result.back())
        result.pop_back();
    require(result.find(L'\0') == std::wstring::npos, "invalid registry string");
    return result;
}
static void set_string(HKEY key, const wchar_t *name, const std::wstring &value)
{
    require(RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()), DWORD((value.size() + 1) * 2)) == ERROR_SUCCESS,
            "cannot update installer registry state");
}
static std::wstring read(HKEY root, const wchar_t *path, const wchar_t *name, REGSAM view)
{
    Key key;
    if (RegOpenKeyExW(root, path, 0, KEY_READ | view, &key.value) != ERROR_SUCCESS)
        return {};
    return registry_string(key.value, name);
}
#endif
std::vector<fs::path> discover()
{
    std::vector<fs::path> result;
    std::set<std::string> unique;
    const auto add = [&](const fs::path &path) {
        try {
            const auto engine = engine_directory(path);
            if (unique.insert(kwmod_bundle::path_key(engine.generic_u8string())).second)
                result.push_back(engine);
        } catch (const std::exception &) {
        } // Stale registry/library entry, not an installation.
    };
#ifdef _WIN32
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        for (REGSAM view : {KEY_WOW64_32KEY, KEY_WOW64_64KEY}) {
            try {
                const auto ea = read(root, L"Software\\Electronic Arts\\Electronic Arts\\Command and Conquer 3 Kanes Wrath", L"InstallPath", view);
                if (!ea.empty())
                    add(fs::path(ea));
                const auto steam = read(root, L"Software\\Valve\\Steam", root == HKEY_CURRENT_USER ? L"SteamPath" : L"InstallPath", view);
                if (steam.empty())
                    continue;
                std::vector<fs::path> libraries{fs::path(steam)};
                const auto folders = fs::path(steam) / "steamapps/libraryfolders.vdf";
                if (fs::is_regular_file(folders) && fs::file_size(folders) < (8U << 20)) {
                    std::ifstream input(folders, std::ios::binary);
                    const std::string text{std::istreambuf_iterator<char>(input), {}};
                    const std::regex path("\\\"path\\\"\\s*\\\"([^\\\"]+)\\\"");
                    for (auto match = std::sregex_iterator(text.begin(), text.end(), path); match != std::sregex_iterator(); ++match) {
                        auto name = (*match)[1].str();
                        for (size_t at = 0; (at = name.find("\\\\", at)) != std::string::npos; ++at)
                            name.replace(at, 2, "\\");
                        libraries.push_back(fs::u8path(name));
                    }
                }
                for (const auto &library : libraries) {
                    const auto apps = library / "steamapps";
                    if (!fs::is_directory(apps))
                        continue;
                    for (const auto &item : fs::directory_iterator(apps)) {
                        const auto name = item.path().filename().u8string();
                        if (name.compare(0, 12, "appmanifest_") || item.path().extension() != ".acf" || !item.is_regular_file() ||
                            item.file_size() > (8U << 20))
                            continue;
                        std::ifstream input(item.path(), std::ios::binary);
                        const std::string text{std::istreambuf_iterator<char>(input), {}};
                        std::smatch match;
                        if (std::regex_search(text, match, std::regex("\\\"installdir\\\"\\s*\\\"([^\\\"]+)\\\""))) {
                            const auto relative = fs::u8path(match[1].str());
                            if (!relative.empty() && relative == relative.filename() && relative != "." && relative != "..")
                                add(apps / "common" / relative);
                        }
                    }
                }
            } catch (const std::exception &) {
                // A stale, inaccessible or malformed launcher registration
                // must not disable already found games or manual selection.
            }
        }
    }
#else
    (void)add;
#endif
    return result;
}
static void wine_activation_entry(const fs::path &engine, bool installing, bool legacy)
{
#ifdef _WIN32
    if (!under_wine())
        return;
    struct ActivationLock {
        HANDLE handle = CreateMutexW(nullptr, FALSE, L"Local\\KWNative-WineBootstrap");
        ActivationLock()
        {
            require(handle != nullptr, "cannot lock Wine activation state");
            const DWORD result = WaitForSingleObject(handle, 5000);
            if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED) {
                CloseHandle(handle);
                handle = nullptr;
                throw std::runtime_error("another installer is updating Wine activation");
            }
        }
        ~ActivationLock()
        {
            ReleaseMutex(handle);
            CloseHandle(handle);
        }
    } activation_lock;
    const auto receipt = read_receipt(engine);
    if (installing && receipt.products.empty())
        return;
    if (!installing && !legacy && !receipt.products.empty())
        return;
    const wchar_t *state_path = legacy ? L"Software\\KWNative\\WineDinput8" : L"Software\\KWNative\\WineWinmm";
    const wchar_t *entry = legacy ? L"dinput8" : L"winmm";
    constexpr const wchar_t *override_path = L"Software\\Wine\\AppDefaults\\cnc3ep1.dat\\DllOverrides";
    Key state, overrides, owners;
    if (!installing && RegOpenKeyExW(HKEY_CURRENT_USER, state_path, 0, KEY_ALL_ACCESS, &state.value) != ERROR_SUCCESS)
        return;
    if (installing)
        require(RegCreateKeyExW(HKEY_CURRENT_USER, state_path, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &state.value, nullptr) == ERROR_SUCCESS,
                "cannot create Wine activation ownership state");
    require(RegCreateKeyExW(HKEY_CURRENT_USER, override_path, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &overrides.value, nullptr) == ERROR_SUCCESS,
            "cannot access game-specific Wine override");
    require(RegCreateKeyExW(state.value, L"Owners", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &owners.value, nullptr) == ERROR_SUCCESS,
            "cannot access Wine activation owners");
    const auto id = fs::u8path(installation_id(engine)).wstring();
    if (installing) {
        if (registry_string(state.value, L"Schema") != L"1") {
            bool present = false;
            const auto original = registry_string(overrides.value, entry, &present);
            set_string(state.value, L"Original", original);
            set_string(state.value, L"Present", present ? L"1" : L"0");
            set_string(state.value, L"Schema", L"1");
        }
        set_string(owners.value, id.c_str(), engine.wstring());
        set_string(overrides.value, entry, L"native,builtin");
    } else {
        (void)RegDeleteValueW(owners.value, id.c_str());
        DWORD count = 0;
        require(RegQueryInfoKeyW(owners.value, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &count, nullptr, nullptr, nullptr, nullptr) ==
                    ERROR_SUCCESS,
                "cannot inspect Wine activation owners");
        if (count)
            return;
        require(registry_string(state.value, L"Schema") == L"1", "unknown Wine activation receipt");
        if (registry_string(overrides.value, entry) == L"native,builtin") {
            if (registry_string(state.value, L"Present") == L"1")
                set_string(overrides.value, entry, registry_string(state.value, L"Original"));
            else
                require(RegDeleteValueW(overrides.value, entry) == ERROR_SUCCESS, "cannot restore Wine override");
        }
        // Only our own bookkeeping is removed. Keep the AppDefaults key and
        // any value edited by the user after installation.
        RegCloseKey(owners.value);
        owners.value = nullptr;
        RegCloseKey(state.value);
        state.value = nullptr;
        require(RegDeleteTreeW(HKEY_CURRENT_USER, state_path) == ERROR_SUCCESS, "cannot remove Wine activation bookkeeping");
    }
#else
    (void)engine;
    (void)installing;
    (void)legacy;
#endif
}
void wine_activation(const fs::path &engine, bool installing)
{
    wine_activation_entry(engine, installing, false);
    // Retire only our recorded legacy override, and only after the legacy DLL
    // is gone. A foreign/replaced proxy and other installations remain untouched.
    std::error_code error;
    const bool legacy_present = fs::exists(engine / "dinput8.dll", error);
    if (!error && !legacy_present)
        wine_activation_entry(engine, false, true);
}
void result_file(const fs::path &file, const std::map<std::string, std::string> &values)
{
    if (file.empty())
        return;
#ifdef _WIN32
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.put(char(0xff));
        out.put(char(0xfe));
        require(bool(out), "cannot create installer result");
    }
    for (const auto &[key, value] : values)
        require(WritePrivateProfileStringW(L"Result", fs::u8path(key).c_str(), fs::u8path(value).c_str(), file.c_str()) != 0,
                "cannot write installer result");
#else
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << "[Result]\n";
    for (const auto &[key, value] : values)
        out << key << '=' << value << '\n';
    require(bool(out), "cannot write installer result");
#endif
}
} // namespace kwmod_install
