// Reads every picture in tests/images with our readers and with stb_image, a premade library, and compares
// every pixel. The library is only used here, never by the program. Run from the project folder.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "../src/decode.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

static void compare(const Bytes& bytes, bool jpg) {
    int w, h;
    unsigned char* p = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, nullptr, 4);
    check(p, "stb_image can't read it");
    const Bytes want(p, p + size_t(w) * h * 4);
    stbi_image_free(p);

    const Image img = decode_image(bytes);
    check(img.w == w && img.h == h, "wrong size");
    int biggest = 0;
    double total = 0;
    for (size_t i = 0; i < want.size(); ++i) {
        const int diff = std::abs(img.rgba[i] - want[i]);
        biggest = std::max(biggest, diff);
        total += diff;
    }
    // PNG is exact. JPG readers round differently, and stb_image blurs colour edges that we keep blocky.
    check(biggest <= (jpg ? 40 : 0) && total / want.size() <= 0.5, "the pixels are different");
}

int main() {
    int pictures = 0, damaged = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator("tests/images")) {
        if (!entry.is_regular_file()) continue;
        const std::string name = entry.path().generic_string();
        std::ifstream file(entry.path(), std::ios::binary);
        const Bytes bytes((std::istreambuf_iterator<char>(file)), {});
        try {
            compare(bytes, !bytes.empty() && bytes[0] == 0xFF);
        } catch (const std::exception& e) {
            std::cerr << name << ": " << e.what() << '\n';
            return 1;
        }
        ++pictures;

        // Damaged files must give an error or a wrong picture, never a crash
        if (bytes.size() > 100000) continue;
        for (size_t i = 0; i < 100; ++i, ++damaged) {
            Bytes bad = bytes;
            if (i % 2) bad.resize(bytes.size() * i / 100);
            else bad[bytes.size() * i / 100] ^= 1 << i / 2 % 8;
            try {
                decode_image(bad);
                if (i % 2) {
                    std::cerr << name << ": a cut-off file was accepted\n";
                    return 1;
                }
            } catch (const std::runtime_error&) {
            }
        }
    }
    if (!pictures) {
        std::cerr << "There are no pictures in tests/images\n";
        return 1;
    }
    std::cout << pictures << " pictures correct, " << damaged << " damaged copies handled\n";
}
