# Carmen-Figuratum

Turn images and videos into living pictures made of words. Built in C++.

**[Try it with your camera](https://salem-alsaiari.github.io/Carmen-Figuratum/)**: see yourself as text, live, or open your own pictures and videos, and save the results. It all runs on your device, and nothing is uploaded.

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
| `SPEED` | For videos: `veryfast`, `faster`, `fast`, `medium`, `slow`, `slower` or `veryslow`. Slower ones take longer to save. `slower` and `veryslow` make smaller files. | `veryfast` |

More columns show more detail, and fewer columns make the words easier to read.

## The camera page

The page in `web/` runs the same C++ in the browser, as WebAssembly. GitHub builds and publishes it whenever `main` changes. To try it on your own computer you need [Emscripten](https://emscripten.org):

```sh
make wasm
python -m http.server -d web
```

Then open http://localhost:8000. Cameras only work on `localhost` or with https.

## Limits

- Words can only use English letters, numbers and symbols for now.
- CMYK JPGs don't work, and some phone photos may come out sideways.

## Tests

```sh
make test
```

This needs internet the first time, to download [stb_image](https://github.com/nothings/stb), which the picture readers are checked against. The video test is skipped if FFmpeg isn't installed.

## Speed

Work is split over the processor's cores, and slow steps are skipped or reused where they can be. With the usual number of columns the results are exactly the same as with the first, simple version. With some other numbers, colours can be off by 1 out of 255. On a laptop with 16 threads:

| | First version | Now | |
|---|---|---|---|
| 10-megapixel photo | 1.0 s | 0.23 s | 4.4x faster |
| 12-second HD video | 9.6 s | 3.3 s | 2.9x faster |
| The same video with contours | 16.0 s | 4.3 s | 3.7x faster |

FFmpeg alone needs about 2.6 s to open and save that video.

`SPEED` changes the time and the file size. For the same video with straight rows:

| `SPEED` | Time | File size |
|---|---|---|
| `veryfast` | 3.4 s | 9.5 MB |
| `faster` | 3.6 s | 9.3 MB |
| `fast` | 3.8 s | 9.5 MB |
| `medium` | 4.1 s | 9.1 MB |
| `slow` | 5.4 s | 8.5 MB |
| `slower` | 7.1 s | 5.0 MB |
| `veryslow` | 12.1 s | 4.1 MB |

With contours the files shrink less, from 8.4 MB to 7.3 MB with `slower`.

```sh
make bench
```

This times both versions on your computer, step by step, and checks that their results match. It needs FFmpeg, and `BENCH_VIDEO="clip.mp4"` picks the video.

## License

[PolyForm Noncommercial 1.0.0](LICENSE): you can use, change and share it, but not commercially. The pictures in `tests/images` have their own licenses.
