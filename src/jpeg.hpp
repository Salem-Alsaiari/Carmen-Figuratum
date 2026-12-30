// JPG reader (ITU T.81), baseline and progressive. A JPG stores 8x8 blocks of waves instead of pixels:
// read the wave strengths, add the waves up, then convert the colours to RGB.
#pragma once
#include <cmath>
#include <string>

#include "image.hpp"
#include "parallel.hpp"

namespace jpeg {

// Strengths are stored in zigzag order, from smooth waves to fine detail.
static const int zigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                               41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                               30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// Reads bits starting from the highest bit of each byte.
struct Bits {
    const Bytes& data;
    size_t pos;
    unsigned long long buf = 0;
    int left = 0;  // how many bits at the bottom of buf are still unread

    // Reads ahead, but never past the end of the scan.
    void fill() {
        while (left <= 48 && pos < data.size()) {
            // FF 00 means a plain FF byte; FF and anything else is a marker, so the scan ends there
            const bool full = data[pos] == 0xFF;
            if (full && (pos + 1 == data.size() || data[pos + 1] != 0)) return;
            buf = buf << 8 | data[pos];
            left += 8;
            pos += full ? 2 : 1;
        }
    }
    int bit() { return bits(1); }
    int bits(int n) {  // up to 16
        if (left < n) fill();
        check(left >= n, "the picture data ends too early");
        left -= n;
        return int(buf >> left & ((1u << n) - 1));
    }
    // Reads an n-bit number where the lower half of the range means negative values.
    int number(int n) {
        if (n == 0) return 0;
        const int v = bits(n);
        return v < 1 << (n - 1) ? v - (1 << n) + 1 : v;
    }
};

// Looks up short codes in one step instead of going bit by bit.
struct Table : Huffman {
    static constexpr int most = 9;  // bits
    struct { int symbol, length; } fast[1 << most] = {};  // for every way the next bits can look. Longer codes have length 0

