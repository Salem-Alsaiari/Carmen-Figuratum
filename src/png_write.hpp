// PNG writer: pack the pixels with zlib's fixed Huffman codes, then wrap them in chunks.
#pragma once
#include "png.hpp"

namespace png {

struct BitWriter {
    Bytes& out;
    unsigned buf = 0;
    int used = 0;

    void bits(unsigned v, int n) {  // lowest bit first
        buf |= v << used;
        for (used += n; used >= 8; used -= 8, buf >>= 8) out.push_back(buf & 255);
    }
    void code(unsigned v, int n) {  // Huffman codes go highest bit first
        while (n--) bits(v >> n & 1, 1);
    }
    void literal(int v) {
        if (v < 144) code(0x30 + v, 8);
        else if (v < 256) code(0x190 + v - 144, 9);
        else if (v < 280) code(v - 256, 7);
        else code(0xC0 + v - 280, 8);
    }
};

inline void put32(Bytes& out, unsigned v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(v >> shift & 255);
}

inline Bytes deflate(const Bytes& data) {
    Bytes out = {0x78, 0x01};
    BitWriter w{out};
    w.bits(1, 1);  // last block
    w.bits(1, 2);  // fixed codes
    std::vector<size_t> seen(65536, data.size());  // where each group of 4 bytes last appeared
    for (size_t i = 0; i < data.size();) {
        size_t len = 0, back = 0;
        if (i + 4 <= data.size()) {
            size_t& last = seen[be32(data, i) * 2654435761u >> 16];
            if (last < i && i - last <= 32768) {
                back = i - last;
                while (len < 258 && i + len < data.size() && data[i + len] == data[last + len]) ++len;
            }
            last = i;
        }
        if (len < 4) {
            w.literal(data[i++]);
            continue;
        }
        int l = 28, d = 29;
        while (len_base[l] > int(len)) --l;
        while (dist_base[d] > int(back)) --d;
        w.literal(257 + l);
        w.bits(unsigned(len) - len_base[l], len_extra[l]);
        w.code(d, 5);
        w.bits(unsigned(back) - dist_base[d], dist_extra[d]);
        i += len;
    }
    w.literal(256);
    w.bits(0, 7);  // fill the last byte
    unsigned a = 1, b = 0;
    for (const unsigned char c : data) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    put32(out, b << 16 | a);
    return out;
}

inline void put_chunk(Bytes& out, const std::string& name, const Bytes& data) {
    put32(out, unsigned(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), data.begin(), data.end());
    unsigned crc = ~0u;
    for (size_t i = start; i < out.size(); ++i) {
        crc ^= out[i];
        for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    put32(out, ~crc);
}

// Saves the colours only; transparency is dropped.
inline Bytes encode(const Image& img) {
    Bytes out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}, header, raw;
    put32(header, img.w);
    put32(header, img.h);
    header.insert(header.end(), {8, 2, 0, 0, 0});  // 8 bits per colour, RGB
    raw.reserve((size_t(img.w) * 3 + 1) * img.h);
    for (size_t i = 0; i < img.rgba.size(); i += 4) {
        if (i % (size_t(img.w) * 4) == 0) raw.push_back(0);  // each row starts with its filter: none
        raw.insert(raw.end(), &img.rgba[i], &img.rgba[i] + 3);
    }
    put_chunk(out, "IHDR", header);
    put_chunk(out, "IDAT", deflate(raw));
    put_chunk(out, "IEND", {});
    return out;
}

}  // namespace png
