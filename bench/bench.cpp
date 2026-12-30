// Times each step and whole runs of the program. The Makefile builds this twice, with the old code and the new code.
// Usage: bench <carmen program> <folder for results> <video> [folder with the old results to compare with]
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <sstream>

#include "contour.hpp"
#include "decode.hpp"
#include "png_write.hpp"
#include "video.hpp"

Bytes read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(file)), {});
}

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    std::string carmen = argv[1];
#ifdef _WIN32
    std::replace(carmen.begin(), carmen.end(), '/', '\\');  // Windows only starts programs written this way
#endif
    const std::string folder = argv[2], video = argv[3], old_folder = argc > 4 ? argv[4] : "";
    const std::string picture = "tests/images/Tsunami_by_hokusai_19th_century.jpg";
    std::map<std::string, double> old;
    std::ifstream old_times(old_folder + "/times.txt");
    for (std::string line; std::getline(old_times, line);) old[line.substr(line.find(' ') + 1)] = std::stod(line);
    std::ofstream times(folder + "/times.txt");
    bool same = true;

    // Runs it a few times and keeps the middle time
    const auto time = [&](const std::string& name, int runs, const auto& work) {
        std::vector<double> took;
        for (int i = 0; i < runs; ++i) {
            const auto start = std::chrono::steady_clock::now();
            work();
            took.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
        std::sort(took.begin(), took.end());
        const double ms = took[runs / 2];
        times << ms << ' ' << name << '\n';
        if (old_folder.empty()) return;
        std::cout << std::left << std::setw(34) << name << std::right << std::fixed << std::setprecision(1) << std::setw(9) << old[name]
                  << " ms" << std::setw(9) << ms << " ms" << std::setw(7) << old[name] / ms << "x" << std::endl;
    };
    // Runs the whole program. Its result must look exactly the same as the old one's.
    const auto run = [&](const std::string& name, const std::string& input, const std::string& output, const std::string& options) {
        std::string command = carmen + " \"" + input + "\" \"" + folder + '/' + output + "\" " + options + " > " + folder + "/log.txt 2>&1";
        time(name, 3, [&] { check(std::system(command.c_str()) == 0, "carmen failed"); });
        if (old_folder.empty()) return;
        Bytes ours = read_file(folder + '/' + output), theirs = read_file(old_folder + '/' + output);
        // The new version packs PNGs in parts, so the files differ and only the pixels have to match
        if (output.find(".png") != std::string::npos) ours = decode_image(ours).rgba, theirs = decode_image(theirs).rgba;
        if (ours != theirs) {
            same = false;
            std::cout << "  DIFFERENT RESULT\n";
        }
    };

    try {
        if (!old_folder.empty()) std::cout << std::left << std::setw(34) << "" << std::right << std::setw(12) << "old" << std::setw(12) << "new" << '\n';
        const Inks& inks = picture_inks();
        shapes();
        const Bytes file = read_file(picture);
        const Image img = decode_image(file);
        const Image drawn = draw_picture(make_art(img, 300, 1.5, "", false, true, inks));
        time("step: open JPG", 5, [&] { decode_image(file); });
        time("step: save PNG", 5, [&] { png::encode(drawn); });
        const Art art = make_art(img, 150, 1.5, "", false, true, inks);
        time("step: pick letters", 15, [&] { make_art(img, 150, 1.5, "", false, true, inks); });
        time("step: draw straight letters", 15, [&] { draw_picture(art, 300); });
        ContourTracer first(img, 150, false);
        time("step: trace contours, first frame", 15, [&] { ContourTracer(img, 150, false); });
        time("step: trace contours, next frame", 15, [&] { ContourTracer(img, 150, false, &first); });
        const ContourArt curved = make_contour_art(first, "", false, false, inks);
        time("step: draw contour letters", 15, [&] { draw_picture(curved, 1800); });

        run("picture", picture, "straight.png", "");
        run("picture, contours", picture, "contour.png", "\"\" \"\" contour");
        if (!std::ifstream(video)) {
            std::cout << "Skipped videos: can't find " << video << '\n';
        } else {
            run("video", video, "straight.mp4", "");
            run("video, contours", video, "contour.mp4", "\"\" \"\" contour");
            run("video, contours and words", video, "words.mp4", "\"\" \"carmen figuratum\" contour");
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    if (!old_folder.empty()) std::cout << (same ? "All results are exactly the same as before.\n" : "Some results are DIFFERENT.\n");
    return same ? 0 : 1;
}
