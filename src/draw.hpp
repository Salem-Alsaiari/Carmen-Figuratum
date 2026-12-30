// Turns coloured characters into a picture, an SVG or terminal text.
#pragma once
#include "ascii.hpp"

struct Point { double x, y; };

// A letter is 6 wide and a line is 9 tall. Each dot of a drawn letter is 1.
struct Letter {
    double x, y, angle;  // the middle of the letter, and how far it's turned in radians
    char ch;
    Cell color;
    double size = 1;
};

// How far each spot around a letter is from its strokes, which join the dots that touch. Drawing from this keeps
// letters smooth at any size and angle.
struct Shape {
    static constexpr int fine = 8, w = 8 * fine + 1, h = 10 * fine + 1;  // 8 spots per dot, 1.5 dots of room on each side
    std::vector<float> distance;

    // From the middle of the letter. Can return any bigger number when it's further than empty.
    double at(double x, double y, double empty) const {
        x = (x + 4) * fine, y = (y + 5) * fine;
        if (x < 0 || y < 0 || x >= w - 1 || y >= h - 1) return 9;
        const int i = int(x), j = int(y);
        const float* d = &distance[size_t(j) * w + i];
        if (d[0] > empty) return 9;
        const double u = x - i, v = y - j;
        return (d[0] * (1 - u) + d[1] * u) * (1 - v) + (d[w] * (1 - u) + d[w + 1] * u) * v;
    }
};

inline const std::vector<Shape>& shapes() {
    static const std::vector<Shape> all = [] {
        std::vector<Shape> out(95);
        in_parallel(95, [&](int from, int to) {
            for (int ch = from; ch < to; ++ch) {
                const auto lit = [&](int x, int y) { return x >= 0 && x < 5 && y >= 0 && y < 7 && (letters[ch][x] >> y & 1); };
                std::vector<float>& d = out[ch].distance;
                d.assign(size_t(Shape::w) * Shape::h, 9);
                for (int x = 0; x < 5; ++x) {
                    for (int y = 0; y < 7; ++y) {
                        if (!lit(x, y)) continue;
                        // To itself, right, down and both ways diagonally, unless the corner is already joined
                        const int steps[][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}, {-1, 1}};
                        for (const auto& s : steps) {
                            if (!lit(x + s[0], y + s[1])) continue;
                            if (s[0] && s[1] && (lit(x + s[0], y) || lit(x, y + s[1]))) continue;
                            for (int j = 0; j < Shape::h; ++j) {
                                for (int i = 0; i < Shape::w; ++i) {
                                    const double px = double(i) / Shape::fine - 2 - x, py = double(j) / Shape::fine - 2 - y;
                                    const double along = (px * s[0] + py * s[1]) / std::max(1, s[0] * s[0] + s[1] * s[1]);
                                    const double t = std::max(0.0, std::min(1.0, along));
                                    float& best = d[size_t(j) * Shape::w + i];
                                    best = std::min(best, float(std::hypot(px - t * s[0], py - t * s[1])));
                                }
                            }
                        }
                    }
                }
            }
        });
        return out;
    }();
    return all;
}

// An empty black picture. An old picture's pixels can be given as memory to draw in.
inline Image blank(int w, int h, Bytes memory) {
    check_size(w, h);
    memory.assign(size_t(w) * h * 4, 0);
    Image img{w, h, std::move(memory)};
    for (size_t i = 3; i < img.rgba.size(); i += 4) img.rgba[i] = 255;
    return img;
}

// Colours the part of a pixel that a letter covers. Where letters touch, the brighter one stays.
inline void blend(unsigned char* out, const Cell& color, double cover) {
    const int channels[] = {color.r, color.g, color.b};
    for (int j = 0; j < 3; ++j) out[j] = std::max<int>(out[j], int(out[j] + (channels[j] - out[j]) * cover));
}

