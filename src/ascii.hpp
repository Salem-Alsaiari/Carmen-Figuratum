// Turns pixels into coloured characters. draw.hpp turns those into a file.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "image.hpp"

struct Cell { int r, g, b; };

struct Grid {
    int cols, rows;
    std::vector<Cell> cells;
};

inline int brightness(const Cell& c) { return (299 * c.r + 587 * c.g + 114 * c.b) / 1000; }

// Averages the picture (4 bytes per pixel: RGBA) down to one colour per character.
// line_height says how many letter widths tall a line is.
inline Grid sample(const unsigned char* rgba, int w, int h, int cols, double line_height) {
    const double tall = cols * double(h) / w / line_height;
    check(tall * cols < 1800000, "the result would be too big, use fewer columns");
    const int rows = std::max(1, int(tall));
    Grid grid{cols, rows, {}};
    for (int row = 0; row < rows; ++row) {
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
            grid.cells.push_back({int(r / n), int(g / n), int(b / n)});
        }
    }
    return grid;
}

struct Art {
    int cols, rows;
    std::string text;  // one character per cell, no line breaks
    std::vector<Cell> colors;
};

// Bright spots get characters with more ink, dark spots less. The ramp lists them from least to most.
// stretch raises the contrast so every picture uses the whole ramp.
inline std::string ascii_text(const Grid& grid, const std::string& ramp, bool stretch = true) {
    int lo = stretch ? 255 : 0, hi = stretch ? 0 : 255;
    for (const Cell& c : grid.cells) {
        lo = std::min(lo, brightness(c));
        hi = std::max(hi, brightness(c));
    }
    std::string out;
    for (const Cell& c : grid.cells) out += ramp[(brightness(c) - lo) * (ramp.size() - 1) / std::max(1, hi - lo)];
    return out;
}

// Repeats the words across the picture, or uses ASCII if there are none.
inline Art make_art(const Grid& grid, const std::string& words, bool white, const std::string& ramp, bool stretch = true) {
    Art art{grid.cols, grid.rows, "", grid.cells};
    if (!words.empty()) {
        const std::string repeated = words + ' ';
        for (size_t i = 0; i < grid.cells.size(); ++i) art.text += repeated[i % repeated.size()];
    } else if (white) {
        art.text = ascii_text(grid, ramp, stretch);
        art.colors.assign(grid.cells.size(), {255, 255, 255});
    } else {
        // The character shows how bright a spot is, so its colour is turned up to full.
        // Otherwise dark spots would be darkened twice.
        Grid light = grid;
        for (size_t i = 0; i < grid.cells.size(); ++i) {
            const Cell& c = grid.cells[i];
            const int top = std::max({c.r, c.g, c.b});
            light.cells[i] = {top, top, top};
            if (top > 0) art.colors[i] = {c.r * 255 / top, c.g * 255 / top, c.b * 255 / top};
        }
        art.text = ascii_text(light, ramp, stretch);
    }
    return art;
}
