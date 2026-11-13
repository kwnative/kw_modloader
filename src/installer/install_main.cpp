/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "install_platform.hpp"
#include "../../tools/bundle_format.hpp"
#include <iostream>
static int run(const std::vector<std::string> &args)
{
    namespace fs = std::filesystem;
    using kwmod_bundle::require;
    fs::path output;
    try {
        require(
            !args.empty(),
            "kw_install discover|resolve|plan|install|uninstall|recover --target DIR [--payload DIR --product kw-suite|kw-modloader --version VERSION] [--wine-activate] [--output RESULT.ini]");
        std::map<std::string, std::string> options;
        bool activate = false;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--wine-activate") {
                activate = true;
                continue;
            }
            require(i + 1 < args.size(), "missing installer option value");
            const auto name = args[i++];
            require(name == "--target" || name == "--payload" || name == "--product" || name == "--version" || name == "--output",
                    "unknown installer option");
            require(options.emplace(name, args[i]).second, "duplicate installer option");
        }
        if (options.count("--output"))
            output = fs::absolute(fs::u8path(options.at("--output")));
        if (options.count("--product"))
            require(options.at("--product") == "kw-suite" || options.at("--product") == "kw-modloader", "unknown installer product");
        std::map<std::string, std::string> result{{"wine", kwmod_install::under_wine() ? "1" : "0"}};
        if (args[0] == "discover") {
            const auto candidates = kwmod_install::discover();
            result["count"] = std::to_string(candidates.size());
            for (size_t i = 0; i < candidates.size(); ++i)
                result["path" + std::to_string(i)] = candidates[i].u8string();
        } else if (args[0] == "verify") {
            require(options.count("--payload"), "verify needs payload");
            const auto content = kwmod_install::verify_payload(fs::u8path(options.at("--payload")));
            result["files"] = std::to_string(content.records.size());
        } else {
            require(options.count("--target"), "select a game directory");
            const auto engine = kwmod_install::engine_directory(fs::u8path(options.at("--target")));
            result["engine"] = engine.u8string();
            result["id"] = kwmod_install::installation_id(engine);
            if (args[0] == "resolve") {
            } else if (args[0] == "recover")
                kwmod_install::recover(engine);
            else if (args[0] == "install" || args[0] == "plan") {
                require(options.count("--payload") && options.count("--product") && options.count("--version"),
                        "install needs payload, product and version");
                const auto payload = fs::u8path(options.at("--payload"));
                const auto &product = options.at("--product"), &version = options.at("--version");
                if (args[0] == "plan") {
                    const auto plan = kwmod_install::plan_install(payload, engine, product, version);
                    result["changes"] = std::to_string(plan.changes.size());
                    result["preserved"] = std::to_string(plan.retained.size());
                } else {
                    kwmod_install::install(payload, engine, product, version);
                    if (activate)
                        kwmod_install::wine_activation(engine, true);
                }
            } else if (args[0] == "uninstall") {
                require(options.count("--product"), "uninstall needs product");
                if (kwmod_install::read_receipt(engine).products.count(options.at("--product")))
                    kwmod_install::uninstall(engine, options.at("--product"));
                kwmod_install::wine_activation(engine, false);
            } else
                throw std::runtime_error("unknown installer operation");
        }
        result["error"] = "";
        kwmod_install::result_file(output, result);
        std::cout << "OK " << args[0] << '\n';
        return 0;
    } catch (const std::exception &error) {
        try {
            kwmod_install::result_file(output, {{"error", error.what()}});
        } catch (...) {
        }
        std::cerr << "Installer: " << error.what() << '\n';
        if (const auto system = dynamic_cast<const std::system_error *>(&error))
            if (system->code() == std::errc::permission_denied || system->code().value() == 5)
                return 5;
        return 1;
    }
}
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
{
    std::vector<std::string> arguments;
    for (int i = 1; i < argc; ++i)
        arguments.push_back(std::filesystem::path(argv[i]).u8string());
    return run(arguments);
}
#else
int main(int argc, char **argv)
{
    return run({argv + 1, argv + argc});
}
#endif