// scale is how many pixels one dot gets.
inline Image draw_letters(int width, int height, double scale, const std::vector<Letter>& text, Bytes memory = {}) {
    const int w = int(std::lround(width * scale)), h = int(std::lround(height * scale));
    Image img = blank(w, h, std::move(memory));
    const std::vector<Shape>& all = shapes();
    in_parallel(h, [&](int from, int to) {
        std::vector<Point> across;  // how far each column is from the letter's middle, along the letter and down it
        for (const Letter& l : text) {
            // from and to are rows of pixels. No letter reaches further than 6 dots.
            if (l.ch == ' ' || (l.y + 6 * l.size) * scale < from || (l.y - 6 * l.size) * scale > to) continue;
            const Shape& shape = all[l.ch - 32];
            const double c = std::cos(l.angle) / l.size, s = std::sin(l.angle) / l.size, sharp = scale * l.size;
            // Half the size of the box around the turned letter
            const double edge = std::min(0.7, 0.1 + 0.5 / sharp), half_w = 2.5 + edge, half_h = 3.5 + edge;
            const double wide = (std::abs(c) * half_w + std::abs(s) * half_h) * l.size * l.size, tall = (std::abs(s) * half_w + std::abs(c) * half_h) * l.size * l.size;
            const int left = std::max(0, int((l.x - wide) * scale));
            across.clear();
            for (int x = left; x < std::min<double>(w, (l.x + wide) * scale); ++x) {
                const double dx = (x + 0.5) / scale - l.x;
                across.push_back({dx * c, dx * s});
            }
            const double empty = 0.55 + 0.5 / sharp + 0.2;  // no spot of the shape is further than 0.18 from the pixel it's used for
            for (int y = std::max(from, int((l.y - tall) * scale)); y < std::min<double>(to, (l.y + tall) * scale); ++y) {
                const double dy = (y + 0.5) / scale - l.y, dys = dy * s, dyc = dy * c;
                unsigned char* out = img.rgba.data() + 4 * (size_t(y) * w + left);
                for (size_t i = 0; i < across.size(); ++i, out += 4) {
                    const Point& p = across[i];
                    const double cover = std::min(1.0, 0.5 + (0.55 - shape.at(p.x + dys, dyc - p.y, empty)) * sharp);
                    if (cover > 0) blend(out, l.color, cover);
                }
            }
        }
    });
    return img;
}

inline Image draw_picture(const Art& art, int least_width = 600, Bytes memory = {}) {
    // With few columns the letters are made bigger, so the picture isn't tiny.
    // least_width is in letters: 600 means 300 columns get 2 pixels per dot.
    const int scale = std::max(1, least_width / art.cols), w = art.cols * 6 * scale;
    Image img = blank(w, art.rows * 9 * scale, std::move(memory));
    // Every cell looks the same apart from the colour, so each character's pixels are only worked out once
    struct Spot { int x, y; double cover; };
    std::vector<std::vector<Spot>> spots(95);
    for (const char ch : art.text) {
        std::vector<Spot>& all = spots[ch - 32];
        if (ch == ' ' || !all.empty()) continue;
        for (int y = 0; y < 9 * scale; ++y) {
            for (int x = -scale; x < 6 * scale; ++x) {  // letters stick out a little on the left
                const double distance = shapes()[ch - 32].at((x + 0.5) / scale - 2.5, (y + 0.5) / scale - 4.5, 9);
                const double cover = std::min(1.0, 0.5 + (0.55 - distance) * scale);
                if (cover > 0) all.push_back({x, y, cover});
            }
        }
    }
    in_parallel(art.rows, [&](int from, int to) {
        for (int i = from * art.cols; i < to * art.cols; ++i) {
            const int left = i % art.cols * 6 * scale;
            unsigned char* corner = img.rgba.data() + 4 * (size_t(i / art.cols) * 9 * scale * w + left);
            for (const Spot& spot : spots[art.text[i] - 32])
                if (left + spot.x >= 0) blend(corner + 4 * (ptrdiff_t(spot.y) * w + spot.x), art.colors[i], spot.cover);
        }
    });
    return img;
}

inline std::string rgb(const Cell& c, char separator) {
    return std::to_string(c.r) + separator + std::to_string(c.g) + separator + std::to_string(c.b);
}

inline std::string draw_svg(const Art& art) {
    // In Courier New a letter is 0.6 of the font size wide, so size 10 makes letters 6 wide
    const std::string w = std::to_string(art.cols * 6), h = std::to_string(art.rows * 9);
    std::string out = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 " + w + ' ' + h + "'>\n"
                      "<style>text{font:bold 10px 'Courier New',monospace;white-space:pre}</style>\n"
                      "<rect width='100%' height='100%'/>\n";
    for (int row = 0; row < art.rows; ++row) {
        out += "<text y='" + std::to_string(row * 9 + 7) + "' textLength='" + w + "'>";
        for (int col = 0; col < art.cols; ++col) {
            const size_t i = size_t(row) * art.cols + col;
            const char ch = art.text[i];
            out += "<tspan fill='rgb(" + rgb(art.colors[i], ',') + ")'>";
            if (ch == '<') out += "&lt;";
            else if (ch == '&') out += "&amp;";
            else out += ch;
            out += "</tspan>";
        }
        out += "</text>\n";
    }
    return out + "</svg>\n";
}

inline std::string draw_terminal(const Art& art) {
    std::string out;
    for (int row = 0; row < art.rows; ++row) {
        out += "\x1b[48;2;0;0;0m";  // black background
        for (int col = 0; col < art.cols; ++col) {
            const size_t i = size_t(row) * art.cols + col;
            out += "\x1b[38;2;" + rgb(art.colors[i], ';') + 'm' + art.text[i];
        }
        out += "\x1b[0m\n";
    }
    return out;
}
