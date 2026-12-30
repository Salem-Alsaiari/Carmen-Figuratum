// Makes the text follow the shapes in the picture: finds which way the edges run everywhere, draws evenly
// spaced curves along them, and puts the words or ASCII on those curves.
#pragma once
#include <cmath>

#include "draw.hpp"

// Distances are in the same units as the other drawings: a letter is 6 wide and a line is 9 tall.
struct ContourArt {
    int w, h;
    std::vector<Letter> letters;
};

struct Line {
    struct Slot { double start, size; };  // room for one letter, starting this many points along the line

    std::vector<Point> points;  // 1 apart
    std::vector<Slot> slots;
    bool has_text = false;
    int first = 0;  // which character of the repeated text goes in the first slot
};

using Plane = std::vector<float>;

// Blurs with a moving average, three times, which is close to a proper soft blur.
inline Plane blur(Plane p, int w, int h, int radius) {
    const int size = 2 * radius + 1;
    Plane old;
    std::vector<double> sums(w);
    for (int i = 0; i < 3; ++i) {
        old.resize(size_t(w) + size + 1);
        for (int y = 0; y < h; ++y) {
            float* row = &p[size_t(y) * w];
            // The edges are repeated outwards so every average has enough numbers
            std::fill(old.begin(), old.begin() + radius, row[0]);
            std::copy(row, row + w, old.begin() + radius);
            std::fill(old.begin() + radius + w, old.end(), row[w - 1]);
            double sum = 0;
            for (int x = 0; x < size; ++x) sum += old[x];
            for (int x = 0; x < w; ++x) {
                row[x] = float(sum / size);
                sum += old[x + size] - old[x];
            }
        }
        // Down the columns, a whole row at a time because memory is fastest in order
        old = p;
        const auto row = [&](int y) { return &old[size_t(std::max(0, std::min(h - 1, y))) * w]; };
        std::fill(sums.begin(), sums.end(), 0);
        for (int y = -radius; y <= radius; ++y)
            for (int x = 0; x < w; ++x) sums[x] += row(y)[x];
        for (int y = 0; y < h; ++y) {
            const float *in = row(y + radius + 1), *out = row(y - radius);
            float* to = &p[size_t(y) * w];
            for (int x = 0; x < w; ++x) {
                to[x] = float(sums[x] / size);
                sums[x] += in[x] - out[x];
            }
        }
    }
    return p;
}

class ContourTracer {
public:
    ContourTracer(const Image& img, int cols, bool single_letters, const ContourTracer* before = nullptr) : ContourTracer(img, cols) {
        trace(single_letters, before);
    }

