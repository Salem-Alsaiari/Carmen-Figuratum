// Runs the C++ away from the page, so the controls stay smooth while it draws.
importScripts("dist/carmen.js");

const ready = createCarmen().then(m => ({
  m,
  input: m.cwrap("carmen_input", "number", ["number", "number"]),
  make: m.cwrap("carmen_make", "string", ["number", "string", "number", "number", "number", "number"]),
  paint: m.cwrap("carmen_paint", "string", ["number"]),
  pixels: m.cwrap("carmen_pixels", "number", []),
  width: m.cwrap("carmen_width", "number", []),
  height: m.cwrap("carmen_height", "number", []),
  letters: m.cwrap("carmen_letters", "number", []),
}));

// "frame" turns new pixels into text. "photo" draws the text that's on screen again, only bigger.
onmessage = async ({ data }) => {
  try {
    const c = await ready;
    let error = "";
    if (data.type === "frame") {
      const { w, h, cols, words, white, contour, variety, brighter } = data;
      const place = c.input(w, h);  // can move the memory, so it comes before HEAPU8
      c.m.HEAPU8.set(new Uint8Array(data.pixels), place);
      error = c.make(cols, words, white, contour, variety, brighter);
    }
    error ||= c.paint(data.type === "photo" ? 12e6 : 1e6);
    if (error) throw new Error(error);
    const w = c.width(), h = c.height(), start = c.pixels();
    const pixels = c.m.HEAPU8.slice(start, start + w * h * 4).buffer;
    postMessage({ type: data.type, w, h, pixels, letters: c.letters() }, [pixels]);
  } catch (e) {
    postMessage({ type: data.type, error: e.message });
  }
};
