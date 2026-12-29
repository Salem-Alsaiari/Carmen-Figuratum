# Carmen-Figuratum

Turn images and videos into living pictures made of words. Built in C++.

## What it does

- Turns PNG and JPG pictures into ASCII characters or your own words, in colour or plain white.
- Saves the result as a PNG or SVG, or prints it in the terminal.
- Can bend the text along the shapes in a picture or video instead of using straight rows.
- Turns videos into text videos and keeps the sound.

The PNG and JPG readers and the PNG writer are written from scratch, without libraries.

## What you need

- A C++17 compiler, such as g++
- Make. With MSYS2 on Windows, the command is `mingw32-make` instead of `make`.
- [FFmpeg](https://ffmpeg.org), only for videos. On Windows: `winget install Gyan.FFmpeg`, then open a new terminal.

So far it has only been tested on Windows.

## How to use it

```sh
make run IMAGE="photo.jpg"
make run IMAGE="photo.jpg" WORDS="carmen figuratum" COLS=100
make run IMAGE="photo.jpg" WORDS="carmen figuratum" CONTOUR=yes
make run IMAGE="photo.jpg" OUT=svg
make run VIDEO="clip.mp4"
make run VIDEO="clip.mp4" CONTOUR=yes
```

This builds the program, saves the result as `build/picture.png` (or `.svg` or `.mp4`) and opens it. Each run replaces the last result of the same kind.

| Option | What it does | If you leave it out |
|---|---|---|
| `IMAGE` | The picture to use | The Great Wave |
| `VIDEO` | The video to use instead of a picture | |
| `OUT` | `png`, `svg` or `terminal`, for pictures | `png` |
| `COLS` | How many characters wide, from 1 to 1000 | 300, 200 for pictures with contours, 150 for videos, or what fits in the terminal |
| `WORDS` | The words to draw with | ASCII characters |
| `COLOR` | `no` makes plain white ASCII | In colour |
| `CONTOUR` | `yes` makes the text follow the shapes in the picture, with smaller letters where there's more detail. Doesn't work in the terminal. | Straight rows |
| `VARIETY` | For ASCII: `yes` mixes many characters for more detail, `no` uses one for each brightness for a cleaner look | `no` with `CONTOUR=yes`, otherwise `yes` |

More columns show more detail, and fewer columns make the words easier to read.

## Limits

- Words can only use English letters, numbers and symbols for now.
- CMYK JPGs don't work, and some phone photos may come out sideways.

## Tests

```sh
make test
```

This needs internet the first time, to download [stb_image](https://github.com/nothings/stb), which the picture readers are checked against. The video test is skipped if FFmpeg isn't installed.

## License

[PolyForm Noncommercial 1.0.0](LICENSE): you can use, change and share it, but not commercially. The pictures in `tests/images` have their own licenses.