    // Only finds the edges. trace has to come after it. For videos they're apart because several frames can do this part at once.
    ContourTracer(const Image& img, int cols)
        : grid(sample(img.rgba.data(), img.w, img.h, cols * 2, fitting_rows(img.w, img.h, cols * 2, 1))), w(grid.cols), h(grid.rows),
          near_w(w * size / box + 1), newest(size_t(near_w) * (h * size / box + 1), -1) {
        Plane light(size_t(w) * h);
        for (size_t i = 0; i < light.size(); ++i) light[i] = float(brightness(grid.cells[i]));
        light = blur(light, w, h, 1);
        // The slope of the brightness points across an edge. Its products can be averaged
        // without opposite slopes, like the two sides of a line, cancelling out.
        xx.resize(light.size()), xy = yy = xx;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const auto at = [&](int u, int v) {
                    return light[size_t(std::max(0, std::min(h - 1, v))) * w + std::max(0, std::min(w - 1, u))];
                };
                const float dx = at(x + 1, y) - at(x - 1, y), dy = at(x, y + 1) - at(x, y - 1);
                const size_t i = size_t(y) * w + x;
                xx[i] = dx * dx, xy[i] = dx * dy, yy[i] = dy * dy;
            }
        }
        // Small letters where there's a lot to see, big ones where it's calm
        scales.resize(light.size());
        double usual = 0;
        for (size_t i = 0; i < scales.size(); ++i) usual += scales[i] = std::sqrt(xx[i] + yy[i]);
        usual = usual / double(scales.size()) + 0.5;
        scales = blur(scales, w, h, 4);
        for (float& v : scales) v = float(biggest - (biggest - smallest) * v / (v + usual));
        scales = blur(scales, w, h, 3);
        // Close edges count most. Smooth areas have none, so there the wider blurs decide.
        Plane* const planes[] = {&xx, &xy, &yy};
        in_parallel(3, [&](int from, int to) {
            for (int which = from; which < to; ++which) {
                Plane& p = *planes[which];
                const Plane a = blur(p, w, h, 2), b = blur(p, w, h, 8), c = blur(p, w, h, 30);
                for (size_t i = 0; i < a.size(); ++i) p[i] = a[i] + b[i] / 5 + c[i] / 25;
            }
        });
        for (float& v : yy) v += 0.5f;  // with no edges at all, lines are level
    }

    // Draws the lines. single_letters puts lone letters in the gaps that are too small for a line.
    // For a video, before is the previous frame: lines that still fit stay where they are, so the text doesn't jump around.
    void trace(bool single_letters, const ContourTracer* before = nullptr) {
        if (before && !new_scene(*before)) {
            // Follow changes gradually, so noise in the video doesn't move the lines
            const auto ease = [](Plane& now, const Plane& old) {
                for (size_t i = 0; i < now.size(); ++i) now[i] = old[i] * 0.7f + now[i] * 0.3f;
            };
            ease(xx, before->xx), ease(xy, before->xy), ease(yy, before->yy), ease(scales, before->scales);
            nearby.reserve(before->nearby.size() * 5 / 4);
            keep_lines(*before, single_letters ? 1 : 4);
        }
        add_lines(single_letters);
    }

    std::vector<Line> lines;

    Cell color(Point p) const {
        return grid.cells[cell(p)];
    }
    // How big letters are here
    double scale(Point p) const {
        return scales[cell(p)];
    }
    // Which cell of the grid this is in, or the closest one
    size_t cell(Point p) const {
        const int x = std::max(0, std::min(w - 1, int(p.x / size))), y = std::max(0, std::min(h - 1, int(p.y / size)));
        return size_t(y) * w + x;
    }
    int width() const { return w * size; }
    int height() const { return h * size; }

