/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Modloader
 */
#include "../src/loader/startup_binding.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <stdexcept>
static void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}
int main(int argc, char **argv)
{
    try {
        require(argc > 1, "provide engine images for private compatibility checks");
        for (int n = 1; n < argc; ++n) {
            std::ifstream input(argv[n], std::ios::binary);
            std::vector<unsigned char> file((std::istreambuf_iterator<char>(input)), {});
            require(file.size() > 256, "missing engine image");
            uint32_t nt = kw_start_u32(file.data() + 60), opt = nt + 24;
            require(kw_start_span(file.size(), opt, 96), "invalid input PE");
            uint32_t size = kw_start_u32(file.data() + opt + 56), base = kw_start_u32(file.data() + opt + 28);
            require(size < 256 * 1024 * 1024U, "invalid image size");
            std::vector<unsigned char> image(size);
            uint32_t headers = kw_start_u32(file.data() + opt + 60);
            require(headers <= file.size() && headers <= size, "invalid headers");
            memcpy(image.data(), file.data(), headers);
            uint32_t sections = opt + kw_start_u16(file.data() + nt + 20);
            for (unsigned s = 0; s < kw_start_u16(file.data() + nt + 6); ++s) {
                const auto *section = file.data() + sections + s * 40;
                uint32_t target = kw_start_u32(section + 12), bytes = kw_start_u32(section + 16), source = kw_start_u32(section + 20);
                require(kw_start_span(size, target, bytes) && kw_start_span(file.size(), source, bytes), "invalid section");
                memcpy(image.data() + target, file.data() + source, bytes);
            }
            kw_startup_binding binding{};
            require(kw_startup_find(image.data(), image.size(), base, &binding), "unique CRT/WinMain startup binding missing");
            auto original = image[binding.main_call];
            image[binding.main_call] = 0x90;
            kw_startup_binding ignored{};
            require(!kw_startup_find(image.data(), image.size(), base, &ignored), "tampered call accepted");
            image[binding.main_call] = original;
            require(!kw_startup_find(image.data(), 128, base, &ignored), "truncated image accepted");
            const uint32_t prefix = binding.main_call - 24;
            if (kw_start_code(image.data(), image.size(), sections, kw_start_u16(file.data() + nt + 6), prefix + 64, 41)) {
                memcpy(image.data() + prefix + 64, image.data() + prefix, 41);
                require(!kw_startup_find(image.data(), image.size(), base, &ignored), "ambiguous binding accepted");
            }
            std::cout << argv[n] << " entry_call=" << std::hex << binding.entry_call << " main_call=" << binding.main_call << std::dec << " PASS\n";
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
