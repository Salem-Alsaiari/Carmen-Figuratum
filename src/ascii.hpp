// Turns pixels into coloured characters. draw.hpp turns those into a file.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "image.hpp"
#include "letters.hpp"
#include "parallel.hpp"

struct Cell { int r, g, b; };

struct Grid {
    int cols, rows;
    std::vector<Cell> cells;
    std::vector<size_t> spots = {};  // where each cell is in the picture, if that's not its place in the list
};

inline int brightness(const Cell& c) { return (299 * c.r + 587 * c.g + 114 * c.b) / 1000; }

// Averages the picture (4 bytes per pixel: RGBA) down to one colour per cell.
inline Grid sample(const unsigned char* rgba, int w, int h, int cols, int rows) {
    Grid grid{cols, rows, std::vector<Cell>(size_t(cols) * rows)};
    in_parallel(rows, [&](int from, int to) {
        for (int row = from; row < to; ++row) {
            for (int col = 0; col < cols; ++col) {
                const int x0 = int((long long)col * w / cols), x1 = std::max(x0 + 1, int((long long)(col + 1) * w / cols));
                const int y0 = int((long long)row * h / rows), y1 = std::max(y0 + 1, int((long long)(row + 1) * h / rows));
                long long r = 0, g = 0, b = 0;
                for (int y = y0; y < y1; ++y) {
                    for (int x = x0; x < x1; ++x) {
                        const unsigned char* p = rgba + 4 * ((long long)y * w + x);
                        r += p[0] * p[3];  // transparent pixels fade to the black background
                        g += p[1] * p[3];
                        b += p[2] * p[3];
                    }
                }
                const long long n = 255LL * (x1 - x0) * (y1 - y0);
                grid.cells[size_t(row) * cols + col] = {int(r / n), int(g / n), int(b / n)};
            }
        }
    });
    return grid;
}

// How many rows keep the picture's shape. line_height says how many letter widths tall a line is.
inline int fitting_rows(int w, int h, int cols, double line_height) {
    const double tall = cols * double(h) / w / line_height;
    check(tall * cols < 1800000, "the result would be too big, use fewer columns");
    return std::max(1, int(tall));
}

struct Art {
    int cols, rows;
    std::string text;  // one character per cell, no line breaks
    std::vector<Cell> colors;
};

// Each character's cell is split into 2 x 3 zones, to compare the letter's shape with the picture under it.
constexpr int zones = 6;

// Makes the zones average 0, so only their differences count, and returns how strong those are.
inline double center(double* v) {
    double mean = 0, size = 0;
    for (int i = 0; i < zones; ++i) mean += v[i] / zones;
    for (int i = 0; i < zones; ++i) v[i] -= mean, size += v[i] * v[i];
    return std::sqrt(size);
}

// Picks a character with about the right ink whose shape matches best. spot is where it goes in the picture.
inline char pick(const Inks& inks, int level, double* light, size_t spot) {
    if (level == 0) return ' ';
    static const std::vector<std::vector<double>> shapes = [] {
        std::vector<std::vector<double>> out;
        for (const auto& letter : letters) {
            std::vector<double> v(zones);
            for (int x = 0; x < 5; ++x)
                for (int y = 0; y < 7; ++y) v[(y + 1) / 3 * 2 + x / 3] += letter[x] >> y & 1;
            const double size = center(v.data());
            for (double& zone : v) zone /= std::max(size, 1e-9);
            out.push_back(v);
        }
        return out;
    }();
    // One step more or less ink can't be seen, and gives more shapes to choose from
    std::string choices;
    for (int i = std::max(1, level - 1); i <= std::min(int(inks.steps.size()) - 1, level + 1); ++i) choices += inks.steps[i];
    if (choices.empty()) return ' ';  // no drawn letter has only 1 or 2 dots
    const double contrast = center(light);
    if (contrast < 12) {  // no shape to match, so mix them: the same spot always gets the same one, or videos would flicker
        unsigned mix = unsigned(spot) * 2654435761u;
        mix = (mix ^ mix >> 15) * 2246822519u;
        return choices[(mix ^ mix >> 13) % choices.size()];
    }
    char best = choices[0];
    double best_score = -2;
    for (const char ch : choices) {
        double score = 0;
        for (int i = 0; i < zones; ++i) score += shapes[ch - 32][i] * light[i] / contrast;
        if (score > best_score) best_score = score, best = ch;
    }
    return best;
}

// Bright spots get characters with more ink, dark spots less. With variety, they also match the shapes in fine,
// which has the same picture in zones. Without it, each brightness always gets the same character.
// stretch raises the contrast so every picture uses all the ink steps.
inline std::string ascii_text(const Grid& grid, const Grid& fine, bool variety, const Inks& inks, bool stretch = true) {
    int lo = stretch ? 255 : 0, hi = stretch ? 0 : 255;
    for (const Cell& c : grid.cells) {
        lo = std::min(lo, brightness(c));
        hi = std::max(hi, brightness(c));
    }
    const int range = std::max(1, hi - lo), top = int(inks.plain.size()) - 1;
    std::string out;
    for (size_t i = 0; i < grid.cells.size(); ++i) {
        const int light_steps = (brightness(grid.cells[i]) - lo) * top;
        if (!variety) {
            out += inks.plain[light_steps / range];  // rounding down keeps more of the long dashes in darker areas
            continue;
        }
        const int level = (light_steps + range / 2) / range;
        const size_t corner = i / grid.cols * 3 * fine.cols + i % grid.cols * 2;
        double light[zones];
        for (int z = 0; z < zones; ++z) light[z] = brightness(fine.cells[corner + z / 2 * fine.cols + z % 2]);
        out += pick(inks, level, light, grid.spots.empty() ? i : grid.spots[i]);
    }
    return out;
}

// Repeats the words across the picture, or uses ASCII if there are none.
inline Art make_art(const Grid& grid, const Grid& fine, const std::string& words, bool white, bool variety, const Inks& inks,
                    bool stretch = true) {
    Art art{grid.cols, grid.rows, "", grid.cells};
    if (!words.empty()) {
        const std::string repeated = words + ' ';
        for (size_t i = 0; i < grid.cells.size(); ++i) art.text += repeated[i % repeated.size()];
    } else if (white) {
        art.text = ascii_text(grid, fine, variety, inks, stretch);
        art.colors.assign(grid.cells.size(), {255, 255, 255});
    } else {
        // The character already shows how bright a spot is, so its colour is turned up most of the way to full.
        // Otherwise dark spots would be darkened twice.
        const auto strongest = [](Grid g) {
            for (Cell& c : g.cells) c.r = c.g = c.b = std::max({c.r, c.g, c.b});
            return g;
        };
        art.text = ascii_text(strongest(grid), strongest(fine), variety, inks, stretch);
        for (Cell& c : art.colors) {
            const int top = std::max({c.r, c.g, c.b});
            const int target = 150 + top * 105 / 255;
            if (top > 0) c = {c.r * target / top, c.g * target / top, c.b * target / top};
        }
    }
    return art;
}

inline Art make_art(const Image& img, int cols, double line_height, const std::string& words, bool white, bool variety,
                    const Inks& inks, bool stretch = true) {
    const int rows = fitting_rows(img.w, img.h, cols, line_height);
    const Grid fine = words.empty() && variety ? sample(img.rgba.data(), img.w, img.h, cols * 2, rows * 3) : Grid{};
    return make_art(sample(img.rgba.data(), img.w, img.h, cols, rows), fine, words, white, variety, inks, stretch);
}