private:
    static constexpr int size = 3;  // of one grid cell
    static constexpr int gap = 9;   // between lines of normal-sized letters
    static constexpr double smallest = 0.5, biggest = 1.4;  // letters

    Grid grid;
    int w, h, near_w;
    // Points on finished lines. Those in the same box x box square are chained together, starting from the newest one.
    static constexpr int box = 6;
    struct Near { Point p; int line, next; };
    std::vector<Near> nearby;
    std::vector<int> newest;
    int shortest = 4 * 6;  // lines with room for fewer than 4 letters are left out
    Plane xx, xy, yy, scales;
    size_t filled = 0;
    std::vector<std::vector<Point>> beside;  // where there's room next to each line from the previous frame

    void add_lines(bool single_letters) {
        // Start on the strongest edges so the words hug them, then fill outwards from those lines
        struct Seed {
            float edge;
            int cell;
            bool operator<(const Seed& s) const { return edge != s.edge ? edge > s.edge : cell < s.cell; }
        };
        const auto middle = [&](const Seed& s) { return Point{(s.cell % w + 0.5) * size, (s.cell / w + 0.5) * size}; };
        std::vector<Seed> seeds(xx.size());
        for (size_t i = 0; i < seeds.size(); ++i) seeds[i] = {xx[i] + yy[i], int(i)};
        const auto strongest = seeds.begin() + seeds.size() / 20;  // the strongest 20th comes before this one
        std::nth_element(seeds.begin(), strongest, seeds.end());
        const Seed limit = *strongest;
        if (!lines.empty()) {  // most spots already have a line from the previous frame, and sorting them would be a waste
            in_parallel(int(seeds.size()), [&](int from, int to) {
                for (int i = from; i < to; ++i)
                    if (no_room(middle(seeds[i]))) seeds[i].cell = -1;
            });
            seeds.erase(std::remove_if(seeds.begin(), seeds.end(), [](const Seed& s) { return s.cell < 0; }), seeds.end());
            // The same for the spots next to those lines, where fill would look
            beside.resize(lines.size());
            in_parallel(int(lines.size()), [&](int from, int to) {
                for (int i = from; i < to; ++i)
                    for (const Point& p : neighbors(lines[i]))
                        if (inside(p) && !no_room(p)) beside[i].push_back(p);
            });
        }
        std::sort(seeds.begin(), seeds.end());
        bool filled_strongest = false;
        for (const Seed& s : seeds) {
            if (!filled_strongest && !(s < limit)) fill(), filled_strongest = true;
            add_line(middle(s));
        }
        fill();
        if (single_letters) {
            shortest = 6;
            for (const Seed& s : seeds) add_line(middle(s));
        }
    }

    // In a new scene most of the picture changes at once.
    bool new_scene(const ContourTracer& before) const {
        if (before.w != w || before.h != h) return true;
        double change = 0;
        for (size_t i = 0; i < grid.cells.size(); ++i) change += std::abs(brightness(grid.cells[i]) - brightness(before.grid.cells[i]));
        return change / double(grid.cells.size()) > 40;
    }

    // How badly a direction goes against the edges here: 0 is along them and 1 is straight across a clear edge.
    double mismatch(Point p, Point d) const {
        const size_t i = cell(p);
        const double across = d.x * d.x * xx[i] + 2 * d.x * d.y * xy[i] + d.y * d.y * yy[i], total = xx[i] + yy[i];
        return (across - (total - std::hypot(xx[i] - yy[i], 2 * xy[i])) / 2) / total;
    }

    // Keeps the parts of the old lines that still follow the picture, and makes them longer where there's room now.
    void keep_lines(const ContourTracer& before, size_t fewest) {
        std::vector<std::vector<char>> fits(before.lines.size());  // for every letter on every old line
        in_parallel(int(fits.size()), [&](int from, int to) {
            for (int i = from; i < to; ++i) {
                const Line& old = before.lines[i];
                for (const Line::Slot& s : old.slots) {
                    const Point a = old.points[size_t(s.start)], b = old.points[size_t(s.start + 3 * s.size)];
                    const double length = std::hypot(b.x - a.x, b.y - a.y), bigger = s.size / scale(b);
                    fits[i].push_back(bigger > 0.7 && bigger < 1.4 && mismatch(b, {(b.x - a.x) / length, (b.y - a.y) / length}) < 0.1);
                }
            }
        });
        for (size_t n = 0; n < fits.size(); ++n) {
            const Line& old = before.lines[n];
            for (size_t i = 0, end; i < old.slots.size(); i = end + 1) {
                for (end = i; end < old.slots.size() && fits[n][end];) ++end;
                if (end == i || end - i < fewest) continue;
                const size_t from = size_t(old.slots[i].start);
                const size_t to = std::min(old.points.size(), size_t(old.slots[end - 1].start + 6 * old.slots[end - 1].size) + 1);
                Line line{{old.points.begin() + from, old.points.begin() + to}, {old.slots.begin() + i, old.slots.begin() + end}, true, old.first + int(i)};
                for (Line::Slot& s : line.slots) s.start -= double(from);
                remember(line.points, int(lines.size()));
                lines.push_back(line);
            }
        }
        for (int i = 0; i < int(lines.size()); ++i) {
            Line& line = lines[i];
            const auto toward = [&](Point a, Point b) {  // the direction of the edges at b, for a line that goes from a to b
                const Point d = direction(b);
                return d.x * (b.x - a.x) + d.y * (b.y - a.y) < 0 ? Point{-d.x, -d.y} : d;
            };
            const size_t n = line.points.size();
            const std::vector<Point> right = walk(line.points[n - 1], 1, toward(line.points[n - 2], line.points[n - 1]), i);
            std::vector<Point> left = walk(line.points[0], -1, toward(line.points[0], line.points[1]), i);
            remember(right, i), remember(left, i);
            line.points.insert(line.points.end(), right.begin(), right.end());
            add_slots(line);
            std::reverse(left.begin(), left.end());
            line.points.insert(line.points.begin(), left.begin(), left.end());
            for (Line::Slot& s : line.slots) s.start += double(left.size());
            std::vector<Line::Slot> more;
            for (double start = line.slots[0].start; start >= 1;) {
                const double size = scale(line.points[size_t(start) - 1]);
                start -= 6 * size;
                if (start >= 0) more.push_back({start, size});
            }
            line.slots.insert(line.slots.begin(), more.rbegin(), more.rend());
            line.first -= int(more.size());
        }
    }

    // Fills the rest of the line with room for letters.
    void add_slots(Line& line) const {
        for (double start = line.slots.empty() ? 0 : line.slots.back().start + 6 * line.slots.back().size; start < line.points.size();) {
            const double size = scale(line.points[size_t(start)]);
            if (start + 6 * size > line.points.size()) break;
            line.slots.push_back({start, size});
            start += 6 * size;
        }
    }

    void remember(const std::vector<Point>& points, int line) {
        for (const Point& p : points) {
            int& first = newest[size_t(int(p.y) / box) * near_w + int(p.x) / box];
            nearby.push_back({p, line, first});
            first = int(nearby.size()) - 1;
        }
    }

    bool inside(Point p) const { return p.x >= 0 && p.y >= 0 && p.x < width() && p.y < height(); }

    // Ignores the points of the line that's being made longer.
    bool crowded(Point p, double distance, int own = -1) const {
        const auto found = [&](int x, int y) {
            for (int i = newest[size_t(y) * near_w + x]; i >= 0; i = nearby[i].next) {
                const Near& q = nearby[i];
                if ((p.x - q.p.x) * (p.x - q.p.x) + (p.y - q.p.y) * (p.y - q.p.y) < distance * distance && q.line != own) return true;
            }
            return false;
        };
        // Most spots that are taken have a line in their own box, so looking there first saves the rest
        if (inside(p) && found(int(p.x) / box, int(p.y) / box)) return true;
        const int near_h = int(newest.size()) / near_w;
        const int left = std::max(0, int(p.x - distance) / box), right = std::min(near_w - 1, int(p.x + distance) / box);
        const int top = std::max(0, int(p.y - distance) / box), bottom = std::min(near_h - 1, int(p.y + distance) / box);
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x)
                if (found(x, y)) return true;
        return false;
    }

    // Which way the edges run here, always pointing right
    Point direction(Point p) const {
        const double gx = std::max(0.0, std::min(w - 1.0, p.x / size - 0.5)), gy = std::max(0.0, std::min(h - 1.0, p.y / size - 0.5));
        const int x = int(gx), y = int(gy), x1 = std::min(w - 1, x + 1), y1 = std::min(h - 1, y + 1);
        const auto mix = [&](const Plane& v) {
            const double top = v[size_t(y) * w + x] * (x + 1 - gx) + v[size_t(y) * w + x1] * (gx - x);
            const double bottom = v[size_t(y1) * w + x] * (x + 1 - gx) + v[size_t(y1) * w + x1] * (gx - x);
            return top * (y + 1 - gy) + bottom * (gy - y);
        };
        // The direction has half the angle of (a, b). This gets it without the slow sin, cos and atan2.
        const double a = mix(xx) - mix(yy), b = 2 * mix(xy), length = std::sqrt(a * a + b * b);
        if (length == 0) return {0, 1};
        if (a > 0) {
            const double down = std::sqrt((1 + a / length) / 2), right = b / length / (2 * down);
            return right > 0 ? Point{right, -down} : Point{-right, down};
        }
        const double right = std::sqrt((1 - a / length) / 2);
        return {right, -b / length / (2 * right)};
    }

    // Walks from a point until it leaves the picture, meets another line, turns sharply or would turn upside down.
    std::vector<Point> walk(Point p, int sign, Point last, int own = -1) const {
        std::vector<Point> out;
        for (;;) {
            p = {p.x + sign * last.x, p.y + sign * last.y};
            if (!inside(p) || crowded(p, 7.2 * scale(p), own)) return out;
            Point d = direction(p);
            double same = d.x * last.x + d.y * last.y;
            if (same < 0) d = {-d.x, -d.y}, same = -same;
            if (same < 1 - 0.02 / (scale(p) * scale(p)) || d.x < -0.2) return out;
            out.push_back(p);
            last = d;
        }
    }

    bool no_room(Point seed) const { return crowded(seed, gap * 0.9 * scale(seed)); }

    void add_line(Point seed) {
        if (!inside(seed) || no_room(seed)) return;
        std::vector<Point> line = walk(seed, -1, direction(seed));
        std::reverse(line.begin(), line.end());
        line.push_back(seed);
        const std::vector<Point> right = walk(seed, 1, direction(seed));
        line.insert(line.end(), right.begin(), right.end());
        if (line.size() < shortest * scale(seed)) return;
        remember(line, int(lines.size()));
        lines.push_back({line, {}, false, 0});
        add_slots(lines.back());
    }

    // Spots one gap above and below a line
    std::vector<Point> neighbors(const Line& line) const {
        std::vector<Point> out;
        for (size_t i = 0; i < line.points.size(); i += 6) {
            const Point p = line.points[i], d = direction(p);
            const double away = gap * scale(p);
            out.push_back({p.x - d.y * away, p.y + d.x * away});
            out.push_back({p.x + d.y * away, p.y - d.x * away});
        }
        return out;
    }

    // Adds lines next to the ones we have, until nothing fits.
    void fill() {
        for (; filled < lines.size(); ++filled)
            for (const Point& p : filled < beside.size() ? beside[filled] : neighbors(lines[filled])) add_line(p);
    }
};