    void prepare() {
        int code = 0, index = 0;
        for (int len = 1; len <= most; ++len, code *= 2)
            for (int i = 0; i < count[len]; ++i, ++code, ++index)
                for (int rest = 0; rest < 1 << (most - len); ++rest) fast[(code << (most - len)) + rest] = {symbols[index], len};
    }
    int decode(Bits& in) const {
        if (in.left < 16) in.fill();
        if (in.left >= most) {
            const auto& found = fast[in.buf >> (in.left - most) & ((1 << most) - 1)];
            if (found.length) {
                in.left -= found.length;
                return found.symbol;
            }
        }
        return Huffman::decode(in);
    }
};

struct Component {  // brightness or one of the two colour channels
    int id, h, v, table;
    int across, down;    // blocks stored, rounded up to whole groups
    int width, height;   // blocks that are actually visible
    std::vector<short> coef;
    int quant[64] = {};
    int dc = 0, ac = 0;  // Huffman tables for the current scan
    int last = 0;        // previous block's average, since only differences are stored
};

struct Scan { int start, end, high, low, run; };

inline void read_block(Bits& in, Component& c, short* b, Scan& s, bool progressive, const Table* dc, const Table* ac) {
    if (s.start == 0) {
        if (s.high) {  // a later pass adds one more bit of precision
            if (in.bit()) b[0] |= 1 << s.low;
        } else {
            const int n = dc[c.dc].decode(in);
            check(n < 16, "bad JPG data");
            c.last = short(c.last + in.number(n));
            b[0] = short(c.last * (1 << s.low));
        }
    }
    if (s.end == 0) return;

    const Table& table = ac[c.ac];
    int k = std::max(1, s.start);
    if (s.high == 0) {
        if (s.run) {
            --s.run;
            return;
        }
        while (k <= s.end) {
            const int sym = table.decode(in), zeros = sym >> 4, n = sym & 15;
            if (n == 0 && zeros < 15) {  // the rest of this block is zero, and maybe of the next ones too
                if (progressive) s.run = (1 << zeros) - 1 + in.bits(zeros);
                return;
            }
            k += zeros;
            check(k <= s.end, "bad JPG data");
            b[zigzag[k++]] = short(in.number(n) * (1 << s.low));
        }
        return;
    }

    // Later pass: sharpen the values we have and fill in new small ones between them
    const int one = 1 << s.low;
    const auto refine = [&](short& v) {
        if (in.bit() && !(v & one)) v += v > 0 ? one : -one;
    };
    if (!s.run) {
        for (; k <= s.end; ++k) {
            const int sym = table.decode(in), n = sym & 15;
            int zeros = sym >> 4, value = 0;
            if (n == 0 && zeros < 15) {
                s.run = (1 << zeros) + in.bits(zeros);
                break;
            }
            if (n) {
                check(n == 1, "bad JPG data");
                value = in.bit() ? one : -one;
            }
            for (; k <= s.end; ++k) {
                short& v = b[zigzag[k]];
                if (v) refine(v);
                else if (zeros-- == 0) {
                    v = value;
                    break;
                }
            }
        }
    }
    if (s.run) {
        for (; k <= s.end; ++k)
            if (b[zigzag[k]]) refine(b[zigzag[k]]);
        --s.run;
    }
}

// Adds up the 64 waves of every block to get this channel's pixels.
inline Bytes to_pixels(const Component& c) {
    float wave[8][8];
    for (int x = 0; x < 8; ++x)
        for (int u = 0; u < 8; ++u)
            wave[x][u] = float((u ? 0.5 : std::sqrt(0.125)) * std::cos((2 * x + 1) * u * std::acos(-1.0) / 16));

    const size_t stride = size_t(c.across) * 8;
    Bytes out(stride * c.down * 8);
    in_parallel(c.down, [&](int from, int to) {
        for (int by = from; by < to; ++by) {
            for (int bx = 0; bx < c.across; ++bx) {
                const short* b = &c.coef[(size_t(by) * c.across + bx) * 64];
                float rows[64] = {};
                bool used[8] = {}, flat = true;  // most blocks have no fine detail, so many rows stay 0
                for (int v = 0; v < 8; ++v)
                    for (int u = 0; u < 8; ++u) {
                        const float strength = float(b[v * 8 + u]) * c.quant[v * 8 + u];
                        if (strength == 0) continue;
                        used[v] = true;
                        if (u || v) flat = false;
                        for (int x = 0; x < 8; ++x) rows[v * 8 + x] += strength * wave[x][u];
                    }
                unsigned char* corner = &out[size_t(by) * 8 * stride + bx * 8];
                if (flat) {  // only the average, so every pixel is the same
                    const auto value = (unsigned char)std::clamp(128.5f + rows[0] * wave[0][0], 0.f, 255.f);
                    for (int y = 0; y < 8; ++y) std::fill_n(corner + y * stride, 8, value);
                    continue;
                }
                for (int y = 0; y < 8; ++y) {
                    float sums[8];
                    for (float& sum : sums) sum = 128.5f;
                    for (int v = 0; v < 8; ++v)
                        for (int x = 0; used[v] && x < 8; ++x) sums[x] += rows[v * 8 + x] * wave[y][v];
                    for (int x = 0; x < 8; ++x)
                        corner[y * stride + x] = (unsigned char)std::clamp(sums[x], 0.f, 255.f);
                }
            }
        }
    });
    return out;
}

inline Image decode(const Bytes& d) {
    int quant[4][64] = {};
    Table dc[4], ac[4];
    std::vector<Component> comps;
    int w = 0, h = 0, hmax = 1, vmax = 1, restart = 0, adobe = -1;
    bool progressive = false, scanned = false;

    for (size_t pos = 2;;) {
        // Find the next marker: FF, then a byte that isn't 00 or FF
        while (byte_at(d, pos) != 0xFF || byte_at(d, pos + 1) == 0 || byte_at(d, pos + 1) == 0xFF) ++pos;
        const int marker = d[pos + 1];
        pos += 2;
        if (marker == 0xD9) break;                                       // end of picture
        if ((marker >= 0xD0 && marker <= 0xD8) || marker == 1) continue;  // markers without data
        const size_t end = pos + be16(d, pos);
        check(end >= pos + 2 && end <= d.size(), "the file ends too early");
        pos += 2;

        if (marker == 0xDB) {  // quantisation: how much each wave was rounded
            while (pos < end) {
                const int info = byte_at(d, pos++);
                check((info & 15) < 4, "bad JPG table");
                for (int i = 0; i < 64; ++i) {
                    quant[info & 15][zigzag[i]] = info >> 4 ? be16(d, pos) : byte_at(d, pos);
                    pos += info >> 4 ? 2 : 1;
                }
            }
        } else if (marker == 0xC4) {  // Huffman tables
            while (pos < end) {
                const int info = byte_at(d, pos++);
                check((info & 15) < 4 && info >> 4 < 2, "bad JPG table");
                Table t;
                int total = 0;
                for (int len = 1; len <= 16; ++len) total += t.count[len] = byte_at(d, pos++);
                t.check_valid();
                for (int i = 0; i < total; ++i) t.symbols.push_back(byte_at(d, pos++));
                t.prepare();
                (info >> 4 ? ac : dc)[info & 15] = t;
            }
        } else if (marker == 0xDD) {
            restart = be16(d, pos);
        } else if (marker == 0xEE && end - pos >= 12 && std::string(d.begin() + pos, d.begin() + pos + 5) == "Adobe") {
            adobe = d[pos + 11];
        } else if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC8 && marker != 0xCC) {  // size and channels
            check(marker <= 0xC2, "this rare kind of JPG isn't supported");
            check(comps.empty(), "bad JPG header");
            progressive = marker == 0xC2;
            check(byte_at(d, pos) == 8, "only 8-bit JPGs are supported");
            h = be16(d, pos + 1);
            w = be16(d, pos + 3);
            check_size(w, h);
            const int n = byte_at(d, pos + 5);
            check(n == 1 || n == 3, "only greyscale and RGB JPGs are supported, not CMYK");
            for (int i = 0; i < n; ++i) {
                Component c{};
                c.id = byte_at(d, pos + 6 + 3 * i);
                const int size = byte_at(d, pos + 7 + 3 * i);
                c.h = size >> 4;
                c.v = size & 15;
                c.table = byte_at(d, pos + 8 + 3 * i);
                check(c.h >= 1 && c.h <= 4 && c.v >= 1 && c.v <= 4 && c.table < 4, "bad JPG header");
                hmax = std::max(hmax, c.h);
                vmax = std::max(vmax, c.v);
                comps.push_back(c);
            }
            for (Component& c : comps) {
                c.across = (w + 8 * hmax - 1) / (8 * hmax) * c.h;
                c.down = (h + 8 * vmax - 1) / (8 * vmax) * c.v;
                c.width = ((w * c.h + hmax - 1) / hmax + 7) / 8;
                c.height = ((h * c.v + vmax - 1) / vmax + 7) / 8;
                c.coef.resize(size_t(c.across) * c.down * 64);
            }
        } else if (marker == 0xDA) {  // a scan: the picture data itself
            const int n = byte_at(d, pos++);
            check(n >= 1 && n <= int(comps.size()), "bad JPG scan");
            std::vector<Component*> used;
            for (int i = 0; i < n; ++i, pos += 2) {
                const int id = byte_at(d, pos), tables = byte_at(d, pos + 1);
                const auto c = std::find_if(comps.begin(), comps.end(), [&](const Component& x) { return x.id == id; });
                check(c != comps.end() && tables >> 4 < 4 && (tables & 15) < 4, "bad JPG scan");
                c->dc = tables >> 4;
                c->ac = tables & 15;
                c->last = 0;
                std::copy(quant[c->table], quant[c->table] + 64, c->quant);
                used.push_back(&*c);
            }
            Scan s{0, 63, 0, 0, 0};
            if (progressive) {
                s = {byte_at(d, pos), byte_at(d, pos + 1), byte_at(d, pos + 2) >> 4, byte_at(d, pos + 2) & 15, 0};
                check(s.start <= s.end && s.end < 64 && s.low < 14 && (s.start ? n == 1 : s.end == 0), "bad JPG scan");
            }
            scanned = true;

            Bits in{d, end};
            const bool single = n == 1;  // one channel: just its visible blocks, otherwise groups of all channels
            const int across = single ? used[0]->width : comps[0].across / comps[0].h;
            const int down = single ? used[0]->height : comps[0].down / comps[0].v;
            for (int i = 0, total = across * down; i < total; ++i) {
                if (restart && i && i % restart == 0) {
                    in.left = 0;
                    check(byte_at(d, in.pos) == 0xFF && byte_at(d, in.pos + 1) >> 3 == 0xD0 >> 3, "bad JPG restart");
                    in.pos += 2;
                    s.run = 0;
                    for (Component* c : used) c->last = 0;
                }
                for (Component* c : used) {
                    const int bw = single ? 1 : c->h, bh = single ? 1 : c->v;
                    for (int y = 0; y < bh; ++y)
                        for (int x = 0; x < bw; ++x) {
                            const size_t block = size_t(i / across * bh + y) * c->across + i % across * bw + x;
                            read_block(in, *c, &c->coef[block * 64], s, progressive, dc, ac);
                        }
                }
            }
            pos = in.pos;
            continue;
        }
        pos = end;
    }
    check(scanned, "the JPG has no picture data");

