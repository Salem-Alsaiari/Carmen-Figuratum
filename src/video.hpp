// Turns a video into a text video. FFmpeg, a separate program, opens and saves the files;
// the frames travel to and from it as plain pixels.
#pragma once
#include <cstdio>
#include <deque>
#include <filesystem>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

#include "contour.hpp"

// A running program that we read from ("r") or write to ("w").
struct Pipe {
    FILE* file = nullptr;

    Pipe(const std::string& command, const char* mode) {
#ifdef _WIN32
        // The same as _popen, but that only has room for 1 KB at a time, which makes reading a video much slower
        const bool reading = mode[0] == 'r';
        SECURITY_ATTRIBUTES shared{sizeof shared, nullptr, TRUE};
        HANDLE from, to;
        check(CreatePipe(&from, &to, &shared, 1 << 20), "can't start FFmpeg");
        const HANDLE ours = reading ? from : to, theirs = reading ? to : from;
        SetHandleInformation(ours, HANDLE_FLAG_INHERIT, 0);  // or the other program would never see the end
        STARTUPINFOA start{};
        start.cb = sizeof start;
        start.dwFlags = STARTF_USESTDHANDLES;
        start.hStdInput = reading ? GetStdHandle(STD_INPUT_HANDLE) : theirs;
        start.hStdOutput = reading ? theirs : GetStdHandle(STD_OUTPUT_HANDLE);
        start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION started{};
        std::string line = "cmd /s /c \"" + command + '"';
        const bool works = CreateProcessA(nullptr, &line[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &started);
        CloseHandle(theirs);
        if (!works) CloseHandle(ours);
        check(works, "can't start FFmpeg");
        CloseHandle(started.hThread);
        program = started.hProcess;
        file = _fdopen(_open_osfhandle(intptr_t(ours), _O_BINARY), reading ? "rb" : "wb");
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
        std::fclose(f);
        DWORD result = 1;
        WaitForSingleObject(program, INFINITE);
        GetExitCodeProcess(program, &result);
        CloseHandle(program);
        return result == 0;
#else
        return pclose(f) == 0;
#endif
    }

private:
#ifdef _WIN32
    HANDLE program;
#endif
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

// How long FFmpeg works on saving the video. The slowest ones make much smaller files.
inline const std::vector<std::string> speeds = {"veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow"};

// Returns how many frames it made. The speed must be one of the speeds above.
inline int make_video(const std::string& input, const std::string& output, int cols, const std::string& words, bool white, bool contour, bool variety,
                      const std::string& speed = speeds[0]) {
    std::error_code missing;
    check(!std::filesystem::equivalent(input, output, missing), "the new video can't replace the original");
    const std::string rate = frame_rate(input);
    Pipe in = open_frames(input, rate);
    Image frame, next;
    check(read_frame(in.file, frame), "the video has no frames");

    using Tracer = std::shared_ptr<ContourTracer>;
    std::shared_future<Tracer> newest;  // the last frame's contours
    shapes(), picture_inks();  // made before the threads need them
    std::mutex lock;
    std::vector<Bytes> spare;  // memory of finished frames, because getting new memory is slow
    const auto recycle = [&](Bytes& pixels) {
        const std::lock_guard<std::mutex> hold(lock);
        spare.push_back(std::move(pixels));
    };
    const auto memory = [&] {
        const std::lock_guard<std::mutex> hold(lock);
        if (spare.empty()) return Bytes();
        Bytes pixels = std::move(spare.back());
        spare.pop_back();
        return pixels;
    };
    // Starts drawing a frame. Several are drawn at the same time, but the lines have to be traced in order.
    const auto draw = [&] {
        std::promise<Tracer> traced;
        std::shared_future<Tracer> before = newest;
        if (contour) newest = traced.get_future().share();
        return std::async(std::launch::async, [=, &recycle, &memory, img = std::move(frame), traced = std::move(traced), before = std::move(before)]() mutable {
            sharing_cores() = true;
            // Stretching each frame's contrast separately would make the video flicker
            if (!contour) {
                const Art art = make_art(img, cols, 1.5, words, white, variety, picture_inks(), false);
                recycle(img.rgba);
                return draw_picture(art, 300, memory());
            }
            const Tracer tracer = std::make_shared<ContourTracer>(img, cols);
            recycle(img.rgba);
            const ContourTracer* last = before.valid() ? before.get().get() : nullptr;
            sharing_cores() = false;  // every later frame waits for this part, so it gets help
            tracer->trace(words.empty() && variety, last);
            sharing_cores() = true;
            const ContourArt art = make_contour_art(*tracer, words, white, variety, picture_inks(), false);
            traced.set_value(tracer);
            return draw_picture(art, 1800, memory());
        });
    };
    const size_t frame_size = frame.rgba.size();
    Image text = draw().get();
    // MP4 needs an even size, so this can cut off one row or column of pixels.
    // The sound comes from the original video, if it has any.
    Pipe out("ffmpeg -v error -y -f rawvideo -pixel_format rgba -video_size " + std::to_string(text.w) + 'x' +
             std::to_string(text.h) + " -framerate " + rate + " -i - -i " + quoted(input) +
             " -map 0:v -map 1:a:0? -vf crop=trunc(iw/2)*2:trunc(ih/2)*2:0:0,scale=out_color_matrix=bt709:out_range=tv"
             " -c:v libx264 -preset " + speed + " -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709"
             " -c:a aac -movflags +faststart " + quoted(output), "w");
    const auto save = [&out](const Image& img) { return std::fwrite(img.rgba.data(), 1, img.rgba.size(), out.file) == img.rgba.size(); };
    bool saved = save(text), more = read_frame(in.file, frame);
    int count = 1;
    // Enough frames at once to keep every core busy, but not more than about 1 GB of them
    const size_t most = std::max<size_t>(1, std::min<size_t>(std::thread::hardware_concurrency(), 1000000000 / (frame_size + text.rgba.size())));
    std::deque<std::shared_future<bool>> saving;  // each one waits for the one before, so the frames stay in order
    while (saved && (more || !saving.empty())) {
        if (more) {
            next.rgba = memory();
            auto reading = std::async(std::launch::async, [&] { return read_frame(in.file, next); });
            saving.push_back(std::async(std::launch::async, [&, drawing = draw(), before = saving.empty() ? std::shared_future<bool>() : saving.back()]() mutable {
                const std::shared_future<bool> last = std::move(before);  // let go of it when done, or every frame would keep the one before
                Image img = drawing.get();
                const bool good = (!last.valid() || last.get()) && save(img);
                recycle(img.rgba);
                return good;
            }).share());
            more = reading.get();
            std::swap(frame, next);
        }
        if (more && saving.size() < most) continue;
        saved = saving.front().get();
        saving.pop_front();
        if (++count % 30 == 0) std::cerr << "\r" << count << " frames" << std::flush;
    }
    if (count >= 30) std::cerr << '\n';
    check(out.close(), "FFmpeg couldn't save the new video");
    check(in.close(), "FFmpeg couldn't read the whole video");
    return count;
}