// Uses ASCII if there are no words. stretch raises the contrast, like for straight ASCII.
inline ContourArt make_contour_art(ContourTracer& tracer, const std::string& words, bool white, bool variety, const Inks& inks, bool stretch = true) {
    ContourArt art{tracer.width(), tracer.height(), {}};
    const std::string text = words + ' ';
    const int length = int(text.size());
    int next = 0;
    for (Line& line : tracer.lines) {
        if (!line.has_text) {  // start each new line with a whole word
            while (next % length && text[next % length - 1] != ' ') ++next;
            line.first = next;
            next += int(line.slots.size());
            line.has_text = true;
        }
        line.first = (line.first % length + length) % length;  // it goes below 0 when a line grows at its start
        for (size_t i = 0; i < line.slots.size(); ++i) {
            const auto [start, size] = line.slots[i];
            const Point a = line.points[size_t(start)], b = line.points[std::min(line.points.size() - 1, size_t(start + 6 * size))], p = line.points[size_t(start + 3 * size)];
            art.letters.push_back({p.x, p.y, std::atan2(b.y - a.y, b.x - a.x), text[(line.first + i) % length], tracer.color(p), size});
        }
    }
    check(!art.letters.empty(), "there's no room for the text, use more columns");
    if (words.empty()) {
        // Picks characters and colours the same way as straight ASCII, as if the letters were one long row
        const int n = int(art.letters.size());
        Grid row{n, 1, {}}, fine{n * 2, 3, std::vector<Cell>(size_t(n) * zones)};
        for (int i = 0; i < n; ++i) {
            const Letter& l = art.letters[i];
            row.cells.push_back(l.color);
            row.spots.push_back(tracer.cell({l.x, l.y}));
            for (int z = 0; z < zones; ++z) {
                const double x = (z % 2 ? 1.5 : -1.5) * l.size, y = (z / 2 - 1) * 3 * l.size, c = std::cos(l.angle), s = std::sin(l.angle);
                fine.cells[size_t(z / 2) * n * 2 + i * 2 + z % 2] = tracer.color({l.x + x * c - y * s, l.y + x * s + y * c});
            }
        }
        const Art ascii = make_art(row, fine, "", white, variety, inks, stretch);
        for (size_t i = 0; i < art.letters.size(); ++i) {
            art.letters[i].ch = ascii.text[i];
            art.letters[i].color = ascii.colors[i];
        }
    }
    return art;
}

