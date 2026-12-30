// Checks the camera page's C++ side, built as a normal program.
#undef NDEBUG
#include <cassert>

#include "../web/carmen_wasm.cpp"

int main() {
    const auto fill = [](int w, int h) {
        unsigned char* in = carmen_input(w, h);
        for (int i = 0; i < w * h; ++i) {
            in[4 * i] = in[4 * i + 1] = in[4 * i + 2] = (unsigned char)(i % w * 255 / w);
            in[4 * i + 3] = 255;
        }
    };
    const auto ok = [](const char* error) { return std::string(error).empty(); };
    // Every mix of options, wide and tall, switching between them like someone using the page
    for (int i = 0; i < 64; ++i) {
        const bool tall = i & 32;
        fill(tall ? 90 : 160, tall ? 160 : 90);
        assert(ok(carmen_make(40, i & 1 ? "carmen figuratum" : "", i & 2, i & 4, i & 8, i & 16 ? 2.5 : 1)));
        assert(carmen_letters() > 100);
        for (const double pixels : {200000.0, 2000000.0}) {
            assert(ok(carmen_paint(pixels)));
            const double size = double(carmen_width()) * carmen_height();
            assert(size > pixels * 0.3 && size < pixels * 1.1);
            assert((carmen_width() > carmen_height()) != tall);
            const unsigned char* out = carmen_pixels();
            assert(std::any_of(out, out + size_t(size) * 4, [](unsigned char v) { return v > 0 && v < 255; }));
        }
    }
    // Brighter is brighter, and letters we can't draw are refused
    const auto light = [&](double brighter) {
        fill(160, 90);
        assert(ok(carmen_make(40, "a", 0, 0, 0, brighter)) && ok(carmen_paint(200000)));
        long long sum = 0;
        for (int i = 0; i < carmen_width() * carmen_height() * 4; ++i) sum += carmen_pixels()[i];
        return sum;
    };
    assert(light(2) > light(1));
    assert(!ok(carmen_make(40, "\xc3\xa9", 0, 0, 0, 1)));
}
