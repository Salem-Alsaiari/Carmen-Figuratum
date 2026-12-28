#undef NDEBUG
#include <cassert>
#include <cstdlib>

#include "../src/decode.hpp"
#include "../src/draw.hpp"
#include "../src/png_write.hpp"

int main() {
    // Black, white, and white but fully transparent
    const unsigned char px[] = {0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    assert(ascii_text(sample(px, 3, 1, 3, 1.5), font_ramp) == " M ");
    // More columns than pixels must not read outside the picture
    assert(ascii_text(sample(px, 2, 1, 8, 1.5), font_ramp) == "    MMMM    MMMM");
    // A very tall, thin picture must be refused, not fill the memory
    bool refused = false;
    try {
        sample(px, 1, 100000000, 300, 1.5);
    } catch (const std::exception&) {
        refused = true;
    }
    assert(refused);

    // Coloured ASCII: the character carries the brightness, the colour is turned up to full
    const unsigned char reds[] = {0, 0, 0, 255, 100, 50, 0, 255, 200, 100, 0, 255};
    const Grid red_grid = sample(reds, 3, 1, 3, 1.5);
    const Art red = make_art(red_grid, "", false, font_ramp);
    assert(red.text == " lM" && rgb(red.colors[1], ',') == "255,127,0" && rgb(red.colors[2], ',') == "255,127,0");
    assert(rgb(make_art(red_grid, "", true, font_ramp).colors[1], ',') == "255,255,255");

    // Words repeat, keep the picture's colour, and can't break the SVG
    const Art words = make_art(red_grid, "<", false, font_ramp);
    assert(words.text == "< <");
    assert(draw_svg(words).find("<tspan fill='rgb(200,100,0)'>&lt;</tspan></text>") != std::string::npos);
    assert(draw_terminal(words).find("\x1b[38;2;200;100;0m<\x1b[0m\n") != std::string::npos);

    // Step number i of the picture's ramp has about i dots of ink
    for (int i = 0; i < int(picture_ramp.size()); ++i) {
        int dots = 0;
        for (const int column : letters[picture_ramp[i] - 32])
            for (int bit = 0; bit < 7; ++bit) dots += column >> bit & 1;
        assert(std::abs(dots - i) <= 1);
    }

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