inline ContourArt make_contour_art(const Image& img, int cols, const std::string& words, bool white, bool variety, const Inks& inks) {
    ContourTracer tracer(img, cols, words.empty() && variety);  // words and plain ASCII look best as long, clear lines
    return make_contour_art(tracer, words, white, variety, inks);
}

inline Image draw_picture(const ContourArt& art, double least_width = 2700, Bytes memory = {}) {
    return draw_letters(art.w, art.h, std::max(2.0, least_width / art.w), art.letters, std::move(memory));
}

inline std::string draw_svg(const ContourArt& art) {
    std::string out = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 " + std::to_string(art.w) + ' ' + std::to_string(art.h) + "'>\n"
                      "<style>text{font:bold 10px 'Courier New',monospace;text-anchor:middle}</style>\n"
                      "<clipPath id='edge'><rect width='" + std::to_string(art.w) + "' height='" + std::to_string(art.h) + "'/></clipPath>\n"
                      "<rect width='100%' height='100%'/>\n<g clip-path='url(#edge)'>\n";  // cuts letters off at the edges
    for (const Letter& l : art.letters) {
        if (l.ch == ' ') continue;
        char place[128];
        std::snprintf(place, sizeof place, "<text y='3' transform='translate(%.1f %.1f)rotate(%.1f)scale(%.2f)' fill='rgb(", l.x, l.y, l.angle * 57.29578, l.size);
        out += place + rgb(l.color, ',') + ")'>" + (l.ch == '<' ? "&lt;" : l.ch == '&' ? "&amp;" : std::string(1, l.ch)) + "</text>\n";
    }
    return out + "</g></svg>\n";
}
