// PNG writer: pack the pixels with zlib's fixed Huffman codes, then wrap them in chunks.
#pragma once
#include "parallel.hpp"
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
    // Huffman codes go highest bit first, so they're turned around.
    static unsigned turned(unsigned v, int n) {
        unsigned out = 0;
        for (int i = 0; i < n; ++i) out |= (v >> i & 1) << (n - 1 - i);
        return out;
    }
    void literal(int v) {
        struct Code { unsigned bits; int length; };
        static const std::vector<Code> codes = [] {
            std::vector<Code> all;
            for (int i = 0; i < 288; ++i) {
                if (i < 144) all.push_back({turned(0x30 + i, 8), 8});
                else if (i < 256) all.push_back({turned(0x190 + i - 144, 9), 9});
                else if (i < 280) all.push_back({turned(i - 256, 7), 7});
                else all.push_back({turned(0xC0 + i - 280, 8), 8});
            }
            return all;
        }();
        bits(codes[v].bits, codes[v].length);
    }
};

inline void put32(Bytes& out, unsigned v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(v >> shift & 255);
}

// Packs the bytes between start and end so the result can be joined to the other parts.
inline Bytes pack(const Bytes& data, size_t start, size_t end) {
    Bytes out;
    BitWriter w{out};
    w.bits(end == data.size(), 1);  // last block
    w.bits(1, 2);  // fixed codes
    std::vector<size_t> seen(65536, end);  // where each group of 4 bytes last appeared
    for (size_t i = start; i < end;) {
        size_t len = 0, back = 0;
        if (i + 4 <= end) {
            size_t& last = seen[be32(data, i) * 2654435761u >> 16];
            if (last < i && i - last <= 32768) {
                back = i - last;
                while (len < 258 && i + len < end && data[i + len] == data[last + len]) ++len;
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
        w.bits(BitWriter::turned(d, 5), 5);
        w.bits(unsigned(back) - dist_base[d], dist_extra[d]);
        i += len;
    }
    w.literal(256);
    if (end < data.size()) w.bits(0, 3);  // an empty stored block, which makes the next part start on a whole byte
    w.bits(0, 7);  // fill the last byte
    if (end < data.size()) out.insert(out.end(), {0, 0, 0xFF, 0xFF});
    return out;
}

inline void put_chunk(Bytes& out, const std::string& name, const Bytes& data) {
    put32(out, unsigned(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), data.begin(), data.end());
    static const std::vector<unsigned> table = [] {  // the result for every possible byte
        std::vector<unsigned> t(256);
        for (unsigned i = 0; i < 256; ++i) {
            t[i] = i;
            for (int bit = 0; bit < 8; ++bit) t[i] = t[i] >> 1 ^ (t[i] & 1 ? 0xEDB88320u : 0);
        }
        return t;
    }();
    unsigned crc = ~0u;
    for (size_t i = start; i < out.size(); ++i) crc = crc >> 8 ^ table[(crc ^ out[i]) & 255];
    put32(out, ~crc);
}

// Packs the pixel data in parts, several at a time. Each part gets its own chunk, because then its checksum
// can be made at the same time too.
inline void put_pixels(Bytes& out, const Bytes& data) {
    struct Part { Bytes chunk; size_t size; unsigned a = 0, b = 0; };
    std::vector<Part> parts(data.size() / 500000 + 1);
    const size_t count = parts.size();
    in_parallel(int(count), [&](int from, int to) {
        for (size_t i = from; i < size_t(to); ++i) {
            const size_t start = data.size() * i / count, end = data.size() * (i + 1) / count;
            Part& part = parts[i];
            put_chunk(part.chunk, "IDAT", pack(data, start, end));
            part.size = end - start;
            for (size_t j = start; j < end;) {
                const size_t stop = std::min(end, j + 5552);  // b can't get too big for its type in this many steps
                for (; j < stop; ++j) part.b += part.a += data[j];
                part.a %= 65521;
                part.b %= 65521;
            }
        }
    });
    put_chunk(out, "IDAT", {0x78, 0x01});
    unsigned long long a = 1, b = 0;  // zlib's checksum: a adds up the bytes, b adds up a after every byte
    for (const Part& part : parts) {
        out.insert(out.end(), part.chunk.begin(), part.chunk.end());
        b = (b + part.size * a + part.b) % 65521;
        a = (a + part.a) % 65521;
    }
    Bytes sum;
    put32(sum, unsigned(b << 16 | a));
    put_chunk(out, "IDAT", sum);
}

// Saves the colours only; transparency is dropped.
inline Bytes encode(const Image& img) {
    Bytes out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}, header, raw;
    put32(header, img.w);
    put32(header, img.h);
    header.insert(header.end(), {8, 2, 0, 0, 0});  // 8 bits per colour, RGB
    raw.resize((size_t(img.w) * 3 + 1) * img.h);
    in_parallel(img.h, [&](int from, int to) {
        const unsigned char* in = &img.rgba[size_t(from) * img.w * 4];
        unsigned char* row = &raw[(size_t(img.w) * 3 + 1) * from];
        for (int y = from; y < to; ++y) {
            *row++ = 0;  // each row starts with its filter: none
            for (int x = 0; x < img.w; ++x, in += 4, row += 3) row[0] = in[0], row[1] = in[1], row[2] = in[2];
        }
    });
    put_chunk(out, "IHDR", header);
    put_pixels(out, raw);
    put_chunk(out, "IEND", {});
    return out;
}

}  // namespace png
