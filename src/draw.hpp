// Turns coloured characters into a picture, an SVG or terminal text.
#pragma once
#include "ascii.hpp"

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

    double at(double x, double y) const {  // from the middle of the letter
        x = (x + 4) * fine, y = (y + 5) * fine;
        if (x < 0 || y < 0 || x >= w - 1 || y >= h - 1) return 9;
        const int i = int(x), j = int(y);
        const float* d = &distance[size_t(j) * w + i];
        const double u = x - i, v = y - j;
        return (d[0] * (1 - u) + d[1] * u) * (1 - v) + (d[w] * (1 - u) + d[w + 1] * u) * v;
    }
};

inline const std::vector<Shape>& shapes() {
    static const std::vector<Shape> all = [] {
        std::vector<Shape> out(95);
        for (int ch = 0; ch < 95; ++ch) {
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
        return out;
    }();
    return all;
}

// scale is how many pixels one dot gets.
inline Image draw_letters(int width, int height, double scale, const std::vector<Letter>& text) {
    const int w = int(std::lround(width * scale)), h = int(std::lround(height * scale));
    check_size(w, h);
    Image img{w, h, Bytes(size_t(w) * h * 4)};
    for (size_t i = 3; i < img.rgba.size(); i += 4) img.rgba[i] = 255;
    for (const Letter& l : text) {
        if (l.ch == ' ') continue;
        const Shape& shape = shapes()[l.ch - 32];
        const double c = std::cos(l.angle) / l.size, s = std::sin(l.angle) / l.size, sharp = scale * l.size;
        // Half the size of the box around the turned letter
        const double wide = (std::abs(c) * 3.2 + std::abs(s) * 4.2) * l.size * l.size, tall = (std::abs(s) * 3.2 + std::abs(c) * 4.2) * l.size * l.size;
        const int color[] = {l.color.r, l.color.g, l.color.b};
        for (int y = std::max(0, int((l.y - tall) * scale)); y < std::min<double>(h, (l.y + tall) * scale); ++y) {
            for (int x = std::max(0, int((l.x - wide) * scale)); x < std::min<double>(w, (l.x + wide) * scale); ++x) {
                const double dx = (x + 0.5) / scale - l.x, dy = (y + 0.5) / scale - l.y;
                const double cover = std::min(1.0, 0.5 + (0.55 - shape.at(dx * c + dy * s, dy * c - dx * s)) * sharp);
                if (cover <= 0) continue;
                unsigned char* out = &img.rgba[4 * (size_t(y) * w + x)];
                for (int j = 0; j < 3; ++j) out[j] = std::max<int>(out[j], int(out[j] + (color[j] - out[j]) * cover));
            }
        }
    }
    return img;
}

inline Image draw_picture(const Art& art, int least_width = 600) {
    std::vector<Letter> text;
    for (int i = 0; i < int(art.text.size()); ++i)
        text.push_back({i % art.cols * 6 + 2.5, i / art.cols * 9 + 4.5, 0, art.text[i], art.colors[i]});
    // With few columns the letters are made bigger, so the picture isn't tiny.
    // least_width is in letters: 600 means 300 columns get 2 pixels per dot.
    return draw_letters(art.cols * 6, art.rows * 9, std::max(1, least_width / art.cols), text);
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
