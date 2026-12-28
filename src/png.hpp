// PNG reader: unpack the zlib data (RFC 1950 and 1951), undo the row filters, convert to RGBA.
#pragma once
#include <cstdlib>
#include <string>

#include "image.hpp"

namespace png {

// How zlib writes the length and distance of a repeat: a starting value plus some extra bits
static const int len_base[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const int len_extra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const int dist_base[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const int dist_extra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// Reads bits starting from the lowest bit of each byte.
struct Bits {
    const Bytes& data;
    size_t pos;
    int buf = 0, left = 0;

    int bit() {
        if (left == 0) {
            buf = byte_at(data, pos++);
            left = 8;
        }
        const int b = buf & 1;
        buf >>= 1;
        --left;
        return b;
    }
    int bits(int n) {
        int v = 0;
        for (int i = 0; i < n; ++i) v |= bit() << i;
        return v;
    }
};

inline Huffman make_huffman(const int* lengths, int n) {
    Huffman h;
    for (int len = 1; len <= 15; ++len)
        for (int i = 0; i < n; ++i)
            if (lengths[i] == len) {
                ++h.count[len];
                h.symbols.push_back(i);
            }
    h.check_valid();
    return h;
}

inline Bytes inflate(const Bytes& data, size_t expected) {
    static const int order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    const int header = be16(data, 0);
    check((header >> 8 & 15) == 8 && header % 31 == 0 && !(header & 32), "bad zlib header");
    Bits in{data, 2};
    Bytes out;
    out.reserve(expected);

    for (bool last = false; !last;) {
        last = in.bit();
        const int type = in.bits(2);
        check(type != 3, "bad zlib block");
        if (type == 0) {  // stored without compression
            in.left = 0;
            const int n = in.bits(16);
            check(in.bits(16) == (n ^ 0xFFFF), "bad zlib block");
            check(out.size() + n <= expected, "too much pixel data");
            for (int i = 0; i < n; ++i) out.push_back(byte_at(data, in.pos++));
            continue;
        }

        int lengths[320] = {};
        int nlit = 288, ndist = 30;
        if (type == 1) {  // fixed codes
            for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (int i = 0; i < 30; ++i) lengths[288 + i] = 5;
        } else {  // the block starts with its own codes, which are Huffman coded too
            nlit = in.bits(5) + 257;
            ndist = in.bits(5) + 1;
            const int ncode = in.bits(4) + 4;
            int code_lengths[19] = {};
            for (int i = 0; i < ncode; ++i) code_lengths[order[i]] = in.bits(3);
            const Huffman codes = make_huffman(code_lengths, 19);
            for (int i = 0; i < nlit + ndist;) {
                const int sym = codes.decode(in);
                if (sym < 16) {
                    lengths[i++] = sym;
                    continue;
                }
                check(sym != 16 || i > 0, "bad code lengths");
                const int value = sym == 16 ? lengths[i - 1] : 0;
                const int repeat = sym == 16 ? 3 + in.bits(2) : sym == 17 ? 3 + in.bits(3) : 11 + in.bits(7);
                check(i + repeat <= nlit + ndist, "bad code lengths");
                for (int j = 0; j < repeat; ++j) lengths[i++] = value;
            }
        }
        const Huffman lit = make_huffman(lengths, nlit), dist = make_huffman(lengths + nlit, ndist);

        for (int sym; (sym = lit.decode(in)) != 256;) {
            if (sym < 256) {
                check(out.size() < expected, "too much pixel data");
                out.push_back(sym);
                continue;
            }
            sym -= 257;
            check(sym < 29, "bad length code");
            const int len = len_base[sym] + in.bits(len_extra[sym]);
            const int d = dist.decode(in);
            check(d < 30, "bad distance code");
            const size_t back = dist_base[d] + in.bits(dist_extra[d]);
            check(back <= out.size(), "bad distance");
            check(out.size() + len <= expected, "too much pixel data");
            for (int i = 0; i < len; ++i) out.push_back(out[out.size() - back]);  // copy earlier output
        }
    }
    check(out.size() == expected, "not enough pixel data");

    unsigned a = 1, b = 0;
    for (const unsigned char c : out) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    check(be32(data, in.pos) == (b << 16 | a), "the pixel data is damaged");
    return out;
}

inline Image decode(const Bytes& d) {
    check(d.size() > 33 && std::string(d.begin() + 12, d.begin() + 16) == "IHDR", "bad PNG header");
    const unsigned w = be32(d, 16), h = be32(d, 20);
    check_size(w, h);
    const int depth = d[24], type = d[25], interlace = d[28];
    const bool palette = type == 3;
    check(type == 0 || type == 2 || type == 3 || type == 4 || type == 6, "unknown PNG colour type");
    check(depth == 8 || (depth == 16 && !palette) || ((depth == 1 || depth == 2 || depth == 4) && (type == 0 || palette)),
          "unknown PNG bit depth");
    check(interlace < 2, "unknown PNG interlacing");
    const int channels = type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 1;

    // A PNG is a list of chunks: length, name, data, checksum
    Bytes packed, colours, clear;
    for (size_t pos = 8;;) {
        const size_t len = be32(d, pos);
        check(pos + 12 <= d.size() && len <= d.size() - pos - 12, "the file ends too early");
        const auto begin = d.begin() + pos + 8, end = begin + len;
        const std::string name(d.begin() + pos + 4, begin);
        if (name == "IDAT") packed.insert(packed.end(), begin, end);
        if (name == "PLTE") colours.assign(begin, end);
        if (name == "tRNS") clear.assign(begin, end);
        if (name == "IEND") break;
        pos += len + 12;
    }
    // Greyscale and RGB pictures can name one colour that is see-through
    const bool has_key = (type == 0 && clear.size() >= 2) || (type == 2 && clear.size() >= 6);

    // Interlaced pictures are stored as 7 smaller ones, each skipping different pixels
    struct Pass { int x0, y0, dx, dy; };
    static const Pass adam7[] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    static const Pass whole[] = {{0, 0, 1, 1}};
    const Pass* passes = interlace ? adam7 : whole;
    const int npasses = interlace ? 7 : 1;
    const auto pass_w = [&](const Pass& p) { return size_t(w - p.x0 + p.dx - 1) / p.dx; };
    const auto pass_h = [&](const Pass& p) { return size_t(h - p.y0 + p.dy - 1) / p.dy; };
    const auto row_bytes = [&](const Pass& p) { return (pass_w(p) * channels * depth + 7) / 8; };

    size_t expected = 0;
    for (int i = 0; i < npasses; ++i)
        if (pass_w(passes[i])) expected += pass_h(passes[i]) * (1 + row_bytes(passes[i]));
    Bytes raw = inflate(packed, expected);

    Image img{int(w), int(h), Bytes(size_t(w) * h * 4)};
    const size_t step = std::max(1, channels * depth / 8);  // distance to the same byte one pixel to the left
    size_t pos = 0;
    for (int i = 0; i < npasses; ++i) {
        const Pass& p = passes[i];
        const size_t pw = pass_w(p), n = row_bytes(p);
        if (!pw) continue;
        for (size_t y = 0; y < pass_h(p); ++y, pos += n + 1) {
            // Each row stores differences from its neighbours; add them back
            const int filter = raw[pos];
            check(filter < 5, "bad PNG filter");
            const size_t row = pos + 1;
            for (size_t x = 0; x < n; ++x) {
                const int left = x >= step ? raw[row + x - step] : 0;
                const int up = y ? raw[row + x - n - 1] : 0;
                const int corner = y && x >= step ? raw[row + x - n - 1 - step] : 0;
                int guess = 0;
                if (filter == 1) guess = left;
                if (filter == 2) guess = up;
                if (filter == 3) guess = (left + up) / 2;
                if (filter == 4) {  // Paeth: whichever neighbour is closest to left + up - corner
                    const int a = std::abs(up - corner), b = std::abs(left - corner), c = std::abs(left + up - 2 * corner);
                    guess = a <= b && a <= c ? left : b <= c ? up : corner;
                }
                raw[row + x] += guess;
            }

            for (size_t x = 0; x < pw; ++x) {
                const auto value = [&](int channel) {
                    const size_t k = x * channels + channel;
                    if (depth == 8) return int(raw[row + k]);
                    if (depth == 16) return raw[row + 2 * k] << 8 | raw[row + 2 * k + 1];
                    return raw[row + k * depth / 8] >> (8 - depth - k * depth % 8) & ((1 << depth) - 1);
                };
                const auto to8 = [&](int v) { return depth == 16 ? v >> 8 : v * 255 / ((1 << depth) - 1); };
                unsigned char* out = &img.rgba[4 * ((p.y0 + y * p.dy) * w + p.x0 + x * p.dx)];
                if (palette) {
                    const size_t c = value(0);
                    check(3 * c + 2 < colours.size(), "colour missing from the palette");
                    for (int j = 0; j < 3; ++j) out[j] = colours[3 * c + j];
                    out[3] = c < clear.size() ? clear[c] : 255;
                    continue;
                }
                const bool rgb = channels >= 3;
                for (int j = 0; j < 3; ++j) out[j] = to8(value(rgb ? j : 0));
                out[3] = channels % 2 == 0 ? to8(value(channels - 1)) : 255;
                if (has_key) {
                    bool match = true;
                    for (int j = 0; j < channels; ++j) match = match && value(j) == be16(clear, 2 * j);
                    if (match) out[3] = 0;
                }
            }
        }
    }
    return img;
}

}  // namespace png