    std::vector<Bytes> planes;
    for (Component& c : comps) {
        planes.push_back(to_pixels(c));
        c.coef = {};  // free it early, big pictures need a lot of memory
    }
    const bool is_rgb = comps.size() == 3 && (adobe == 0 || (adobe < 0 && comps[0].id == 'R' && comps[1].id == 'G' && comps[2].id == 'B'));
    Image img{w, h, Bytes(size_t(w) * h * 4)};
    // Colour channels are often stored at half size, so this is where each column is in every channel
    std::vector<std::vector<int>> columns(comps.size(), std::vector<int>(w));
    for (size_t i = 0; i < comps.size(); ++i)
        for (int x = 0; x < w; ++x) columns[i][x] = x * comps[i].h / hmax;
    in_parallel(h, [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            const unsigned char* rows[3] = {};
            for (size_t i = 0; i < comps.size(); ++i) rows[i] = &planes[i][size_t(y * comps[i].v / vmax) * comps[i].across * 8];
            for (int x = 0; x < w; ++x) {
                float v[3] = {};
                for (size_t i = 0; i < comps.size(); ++i) v[i] = rows[i][columns[i][x]];
                if (comps.size() == 1) v[1] = v[2] = v[0];
                else if (!is_rgb) {
                    const float bright = v[0], cb = v[1] - 128, cr = v[2] - 128;
                    v[0] = bright + 1.402f * cr;
                    v[1] = bright - 0.344136f * cb - 0.714136f * cr;
                    v[2] = bright + 1.772f * cb;
                }
                unsigned char* out = &img.rgba[4 * (size_t(y) * w + x)];
                for (int j = 0; j < 3; ++j) out[j] = (unsigned char)std::clamp(v[j] + 0.5f, 0.f, 255.f);
                out[3] = 255;
            }
        }
    });
    return img;
}

}  // namespace jpeg
