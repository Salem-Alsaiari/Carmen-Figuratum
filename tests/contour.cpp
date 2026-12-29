#undef NDEBUG
#include <cassert>
#include <memory>

#include "../src/contour.hpp"

int main() {
    const double pi = 3.14159265;

    // One flat colour: level lines that read normally
    const ContourArt flat = make_contour_art(Image{64, 64, Bytes(64 * 64 * 4, 255)}, 40, "ab", false, false, picture_inks());
    assert(flat.letters.size() > 300);  // 40 letters wide and 26 lines tall, but calm areas get bigger letters
    for (const Letter& l : flat.letters) assert(std::abs(l.angle) < 0.01);
    assert(flat.letters[0].ch == 'a' && flat.letters[1].ch == 'b' && flat.letters[2].ch == ' ' && flat.letters[3].ch == 'a');

    // A white circle on black: letters near its edge must run around it
    Image circle{200, 200, Bytes(200 * 200 * 4, 255)};
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 200; ++x)
            if (std::hypot(x - 99.5, y - 99.5) > 60)
                for (int c = 0; c < 3; ++c) circle.rgba[4 * (y * 200 + x) + c] = 0;
    const ContourArt art = make_contour_art(circle, 100, "words", false, false, picture_inks());
    assert(art.w == 600 && art.h == 600);
    int near_edge = 0, follow = 0;
    for (size_t i = 0; i < art.letters.size(); ++i) {
        const Letter& l = art.letters[i];
        assert(l.x >= 0 && l.y >= 0 && l.x < art.w && l.y < art.h);
        assert(std::abs(l.angle) < pi / 2 + 0.3);  // never upside down
        for (size_t j = 0; j < i; ++j) assert(std::hypot(l.x - art.letters[j].x, l.y - art.letters[j].y) > 3 * std::min(l.size, art.letters[j].size));  // no pile-ups
        const double dx = l.x - 300, dy = l.y - 300, r = std::hypot(dx, dy);
        if (std::abs(r - 180) > 15) continue;
        ++near_edge;
        // Following the edge means being at a right angle to the line from the middle
        follow += std::abs(dx * std::cos(l.angle) + dy * std::sin(l.angle)) / r < 0.2;
    }
    assert(art.letters.size() > 1000 && near_edge > 200 && follow > near_edge * 0.95);

    // Small letters at the edge, big ones in the calm middle
    double edge_size = 9, middle_size = 0;
    for (const Letter& l : art.letters) {
        const double r = std::hypot(l.x - 300, l.y - 300);
        if (std::abs(r - 180) < 10) edge_size = std::min(edge_size, l.size);
        if (r < 60) middle_size = std::max(middle_size, l.size);
    }
    assert(edge_size < 0.8 && middle_size > 1.2);

    // Without words: dense characters inside the white circle, blanks outside
    for (const bool variety : {false, true}) {
        const bool white = variety;
        const ContourArt ascii = make_contour_art(circle, 100, "", white, variety, picture_inks());
        for (const Letter& l : ascii.letters) {
            const double r = std::hypot(l.x - 300, l.y - 300);
            if (r < 170) assert((picture_inks().steps[19] + picture_inks().steps[20]).find(l.ch) != std::string::npos);
            if (r > 190) assert(l.ch == ' ');
        }
    }

    // Variety fills the gaps that a messy picture leaves between the lines
    Image noise{60, 60, Bytes(60 * 60 * 4, 255)};
    for (size_t i = 0; i < noise.rgba.size(); ++i)
        if (i % 4 < 3) noise.rgba[i] = (unsigned char)(i / 4 * 2654435761u >> 24);
    assert(make_contour_art(noise, 100, "", false, true, picture_inks()).letters.size() > make_contour_art(noise, 100, "", false, false, picture_inks()).letters.size());

    // In a video the letters stay in place between frames, but still follow a shape that moves
    const auto disc = [](double middle) {
        Image img{200, 200, Bytes(200 * 200 * 4, 255)};
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 200; ++x)
                if (std::hypot(x - middle, y - 99.5) > 50)
                    for (int c = 0; c < 3; ++c) img.rgba[4 * (y * 200 + x) + c] = 0;
        return img;
    };
    const auto draw = [](ContourTracer& t) { return make_contour_art(t, "two words", false, false, picture_inks(), false).letters; };
    auto tracer = std::make_unique<ContourTracer>(disc(70), 100, false);
    std::vector<Letter> before = draw(*tracer);
    for (int frame = 1; frame <= 40; ++frame) {
        const double middle = 70 + std::min(frame, 30) * 2;  // moves, then waits for the lines to catch up
        tracer = std::make_unique<ContourTracer>(disc(middle), 100, false, tracer.get());
        const std::vector<Letter> now = draw(*tracer);
        size_t same = 0;
        for (const Letter& a : now)
            for (const Letter& b : before) same += std::hypot(a.x - b.x, a.y - b.y) < 0.01 && a.ch == b.ch;
        assert(same > now.size() * 0.8);
        before = now;
    }
    near_edge = follow = 0;
    for (size_t i = 0; i < before.size(); ++i) {
        const Letter& l = before[i];
        for (size_t j = 0; j < i; ++j) assert(std::hypot(l.x - before[j].x, l.y - before[j].y) > 2.5 * std::min(l.size, before[j].size));
        const double dx = l.x - 391.5, dy = l.y - 300, r = std::hypot(dx, dy);
        if (std::abs(r - 150) > 10) continue;
        ++near_edge;
        follow += std::abs(dx * std::cos(l.angle) + dy * std::sin(l.angle)) / r < 0.4;
    }
    assert(before.size() > 1000 && near_edge > 80 && follow > near_edge * 0.9);

    // A new scene starts over
    const Image white{200, 200, Bytes(200 * 200 * 4, 255)};
    ContourTracer after(white, 100, false, tracer.get()), fresh(white, 100, false);
    const std::vector<Letter> a = draw(after), b = draw(fresh);
    assert(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) assert(a[i].x == b[i].x && a[i].y == b[i].y && a[i].ch == b[i].ch);

    // Every letter, straight or turned a quarter, is bright on its dots and dark on the others
    for (char ch = '!'; ch <= '~'; ++ch) {
        const Image one = draw_letters(12, 12, 10, {{6, 6, 0, ch, {255, 255, 255}}});
        const Image turned = draw_letters(12, 12, 10, {{6, 6, pi / 2, ch, {255, 255, 255}}});
        for (int x = 0; x < 5; ++x) {
            for (int y = 0; y < 7; ++y) {
                const bool lit = letters[ch - 32][x] >> y & 1;
                const auto check_dot = [&](const Image& img, int px, int py) {
                    const int value = img.rgba[4 * (size_t(py) * img.w + px)];
                    assert(lit ? value > 250 : value < 128);
                };
                check_dot(one, 60 + (x - 2) * 10, 60 + (y - 3) * 10);
                check_dot(turned, 60 - (y - 3) * 10, 60 + (x - 2) * 10);
            }
        }
    }
    assert(draw_svg(ContourArt{6, 9, {{3, 4.5, pi / 2, '<', {1, 2, 3}}}}).find("translate(3.0 4.5)rotate(90.0)scale(1.00)' fill='rgb(1,2,3)'>&lt;</text>") != std::string::npos);
}
