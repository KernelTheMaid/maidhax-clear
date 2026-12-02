#pragma once
#include <GLES3/gl3.h>
#include <cstddef>
#include <vector>

namespace tex {

struct LoadedTexture {
    GLuint id = 0;
    int    width = 0;
    int    height = 0;
};

// CPU-side decode. Safe to call from ANY thread (no GL calls).
struct DecodedImage {
    std::vector<unsigned char> pixels;   // RGBA8, row-major
    int width = 0;
    int height = 0;
    bool valid() const { return !pixels.empty() && width > 0 && height > 0; }
};

[[nodiscard]] bool decodeFromMemory(const unsigned char* data, size_t size,
                                    DecodedImage& out, int maxDim = 2048);

// GL upload. MUST be called from a thread with a current EGL context
// (i.e. from ImGuiManager_Render or the render callback).
[[nodiscard]] bool upload(const DecodedImage& img, LoadedTexture& out);

void release(LoadedTexture& t);

}  // namespace tex
