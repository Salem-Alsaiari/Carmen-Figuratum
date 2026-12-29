// Turns a video into a text video. FFmpeg, a separate program, opens and saves the files;
// the frames travel to and from it as plain pixels.
#pragma once
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>

#include "contour.hpp"

// A running program that we read from ("r") or write to ("w").
struct Pipe {
    FILE* file;

    Pipe(const std::string& command, const char* mode) {
#ifdef _WIN32
        file = _popen(command.c_str(), mode[0] == 'r' ? "rb" : "wb");
#else
        file = popen(command.c_str(), mode);
#endif
        check(file, "can't start FFmpeg");
    }
    Pipe(const Pipe&) = delete;
    ~Pipe() { close(); }
    bool close() {  // true if the program finished without errors
        if (!file) return true;
        FILE* f = file;
        file = nullptr;
#ifdef _WIN32
        return _pclose(f) == 0;
#else
        return pclose(f) == 0;
#endif
    }
};

// Quotes a file name for the command line. "file:" stops FFmpeg reading names as options or web addresses.
inline std::string quoted(const std::string& path) {
#ifdef _WIN32
    check(path.find_first_of("\"%") == std::string::npos, "video names can't contain % or \"");
    return "\"file:" + path + '"';
#else
    std::string out = "'file:";
    for (const char ch : path) out += ch == '\'' ? std::string("'\\''") : std::string(1, ch);
    return out + "'";
#endif
}

// Frames per second as a fraction, like 30000/1001.
inline std::string frame_rate(const std::string& path) {
    Pipe probe("ffprobe -v error -select_streams V:0 -show_entries stream=avg_frame_rate -of csv=p=0 " + quoted(path), "r");
    char line[64] = "";
    int top = 0, bottom = 0;
    const bool found = std::fgets(line, sizeof line, probe.file) && std::sscanf(line, "%d/%d", &top, &bottom) == 2;
    check(found && top > 0 && bottom > 0, "FFmpeg can't find a video in it, or FFmpeg isn't installed");
    return std::to_string(top) + '/' + std::to_string(bottom);
}

inline Pipe open_frames(const std::string& path, const std::string& rate) {
    return Pipe("ffmpeg -nostdin -v error -i " + quoted(path) + " -map 0:V:0 -vf fps=" + rate +
                " -c:v pam -pix_fmt rgba -f image2pipe -", "r");
}

// Reads the next frame, a PAM picture: a few lines of text with the size, then the pixels. False at the end.
inline bool read_frame(FILE* in, Image& img) {
    char line[128];
    img.w = img.h = 0;
    if (!std::fgets(line, sizeof line, in)) return false;
    while (std::string(line) != "ENDHDR\n") {
        std::sscanf(line, "WIDTH %d", &img.w);
        std::sscanf(line, "HEIGHT %d", &img.h);
        check(std::fgets(line, sizeof line, in), "the video ends too early");
    }
    check(img.w > 0 && img.h > 0, "the video has no size");
    check_size(img.w, img.h);
    img.rgba.resize(size_t(img.w) * img.h * 4);
    check(std::fread(img.rgba.data(), 1, img.rgba.size(), in) == img.rgba.size(), "the video ends too early");
    return true;
}

// Returns how many frames it made.
inline int make_video(const std::string& input, const std::string& output, int cols, const std::string& words, bool white, bool contour, bool variety) {
    std::error_code missing;
    check(!std::filesystem::equivalent(input, output, missing), "the new video can't replace the original");
    const std::string rate = frame_rate(input);
    Pipe in = open_frames(input, rate);
    Image frame;
    check(read_frame(in.file, frame), "the video has no frames");

    std::unique_ptr<ContourTracer> tracer;
    const auto draw = [&] {
        // Stretching each frame's contrast separately would make the video flicker
        if (contour) {
            tracer = std::make_unique<ContourTracer>(frame, cols, words.empty() && variety, tracer.get());
            return draw_picture(make_contour_art(*tracer, words, white, variety, picture_inks(), false), 1800);
        }
        return draw_picture(make_art(frame, cols, 1.5, words, white, variety, picture_inks(), false), 300);
    };
    Image text = draw();
    // MP4 needs an even size, so this can cut off one row or column of pixels.
    // The sound comes from the original video, if it has any.
    Pipe out("ffmpeg -v error -y -f rawvideo -pixel_format rgba -video_size " + std::to_string(text.w) + 'x' +
             std::to_string(text.h) + " -framerate " + rate + " -i - -i " + quoted(input) +
             " -map 0:v -map 1:a:0? -vf crop=trunc(iw/2)*2:trunc(ih/2)*2:0:0,scale=out_color_matrix=bt709:out_range=tv"
             " -c:v libx264 -preset veryfast -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709"
             " -c:a aac -movflags +faststart " + quoted(output), "w");
    int count = 0;
    for (bool more = true; more; more = read_frame(in.file, frame)) {
        if (count) text = draw();
        if (std::fwrite(text.rgba.data(), 1, text.rgba.size(), out.file) != text.rgba.size()) break;
        if (++count % 30 == 0) std::cerr << "\r" << count << " frames" << std::flush;
    }
    if (count >= 30) std::cerr << '\n';
    check(out.close(), "FFmpeg couldn't save the new video");
    check(in.close(), "FFmpeg couldn't read the whole video");
    return count;
}
