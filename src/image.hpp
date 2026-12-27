// Pieces shared by the PNG and JPG readers.
#pragma once
#include <algorithm>
#include <stdexcept>
#include <vector>

using Bytes = std::vector<unsigned char>;

struct Image {
    int w = 0, h = 0;
    Bytes rgba;  // 4 bytes per pixel, left to right, top to bottom
};

// Pictures come from strangers, so every reader calls this before trusting a value in the file.
inline void check(bool ok, const char* problem) {
    if (!ok) throw std::runtime_error(problem);
}

inline int byte_at(const Bytes& d, size_t pos) {
    check(pos < d.size(), "the file ends too early");
    return d[pos];
}
inline int be16(const Bytes& d, size_t pos) { return byte_at(d, pos) << 8 | byte_at(d, pos + 1); }
inline unsigned be32(const Bytes& d, size_t pos) { return unsigned(be16(d, pos)) << 16 | unsigned(be16(d, pos + 2)); }

inline void check_size(unsigned w, unsigned h) {
    check(w > 0 && h > 0, "the picture has no size");
    check((unsigned long long)w * h <= 100000000, "the picture is over 100 million pixels");
}

// Huffman codes give common values short bit patterns. PNG and JPG number them the same way,
// so storing how many codes have each length is enough to decode them.
struct Huffman {
    int count[17] = {};
    std::vector<int> symbols;  // ordered by code

    void check_valid() const {
        int left = 1;
        for (int len = 1; len <= 16; ++len) {
            left = left * 2 - count[len];
            check(left >= 0, "bad Huffman table");
        }
    }

    template <class Bits>
    int decode(Bits& in) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 16; ++len) {
            code |= in.bit();
            if (code - first < count[len]) return symbols[index + code - first];
            index += count[len];
            first = (first + count[len]) * 2;
            code *= 2;
        }
        throw std::runtime_error("bad Huffman code");
    }
};
