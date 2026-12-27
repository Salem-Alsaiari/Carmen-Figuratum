# On Windows with MSYS2 the command is mingw32-make instead of make
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
ifeq ($(OS),Windows_NT)
EXE      := .exe
# Without this, Windows can load another program's C++ library and crash
LDFLAGS  += -static
endif

# Premade image reader that the test compares ours with. A fixed version, so it can't change by surprise.
STB_URL  := https://raw.githubusercontent.com/nothings/stb/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h

HEADERS  := $(wildcard src/*.hpp)
TESTS    := $(patsubst tests/%.cpp,build/test_%$(EXE),$(wildcard tests/*.cpp))

.PHONY: test clean
.DELETE_ON_ERROR:

test: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; ./$$t || exit 1; done

build/test_%$(EXE): tests/%.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -isystem build $< -o $@ $(LDFLAGS)

build/test_images$(EXE): build/stb_image.h

build/stb_image.h:
	@mkdir -p $(@D)
	curl -fsSL $(STB_URL) -o $@

clean:
	rm -rf build
