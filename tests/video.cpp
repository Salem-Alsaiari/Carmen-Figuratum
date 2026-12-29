#undef NDEBUG
#include <cassert>
#include <cstdlib>

#include "../src/video.hpp"

int main() {
    if (std::system("ffmpeg -version > build/ffmpeg.txt")) {
        std::cout << "SKIPPED: FFmpeg isn't installed\n";
        return 0;
    }
    // One second each of red, green and blue, with a beep. The odd size makes 5 rows, an odd number of pixels tall.
    assert(!std::system("ffmpeg -v error -y -f lavfi -i color=red:s=80x60:r=10:d=1 -f lavfi -i color=lime:s=80x60:r=10:d=1"
                        " -f lavfi -i color=blue:s=80x60:r=10:d=1 -f lavfi -i sine=d=3 -filter_complex \"[0][1][2]concat=n=3\""
                        " -pix_fmt yuv444p -c:v libx264 \"build/test clip.mp4\""));
    assert(make_video("build/test clip.mp4", "build/test text.mp4", 10, "#", false, false, true) == 30);

    // The text video must have the same frames, in the same order, with the same colours
    Pipe in = open_frames("build/test text.mp4", frame_rate("build/test text.mp4"));
    Image img;
    int count = 0;
    for (; read_frame(in.file, img); ++count) {
        assert(img.w == 1800 && img.h == 1350);
        long long sum[3] = {};
        for (size_t i = 0; i < img.rgba.size(); ++i)
            if (i % 4 < 3) sum[i % 4] += img.rgba[i];
        const int expected = count / 10;
        for (int c = 0; c < 3; ++c) assert(c == expected || sum[expected] > 5 * sum[c]);
    }
    assert(count == 30);

    // Text that follows the shapes works too, and its size is made even
    assert(make_video("build/test clip.mp4", "build/test contour.mp4", 7, "#", false, true, false) == 30);
    Pipe contour = open_frames("build/test contour.mp4", frame_rate("build/test contour.mp4"));
    for (count = 0; read_frame(contour.file, img); ++count) assert(img.w % 2 == 0 && img.h % 2 == 0);
    assert(count == 30);

    // The sound must be there too
    Pipe sound("ffprobe -v error -select_streams a -show_entries stream=codec_name -of csv=p=0 \"build/test text.mp4\"", "r");
    char line[16] = "";
    assert(std::fgets(line, sizeof line, sound.file) && std::string(line, 3) == "aac");

    // It must refuse to write over the original
    bool refused = false;
    try {
        make_video("build/test clip.mp4", "build/../build/test clip.mp4", 10, "", false, false, true);
    } catch (const std::exception&) {
        refused = true;
    }
    assert(refused);
}
