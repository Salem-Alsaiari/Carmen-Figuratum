// Opens a picture of either kind, going by its first bytes because file names can lie.
#pragma once
#include "jpeg.hpp"
#include "png.hpp"

inline Image decode_image(const Bytes& d) {
    static const Bytes png_start = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (d.size() >= 8 && std::equal(png_start.begin(), png_start.end(), d.begin())) return png::decode(d);
    if (d.size() >= 2 && d[0] == 0xFF && d[1] == 0xD8) return jpeg::decode(d);
    throw std::runtime_error("it isn't a PNG or JPG");
}
