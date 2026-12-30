#undef NDEBUG
#include <cassert>
#include <cstdlib>

#include "../src/decode.hpp"
#include "../src/draw.hpp"
#include "../src/png_write.hpp"

int main() {
    // Splitting work does every row once, and passes errors on
    for (int rows = 0; rows < 2000; ++rows) {
        std::vector<int> times(rows);
        in_parallel(rows, [&](int from, int to) {
            for (int i = from; i < to; ++i) ++times[i];
        });
        for (const int n : times) assert(n == 1);
        bool failed = false;
        try {
            in_parallel(rows, [&](int from, int to) { check(rows / 2 < from || rows / 2 >= to, "this part fails"); });
        } catch (const std::exception&) {
            failed = true;
        }
        assert(failed == (rows > 0));
    }

    // Black, white, and white but fully transparent
    const Image px{3, 1, {0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 0}};
    const std::string text = make_art(px, 3, 1.5, "", true, true, font_inks()).text;
    assert(text[0] == ' ' && (text[1] == 'W' || text[1] == 'M') && text[2] == ' ');
    // More columns than pixels must not read outside the picture
    assert(make_art(px, 9, 1.5, "", true, true, font_inks()).text.size() == 18);
    // A very tall, thin picture must be refused, not fill the memory
    bool refused = false;
    try {
        fitting_rows(1, 100000000, 300, 1.5);
    } catch (const std::exception&) {
        refused = true;
    }
    assert(refused);

    // Coloured ASCII: the character carries most of the brightness, so dark colours are turned up
    const Image reds{3, 1, {0, 0, 0, 255, 100, 50, 0, 255, 200, 100, 0, 255}};
    const Art red = make_art(reds, 3, 1.5, "", false, true, font_inks());
    assert(red.text[0] == ' ' && rgb(red.colors[1], ',') == "191,95,0" && rgb(red.colors[2], ',') == "232,116,0");
    assert(rgb(make_art(reds, 3, 1.5, "", true, true, font_inks()).colors[1], ',') == "255,255,255");

    // Without variety each brightness has its own character
    assert(make_art(reds, 3, 1.5, "", false, false, font_inks()).text == " lM");
    assert(make_art(reds, 3, 1.5, "", false, false, picture_inks()).text == " =#");

    // Every character has an ink step, and gets picked for about the right brightness
    for (const Inks* inks : {&picture_inks(), &font_inks()}) {
        int count = 0;
        for (const std::string& step : inks->steps) count += int(step.size());
        assert(inks->steps.size() == 21 && inks->plain.size() == 21 && count == 95);
        for (int level = 0; level <= 20; ++level) {
            for (size_t spot = 0; spot < 100; ++spot) {
                double noise[zones];
                for (double& v : noise) v = std::rand() % 256;
                const char ch = pick(*inks, level, noise, spot);
                int ink = 0;
                while (inks->steps[ink].find(ch) == std::string::npos) ++ink;
                assert(std::abs(ink - level) <= 1);
            }
        }
    }
    // The shape follows the picture: light along the bottom, the left side, or a slope
    double bottom[] = {0, 0, 0, 0, 200, 200}, slope[] = {0, 200, 100, 100, 200, 0};
    assert(pick(picture_inks(), 5, bottom, 0) == '_' && pick(picture_inks(), 5, slope, 0) == '/');

    // Words repeat, keep the picture's colour, and can't break the SVG
    const Art words = make_art(reds, 3, 1.5, "<", false, true, font_inks());
    assert(words.text == "< <");
    assert(draw_svg(words).find("<tspan fill='rgb(200,100,0)'>&lt;</tspan></text>") != std::string::npos);
    assert(draw_terminal(words).find("\x1b[38;2;200;100;0m<\x1b[0m\n") != std::string::npos);

    // Our reader must get back exactly what our writer saved
    Image noise{101, 67, {}};
    std::srand(1);
    for (int i = 0; i < 101 * 67 * 4; ++i) noise.rgba.push_back(i % 4 == 3 ? 255 : std::rand() >> 3);
    for (const Image& img : {draw_picture(red), draw_picture(Art{400, 1, std::string(400, '#'), std::vector<Cell>(400)}), noise}) {
        const Bytes saved = png::encode(img);
        const Image back = decode_image(saved);
        assert(back.w == img.w && back.h == img.h && back.rgba == img.rgba);
        // The reader skips checksums, but every PNG's last one is the same known number
        assert(be32(saved, saved.size() - 4) == 0xAE426082);
    }
}
