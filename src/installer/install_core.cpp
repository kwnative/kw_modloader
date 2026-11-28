/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "install_core.hpp"
#include "../../tools/bundle_format.hpp"
#include "../../tools/bundle_stage.hpp"
#include <algorithm>
#include <iostream>
#include <sstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace kwmod_install
{
using kwmod_bundle::Json;
using kwmod_bundle::JsonReader;
using kwmod_bundle::path_key;
using kwmod_bundle::quote;
using kwmod_bundle::require;
using kwmod_bundle::sha256;
static constexpr const char *state_name = ".kw-install";
static constexpr const char *receipt_name = ".kw-install/receipt.json";
#ifdef KWMOD_INSTALL_TESTING
int test_interrupt_after = -1;
#endif
static std::string text(const fs::path &file)
{
    require(fs::file_size(file) <= (64ULL << 20), "installer metadata exceeds size budget");
    std::ifstream input(file, std::ios::binary);
    require(bool(input), "cannot open installer metadata");
    std::ostringstream out;
    out << input.rdbuf();
    require(!input.bad(), "cannot read installer metadata");
    return out.str();
}
static void write(const fs::path &file, const std::string &value)
{
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(value.data(), static_cast<std::streamsize>(value.size()));
    out.close();
    require(bool(out), "cannot write installer metadata");
}
static bool reparse(const fs::path &path)
{
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return fs::is_symlink(fs::symlink_status(path));
#endif
}
static fs::path safe(const fs::path &engine, const std::string &name, bool internal = false)
{
    kwmod_bundle::relative_name(name);
    const auto relative = fs::u8path(name);
    require(internal || path_key(relative.begin()->u8string()) != path_key(state_name), "payload cannot own installer metadata");
    fs::path cursor = engine;
    for (const auto &part : relative) {
        require(!reparse(cursor), "reparse point in installation path");
        fs::path existing;
        if (fs::is_directory(cursor))
            for (const auto &child : fs::directory_iterator(cursor))
                if (path_key(child.path().filename().u8string()) == path_key(part.u8string())) {
                    require(existing.empty(), "ambiguous case-colliding installation filenames");
#ifndef _WIN32
                    require(child.path().filename().u8string() == part.u8string(), "case-colliding installation filename");
#endif
                    existing = child.path();
                }
        cursor = existing.empty() ? cursor / part : existing;
    }
    require(!reparse(cursor), "reparse point at installation destination");
    return cursor;
}
static std::string digest(const fs::path &path)
{
    if (!fs::exists(path))
        return {};
    require(!reparse(path) && fs::is_regular_file(path), "expected a regular installation file");
    return sha256(path);
}
static bool configuration(const std::string &path)
{
    const auto extension = path_key(fs::u8path(path).extension().u8string());
    return extension == ".INI" || extension == ".KWPLUGIN";
}
static void allowed(const std::string &path, bool legacy_receipt = false)
{
    kwmod_bundle::relative_name(path);
    const auto key = path_key(path);
    require((legacy_receipt && key == "DINPUT8.DLL") || key == "WINMM.DLL" || key == "KW_RUNTIME.DLL" || key == "KW_ENGINE.DLL" ||
                key == "README-BUNDLE.MD" || key.compare(0, 8, "PLUGINS/") == 0 || key.compare(0, 5, "DOCS/") == 0 ||
                key.compare(0, 9, "LICENSES/") == 0,
            "payload contains a destination outside the loader/plugin layout: " + path);
    const auto extension = path_key(fs::u8path(path).extension().u8string());
    require(extension != ".DAT" && extension != ".BIG" && extension != ".SKUDEF", "installer cannot distribute or replace game data");
}
static void product_name(const std::string &name)
{
    require(name == "kw-modloader" || name == "kw-suite", "unknown installer product");
}
static bool preserved_path(const std::string &name)
{
    const std::string prefix = ".kw-install/preserved/";
    if (name.compare(0, prefix.size(), prefix))
        return false;
    const auto slash = name.find('/', prefix.size());
    require(slash != std::string::npos && slash > prefix.size() &&
                name.find_first_not_of("0123456789", prefix.size()) == slash,
            "invalid preservation generation");
    allowed(name.substr(slash + 1), true);
    return true;
}
static bool internal_change(const std::string &name)
{
    return name == receipt_name || preserved_path(name);
}
fs::path engine_directory(const fs::path &selected)
{
    auto root = fs::canonical(selected);
    if (!fs::is_regular_file(root / "cnc3ep1.dat"))
        root = fs::canonical(root / "RetailExe" / "1.2");
    const auto image = safe(root, "cnc3ep1.dat");
    std::ifstream input(image, std::ios::binary);
    unsigned char header[64]{};
    input.read(reinterpret_cast<char *>(header), sizeof(header));
    require(bool(input) && header[0] == 'M' && header[1] == 'Z', "select the Kane's Wrath game folder or RetailExe/1.2");
    const uint32_t offset = uint32_t(header[60]) | (uint32_t(header[61]) << 8) | (uint32_t(header[62]) << 16) | (uint32_t(header[63]) << 24);
    require(offset <= fs::file_size(image) && fs::file_size(image) - offset >= 6, "invalid PE image layout");
    input.seekg(offset);
    unsigned char signature[6]{};
    input.read(reinterpret_cast<char *>(signature), sizeof(signature));
    require(bool(input) && signature[0] == 'P' && signature[1] == 'E' && !signature[2] && !signature[3] && signature[4] == 0x4c && signature[5] == 1,
            "the selected game engine is not Windows x86");
    return root;
}
std::string installation_id(const fs::path &engine)
{
    const auto value = path_key(fs::canonical(engine).generic_u8string());
    kwmod_bundle::Sha256 hash;
    hash.update(value.data(), value.size());
    return hash.finish().substr(0, 24);
}
static std::string receipt_text(const Receipt &receipt)
{
    std::ostringstream out;
    out << "{\"schema\":\"kw-install.v1\",\"generation\":" << receipt.generation << ",\"products\":{";
    bool comma = false;
    for (const auto &[name, version] : receipt.products) {
        out << (comma ? "," : "") << quote(name) << ':' << quote(version);
        comma = true;
    }
    out << "},\"files\":[";
    comma = false;
    for (const auto &[key, entry] : receipt.files) {
        (void)key;
        out << (comma ? "," : "") << "{\"path\":" << quote(entry.file.name) << ",\"sha256\":" << quote(entry.file.hash)
            << ",\"size\":" << entry.file.size << ",\"owners\":[";
        bool owner_comma = false;
        for (const auto &owner : entry.owners) {
            out << (owner_comma ? "," : "") << quote(owner);
            owner_comma = true;
        }
        out << "]}";
        comma = true;
    }
    out << "]}\n";
    return out.str();
}
static void valid_hash(const std::string &hash, bool absent = false)
{
    require((absent && hash.empty()) || (hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == std::string::npos),
            "invalid installer digest");
}
Receipt read_receipt(const fs::path &engine)
{
    const auto file = safe(engine, receipt_name, true);
    if (!fs::exists(file))
        return {};
    const auto value = JsonReader(text(file)).parse();
    require(value.at("schema").string() == "kw-install.v1", "unknown installation receipt schema");
    require(value.at("products").kind == Json::Kind::Object && value.at("files").kind == Json::Kind::Array, "invalid installation receipt");
    Receipt receipt;
    receipt.generation = value.at("generation").integer();
    for (const auto &[name, version] : value.at("products").object) {
        product_name(name);
        receipt.products.emplace(name, version.string());
    }
    for (const auto &row : value.at("files").array) {
        Entry entry;
        entry.file = {row.at("path").string(), row.at("sha256").string(), row.at("size").integer()};
        allowed(entry.file.name, true);
        (void)safe(engine, entry.file.name);
        valid_hash(entry.file.hash);
        require(row.at("owners").kind == Json::Kind::Array, "invalid receipt owners");
        for (const auto &owner : row.at("owners").array) {
            require(receipt.products.count(owner.string()), "receipt owner is not an installed product");
            require(entry.owners.insert(owner.string()).second, "duplicate receipt owner");
        }
        require(!entry.owners.empty() && receipt.files.emplace(path_key(entry.file.name), entry).second, "duplicate or unowned receipt file");
    }
    return receipt;
}
static void preserve_copy(Plan &plan, const std::string &name, const std::string &hash)
{
    require(plan.receipt.generation != UINT64_MAX, "installation generation exhausted");
    const auto backup = ".kw-install/preserved/" + std::to_string(plan.receipt.generation + 1) + '/' + name;
    require(preserved_path(backup), "invalid preservation destination");
    const auto current = digest(safe(plan.engine, backup, true));
    require(current.empty() || current == hash, "preserved file already exists with different contents: " + backup);
    if (current.empty())
        plan.changes.push_back({backup, {}, hash, safe(plan.engine, name)});
    plan.retained.push_back(backup);
}
static void release_removed(Plan &plan, const std::string &product, const std::set<std::string> &wanted)
{
    for (auto it = plan.receipt.files.begin(); it != plan.receipt.files.end();) {
        auto &entry = it->second;
        if (!wanted.count(it->first))
            entry.owners.erase(product);
        if (!entry.owners.empty()) {
            ++it;
            continue;
        }
        const auto hash = digest(safe(plan.engine, entry.file.name));
        if (hash == entry.file.hash)
            plan.changes.push_back({entry.file.name, hash, {}, {}});
        else if (!hash.empty()) {
            if (path_key(fs::u8path(entry.file.name).extension().u8string()) == ".INI")
                plan.retained.push_back(entry.file.name);
            else {
                // An edited manifest can keep an obsolete plugin active. Keep
                // the user's contents outside the loader's search directory.
                preserve_copy(plan, entry.file.name, hash);
                plan.changes.push_back({entry.file.name, hash, {}, {}});
            }
        }
        it = plan.receipt.files.erase(it);
    }
}
kwmod_bundle::Inventory verify_payload(const fs::path &payload)
{
    auto content = kwmod_bundle::inventory(fs::canonical(payload));
    std::set<std::string> names;
    for (const auto &record : content.records) {
        allowed(record.name);
        names.insert(path_key(record.name));
    }
    require(names.count("WINMM.DLL") && names.count("KW_RUNTIME.DLL") && names.count("KW_ENGINE.DLL"), "incomplete loader runtime payload");
    return content;
}
Plan plan_install(const fs::path &payload, const fs::path &selected, const std::string &product, const std::string &version)
{
    product_name(product);
    require(!version.empty() && version.size() < 128, "invalid product version");
    const auto source = fs::canonical(payload);
    const auto content = verify_payload(source);
    Plan plan;
    plan.engine = engine_directory(selected);
    require(source != plan.engine, "installer source cannot be the engine directory");
    plan.receipt = read_receipt(plan.engine);
    plan.receipt.products[product] = version;
    std::set<std::string> wanted;
    for (const auto &record : content.records) {
        allowed(record.name);
        const auto &src = source / fs::u8path(record.name);
        require(!reparse(src), "reparse point in payload");
        auto destination = record.name;
        const auto existing = digest(safe(plan.engine, destination));
        auto owned = plan.receipt.files.find(path_key(destination));
        if (configuration(destination) && !existing.empty() && (owned == plan.receipt.files.end() || existing != owned->second.file.hash)) {
            plan.retained.push_back(destination);
            if (owned != plan.receipt.files.end()) {
                owned->second.owners.insert(product);
                wanted.insert(path_key(destination));
            }
            destination += ".defaults";
            owned = plan.receipt.files.find(path_key(destination));
        }
        const auto current = digest(safe(plan.engine, destination));
        if (owned == plan.receipt.files.end() && current == record.hash) {
            // Identical pre-existing files remain unowned; uninstall must leave
            // an earlier manual installation exactly as it was.
            plan.retained.push_back(destination);
            continue;
        }
        require(current.empty() || owned != plan.receipt.files.end(), "refusing to replace an unowned file: " + destination);
        if (!current.empty() && current != owned->second.file.hash)
            preserve_copy(plan, destination, current);
        Entry entry{{destination, record.hash, record.size}, {product}};
        if (owned != plan.receipt.files.end())
            entry.owners.insert(owned->second.owners.begin(), owned->second.owners.end());
        plan.receipt.files[path_key(destination)] = entry;
        wanted.insert(path_key(destination));
        if (current != record.hash)
            plan.changes.push_back({destination, current, record.hash, src});
    }
    release_removed(plan, product, wanted);
    return plan;
}
Plan plan_uninstall(const fs::path &selected, const std::string &product)
{
    product_name(product);
    Plan plan;
    plan.engine = engine_directory(selected);
    plan.receipt = read_receipt(plan.engine);
    require(plan.receipt.products.count(product), "this product has no installation receipt in the selected game");
    release_removed(plan, product, {});
    plan.receipt.products.erase(product);
    return plan;
}
static void sync_file(const fs::path &file)
{
#ifdef _WIN32
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(handle != INVALID_HANDLE_VALUE, "cannot flush staged installation file");
    const bool ok = FlushFileBuffers(handle) != 0;
    CloseHandle(handle);
    require(ok, "cannot flush staged installation file");
#else
    const int handle = open(file.c_str(), O_RDWR | O_CLOEXEC);
    require(handle >= 0, "cannot flush staged installation file");
    const bool ok = fsync(handle) == 0;
    close(handle);
    require(ok, "cannot flush staged installation file");
#endif
}
static void replace(const fs::path &from, const fs::path &to)
{
#ifdef _WIN32
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(), std::system_category(), "cannot publish installation file");
#else
    fs::rename(from, to);
    const int directory = open(to.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory >= 0) {
        (void)fsync(directory);
        close(directory);
    }
#endif
}
class Lock
{
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int handle = -1;
#endif
  public:
    explicit Lock(const fs::path &engine)
    {
        const auto state = safe(engine, state_name, true);
        fs::create_directory(state);
        const auto file = safe(engine, ".kw-install/install.lock", true);
#ifdef _WIN32
        handle = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            throw std::system_error(GetLastError(), std::system_category(), "installation is locked or not writable");
#else
        handle = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (handle < 0)
            throw std::system_error(errno, std::generic_category(), "installation is not writable");
        if (flock(handle, LOCK_EX | LOCK_NB)) {
            close(handle);
            handle = -1;
            throw std::runtime_error("another installer holds this game directory");
        }
#endif
    }
    ~Lock()
    {
#ifdef _WIN32
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
#else
        if (handle >= 0)
            close(handle);
#endif
    }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
};
static void not_running(const fs::path &engine)
{
#ifdef _WIN32
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    require(snapshot != INVALID_HANDLE_VALUE, "cannot check running game processes");
    bool running = false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"cnc3ep1.dat") && _wcsicmp(entry.szExeFile, L"cnc3ep1.exe") && _wcsicmp(entry.szExeFile, L"CNC3.exe"))
            continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process)
            continue;
        wchar_t path[32768];
        DWORD size = 32768;
        if (QueryFullProcessImageNameW(process, 0, path, &size)) {
            std::error_code error;
            const auto parent = fs::weakly_canonical(fs::path(path).parent_path(), error);
            running |= !error && path_key(parent.generic_u8string()) == path_key(engine.generic_u8string());
        }
        CloseHandle(process);
    }
    CloseHandle(snapshot);
    require(!running, "close the game before installing or uninstalling");
