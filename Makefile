# On Windows with MSYS2 the command is mingw32-make instead of make
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
LDFLAGS  += -pthread
ifeq ($(OS),Windows_NT)
EXE      := .exe
# Without this, Windows can load another program's C++ library and crash
LDFLAGS  += -static
OPEN     := explorer
RESULT    = build\picture.$(OUT)
else
OPEN     := $(if $(filter Darwin,$(shell uname)),open,xdg-open)
RESULT    = build/picture.$(OUT)
endif

# Change these when running, like: make run IMAGE="my photo.jpg" COLS=200 WORDS="carmen figuratum"
# For a video: make run VIDEO="my clip.mp4", which needs FFmpeg installed.
# OUT is png, svg or terminal. COLOR=no makes plain white ASCII.
# CONTOUR=yes makes the text follow the shapes in the picture or video.
# VARIETY=yes mixes many characters for more detail in ASCII, VARIETY=no uses one for each brightness.
# Without VARIETY it's no for contours and yes for everything else.
# SPEED is for videos: veryfast, faster, fast, medium, slow, slower or veryslow. The last two make smaller files.
# Without COLS it uses 300, 200 for pictures with contours, 150 for videos, or as many as fit in the terminal.
ifdef VIDEO
IMAGE    := $(VIDEO)
OUT      := mp4
endif
OUT      ?= png
IMAGE    ?= tests/images/Tsunami_by_hokusai_19th_century.jpg
COLS     ?=
WORDS    ?=
COLOR    ?= yes
CONTOUR  ?= no
VARIETY  ?=
SPEED    ?= veryfast

# Premade image reader that the test compares ours with. A fixed version, so it can't change by surprise.
STB_URL  := https://raw.githubusercontent.com/nothings/stb/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h

HEADERS  := $(wildcard src/*.hpp)
TESTS    := $(patsubst tests/%.cpp,build/test_%$(EXE),$(wildcard tests/*.cpp))

.PHONY: test run bench wasm clean
.DELETE_ON_ERROR:

test: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; ./$$t || exit 1; done

run: build/carmen$(EXE)
	@./$< "$(IMAGE)" $(if $(filter terminal,$(OUT)),terminal,'$(RESULT)') "$(COLS)" "$(WORDS)" $(if $(filter no,$(COLOR)),white) $(if $(filter yes,$(CONTOUR)),contour) $(if $(filter yes,$(VARIETY)),variety) $(if $(filter no,$(VARIETY)),plain) "speed=$(SPEED)"
ifneq ($(OUT),terminal)
# Explorer reports an error even when the file opens, so its result is ignored
	@$(OPEN) '$(RESULT)' || true
endif

# Compares the speed with the code from before any speed work. Needs FFmpeg for the videos.
OLD         := 4ddd961
BENCH_VIDEO ?= videos/rose.webm

bench: build/bench$(EXE) build/carmen$(EXE) build/old/bench$(EXE)
	@mkdir -p build/new
	@rm -f build/clip.mkv
	@[ ! -f "$(BENCH_VIDEO)" ] || ffmpeg -v error -y -i "$(BENCH_VIDEO)" -t 2 -c copy build/clip.mkv
	@echo "Timing the old version first, this takes up to a minute..."
	@./build/old/bench$(EXE) build/old/carmen$(EXE) build/old build/clip.mkv
	@./build/bench$(EXE) build/carmen$(EXE) build/new build/clip.mkv build/old

# The camera page's C++ as WebAssembly, which GitHub Pages builds too. Needs Emscripten.
# To try the page: make wasm, then python -m http.server -d web, and open http://localhost:8000
EMXX      ?= em++
WASMFLAGS := -std=c++17 -O3 -msimd128 -Wall -Wextra -fwasm-exceptions -sMODULARIZE -sEXPORT_NAME=createCarmen -sSINGLE_FILE \
             -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH -sEXPORTED_RUNTIME_METHODS=cwrap,HEAPU8

wasm: web/dist/carmen.js

web/dist/carmen.js: web/carmen_wasm.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(EMXX) $(WASMFLAGS) $< -o $@

build/bench$(EXE): bench/bench.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Isrc $< -o $@ $(LDFLAGS)

build/old/bench$(EXE): bench/bench.cpp
	@mkdir -p $(@D)
	git archive $(OLD) src | tar -x -C build/old
	$(CXX) $(CXXFLAGS) build/old/src/main.cpp -o build/old/carmen$(EXE) $(LDFLAGS)
	$(CXX) $(CXXFLAGS) -Ibuild/old/src $< -o $@ $(LDFLAGS)

build/carmen$(EXE): src/main.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDFLAGS)

build/test_%$(EXE): tests/%.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -isystem build $< -o $@ $(LDFLAGS)

build/test_web$(EXE): web/carmen_wasm.cpp

build/test_images$(EXE): build/stb_image.h

build/stb_image.h:
	@mkdir -p $(@D)
	curl -fsSL $(STB_URL) -o $@

clean:
	rm -rf build web/dist
