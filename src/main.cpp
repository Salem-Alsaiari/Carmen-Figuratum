// Usage: carmen <image or video> <output> [columns] [words] [white] [contour] [variety or plain] [speed=veryfast]
// The output is a file ending in .png or .svg, or the word terminal. For a video it ends in .mp4.
// Use "" to skip columns or words. "white" makes plain ASCII without colours.
// "contour" makes the text follow the shapes in the picture.
// "variety" mixes many characters for more detail in ASCII, "plain" uses one for each brightness.
// If neither is given, contours are plain and everything else has variety.
// "speed=" is for videos: veryfast, faster, fast, medium, slow, slower or veryslow.
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "contour.hpp"
#include "decode.hpp"
#include "png_write.hpp"
#include "video.hpp"

// Gets the terminal ready for colours and returns how many letters fit on a line.
int prepare_terminal() {
#ifdef _WIN32
    const HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleMode(console, &mode) && GetConsoleScreenBufferInfo(console, &info)) {
        SetConsoleMode(console, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        return std::max(1, std::min(1000, info.srWindow.Right - info.srWindow.Left));
    }
#endif
    return 80;
}

int main(int argc, char** argv) {
    bool white = false, contour = false, variety = false, plain = false, bad = argc < 3;
    std::string speed = speeds[0];
    for (int i = 5; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "white") white = true;
        else if (option == "contour") contour = true;
        else if (option == "variety") variety = true;
        else if (option == "plain") plain = true;
        else if (option.compare(0, 6, "speed=") == 0) speed = option.substr(6);
        else bad = true;
    }
    if (!variety && !plain) variety = !contour;
    if (bad || (variety && plain)) {
        std::cerr << "Usage: carmen <image or video> <output> [columns] [words] [white] [contour] [variety or plain] [speed=veryfast]\n";
        return 1;
    }
    if (std::find(speeds.begin(), speeds.end(), speed) == speeds.end()) {
        std::cerr << "The speed must be veryfast, faster, fast, medium, slow, slower or veryslow.\n";
        return 1;
    }
    const std::string output = argv[2], type = output.substr(output.size() - std::min<size_t>(4, output.size()));
    const bool terminal = output == "terminal", png = type == ".png", video = type == ".mp4";
    if (!terminal && !png && !video && type != ".svg") {
        std::cerr << "The output must end in .png, .svg or .mp4, or be the word terminal.\n";
        return 1;
    }
    const int fitting = terminal ? prepare_terminal() : video ? 150 : contour ? 200 : 300;
    const int cols = argc > 3 && *argv[3] ? std::atoi(argv[3]) : fitting;
    if (cols < 1 || cols > 1000) {
        std::cerr << "Columns must be a number from 1 to 1000.\n";
        return 1;
    }
    const std::string words = argc > 4 ? argv[4] : "";
    for (const unsigned char ch : words) {
        // shortcut: English letters and symbols only, handle UTF-8 when the web page takes the words
        if (ch < 32 || ch > 126) {
            std::cerr << "Words can only use English letters, numbers and symbols for now.\n";
            return 1;
        }
    }

    if (contour && terminal) {
        std::cerr << "Following the picture's shapes doesn't work in the terminal.\n";
        return 1;
    }

    std::ifstream file(argv[1], std::ios::binary);
    if (!file) {
        std::cerr << "Can't find or open " << argv[1] << '\n';
        return 1;
    }
    try {
        if (video) {
            const int frames = make_video(argv[1], output, cols, words, white, contour, variety, speed);
            std::cout << "Saved " << output << " (" << frames << " frames)\n";
            return 0;
        }
        const Image img = decode_image(Bytes((std::istreambuf_iterator<char>(file)), {}));
        const Inks& inks = png ? picture_inks() : font_inks();
        const auto save = [&](const auto& art) {
            std::ofstream out(output, std::ios::binary);
            if (png) {
                const Bytes data = png::encode(draw_picture(art));
                out.write(reinterpret_cast<const char*>(data.data()), data.size());
            } else {
                out << draw_svg(art);
            }
            out.close();
            if (!out) throw std::runtime_error("can't write " + output);
            std::cout << "Saved " << output;
        };
        if (contour) {
            const ContourArt art = make_contour_art(img, cols, words, white, variety, inks);
            save(art);
            std::cout << " (" << art.letters.size() << " characters)\n";
            return 0;
        }
        // Terminals draw each line about 2 letters tall. Our own pictures use 1.5, which leaves smaller gaps.
        const Art art = make_art(img, cols, terminal ? 2 : 1.5, words, white, variety, inks);
        if (terminal) {
            std::cout << draw_terminal(art);
            return 0;
        }
        save(art);
        std::cout << " (" << art.cols << " x " << art.rows << " characters)\n";
    } catch (const std::exception& e) {
        std::cerr << "Can't use " << argv[1] << ": " << e.what() << '\n';
        return 1;
    }
}
