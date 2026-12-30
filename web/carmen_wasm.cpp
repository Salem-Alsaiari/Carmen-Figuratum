// WebAssembly entry point for the camera page. Built with: make wasm
// carmen_input gives room for a frame, carmen_make turns it into text and carmen_paint draws that text.
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE  // the test builds this file as a normal program
#endif

#include <memory>

#include "../src/contour.hpp"

static Image frame, picture;
static Art art;
static ContourArt contour_art;
static std::unique_ptr<ContourTracer> last;  // the lines from the frame before. None if the art has straight rows.
static std::string problem;

// Runs something and returns what went wrong, or an empty text. It stays valid until the next call.
template <class Work>
static const char* attempt(const Work& work) {
    sharing_cores() = true;  // GitHub Pages can't use threads, so nothing gets split up
    problem.clear();
    try {
        work();
    } catch (const std::exception& e) {
        problem = e.what();
    }
    return problem.c_str();
}

extern "C" {

// Where to put a frame's pixels, 4 bytes each.
EMSCRIPTEN_KEEPALIVE unsigned char* carmen_input(int w, int h) {
    frame.w = w, frame.h = h;
    frame.rgba.resize(size_t(w) * h * 4);
    return frame.rgba.data();
}

EMSCRIPTEN_KEEPALIVE const char* carmen_make(int cols, const char* text, int white, int contour, int variety, double brighter) {
    return attempt([&] {
        const std::string words = text;
        for (const unsigned char ch : words) check(ch >= 32 && ch <= 126, "words can only use English letters, numbers and symbols");
        if (brighter != 1)
            for (size_t i = 0; i < frame.rgba.size(); ++i)
                if (i % 4 != 3) frame.rgba[i] = (unsigned char)std::min(255.0, frame.rgba[i] * brighter);
        if (!contour) {
            last.reset();
            art = make_art(frame, cols, 1.5, words, white, variety, picture_inks(), false);
            return;
        }
        static bool filled_gaps = false;  // the lone letters that fill gaps shouldn't stay when they're turned off
        const bool fill_gaps = words.empty() && variety;
        if (fill_gaps != filled_gaps) last.reset();
        filled_gaps = fill_gaps;
        auto tracer = std::make_unique<ContourTracer>(frame, cols);
        tracer->trace(fill_gaps, last.get());
        contour_art = make_contour_art(*tracer, words, white, variety, picture_inks(), false);
        last = std::move(tracer);
    });
}

// Draws the newest text with about this many pixels, so a photo can be bigger than the live picture.
EMSCRIPTEN_KEEPALIVE const char* carmen_paint(double pixels) {
    return attempt([&] {
        if (last) {
            const double scale = std::sqrt(pixels / (double(contour_art.w) * contour_art.h));
            picture = draw_letters(contour_art.w, contour_art.h, scale, contour_art.letters, std::move(picture.rgba));
        } else {
            const int scale = std::max(1, int(std::sqrt(pixels / (54.0 * art.cols * art.rows))));  // a letter is 6 x 9
            picture = draw_picture(art, scale * art.cols, std::move(picture.rgba));
        }
    });
}

EMSCRIPTEN_KEEPALIVE const unsigned char* carmen_pixels() { return picture.rgba.data(); }
EMSCRIPTEN_KEEPALIVE int carmen_width() { return picture.w; }
EMSCRIPTEN_KEEPALIVE int carmen_height() { return picture.h; }
EMSCRIPTEN_KEEPALIVE int carmen_letters() { return last ? int(contour_art.letters.size()) : art.cols * art.rows; }

}