#else
    (void)engine;
#endif
}
static fs::path transaction(const fs::path &engine)
{
    return safe(engine, ".kw-install/transaction", true);
}
static void cleanup(const fs::path &directory)
{
    for (const auto &item : fs::directory_iterator(directory)) {
        const auto name = item.path().filename().u8string();
        bool valid = name == "journal.json" || name == "journal.tmp";
        for (const std::string prefix : {"old-", "new-", "tmp-"})
            if (name.compare(0, prefix.size(), prefix) == 0)
                valid |= name.size() > prefix.size() && name.find_first_not_of("0123456789", prefix.size()) == std::string::npos;
        require(valid && !reparse(item.path()) && item.is_regular_file(), "unexpected file in installer transaction; manual inspection required");
    }
    for (const auto &item : fs::directory_iterator(directory))
        fs::remove(item.path());
    fs::remove(directory);
}
static void recover_locked(const fs::path &engine)
{
    const auto directory = transaction(engine);
    if (!fs::exists(directory))
        return;
    const auto journal = directory / "journal.json";
    if (!fs::exists(journal)) {
        cleanup(directory); // No destination operation can precede the journal.
        return;
    }
    require(!reparse(journal), "reparse installer journal");
    const auto metadata = JsonReader(text(journal)).parse();
    require(metadata.at("schema").string() == "kw-install-transaction.v1", "unknown recovery journal");
    const auto &rows = metadata.at("changes");
    require(rows.kind == Json::Kind::Array && !rows.array.empty(), "empty recovery journal");
    std::vector<Change> changes;
    std::set<std::string> paths;
    for (const auto &row : rows.array) {
        Change change{row.at("path").string(), row.at("before").string(), row.at("after").string(), {}};
        valid_hash(change.before, true);
        valid_hash(change.after, true);
        require(paths.insert(path_key(change.path)).second, "duplicate recovery destination");
        const bool archived = preserved_path(change.path);
        require(!archived || (change.before.empty() && !change.after.empty()), "invalid preserved-file recovery operation");
        if (!internal_change(change.path))
            allowed(change.path, true);
        (void)safe(engine, change.path, internal_change(change.path));
        changes.push_back(std::move(change));
    }
    require(changes.back().path == receipt_name && !changes.back().after.empty(), "receipt must be the recovery commit marker");
    if (digest(safe(engine, receipt_name, true)) == changes.back().after) {
        cleanup(directory); // Receipt publication committed the operation.
        return;
    }
    for (size_t i = changes.size(); i-- > 0;) {
        const auto &change = changes[i];
        const auto destination = safe(engine, change.path, internal_change(change.path));
        const auto current = digest(destination);
        if (current == change.before)
            continue;
        require(current == change.after, "installation changed during recovery; refusing to overwrite it: " + change.path);
        if (change.before.empty())
            fs::remove(destination);
        else {
            const auto backup = directory / ("old-" + std::to_string(i));
            require(digest(backup) == change.before, "recovery backup is missing or edited");
            const auto temporary = directory / ("tmp-" + std::to_string(i));
            require(!reparse(temporary), "reparse recovery temporary");
            fs::copy_file(backup, temporary, fs::copy_options::overwrite_existing);
            sync_file(temporary);
            replace(temporary, destination);
        }
    }
    cleanup(directory);
}
void apply(const Plan &input)
{
    const auto &engine = input.engine;
    require(engine_directory(engine) == engine, "installation target changed");
    not_running(engine);
    const auto directory = transaction(engine);
    require(!fs::exists(directory), "recover the interrupted transaction before creating a new plan");
    fs::create_directory(directory);
    auto changes = input.changes;
    const auto receipt = directory / ("new-" + std::to_string(changes.size()));
    auto committed = input.receipt;
    require(committed.generation != UINT64_MAX, "installation generation exhausted");
    ++committed.generation;
    write(receipt, receipt_text(committed));
    const auto previous = digest(safe(engine, receipt_name, true));
    const auto next = sha256(receipt);
    // Always commit a receipt last, even when all payload files are retained.
    changes.push_back({receipt_name, previous, next, receipt});
    std::ostringstream journal;
    journal << "{\"schema\":\"kw-install-transaction.v1\",\"changes\":[";
    for (size_t i = 0; i < changes.size(); ++i) {
        const auto &change = changes[i];
        const auto destination = safe(engine, change.path, internal_change(change.path));
        require(digest(destination) == change.before, "installation changed after planning: " + change.path);
        if (!change.before.empty()) {
            const auto backup = directory / ("old-" + std::to_string(i));
            fs::copy_file(destination, backup);
            sync_file(backup);
        }
        if (!change.after.empty()) {
            const auto staged = directory / ("new-" + std::to_string(i));
            if (staged != change.source)
                fs::copy_file(change.source, staged);
            require(digest(staged) == change.after, "source changed during staging");
            sync_file(staged);
        }
        journal << (i ? "," : "") << "{\"path\":" << quote(change.path) << ",\"before\":" << quote(change.before)
                << ",\"after\":" << quote(change.after) << '}';
    }
    journal << "]}\n";
    write(directory / "journal.tmp", journal.str());
    sync_file(directory / "journal.tmp");
    replace(directory / "journal.tmp", directory / "journal.json");
    try {
        for (size_t i = 0; i < changes.size(); ++i) {
            const auto &change = changes[i];
            const auto destination = safe(engine, change.path, internal_change(change.path));
            require(digest(destination) == change.before, "installation changed during commit");
            if (change.after.empty())
                fs::remove(destination);
            else {
                fs::create_directories(destination.parent_path());
                const auto temporary = directory / ("tmp-" + std::to_string(i));
                fs::copy_file(directory / ("new-" + std::to_string(i)), temporary);
                sync_file(temporary);
                replace(temporary, destination);
            }
#ifdef KWMOD_INSTALL_TESTING
            if (test_interrupt_after == int(i))
                throw int(71); // Simulate process death: bypass ordinary rollback.
#endif
        }
        cleanup(directory);
    } catch (const std::exception &) {
        recover_locked(engine);
        throw;
    }
    for (const auto &name : input.retained)
        std::cout << "Preserved " << name << '\n';
}
void install(const fs::path &payload, const fs::path &selected, const std::string &product, const std::string &version)
{
    const auto engine = engine_directory(selected);
    Lock lock(engine);
    not_running(engine);
    recover_locked(engine);
    apply(plan_install(payload, engine, product, version));
}
void uninstall(const fs::path &selected, const std::string &product)
{
    const auto engine = engine_directory(selected);
    Lock lock(engine);
    not_running(engine);
    recover_locked(engine);
    apply(plan_uninstall(engine, product));
}
void recover(const fs::path &selected)
{
    const auto engine = engine_directory(selected);
    Lock lock(engine);
    not_running(engine);
    recover_locked(engine);
}
} // namespace kwmod_install
