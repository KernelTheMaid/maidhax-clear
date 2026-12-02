#include "ui/texture_loader.hpp"
#include "Includes/log.h"
#include <stb_image.h>
#include <climits>
#include <cstring>

namespace {
    constexpr size_t kMaxEncodedSize = 16 * 2048 * 2048;   // 16 MB (было 2024, опечатка)
}

namespace tex {

bool decodeFromMemory(const unsigned char* data, size_t size,
                      DecodedImage& out, int maxDim) {
    out = {};
    if (!data || size == 0 || size > kMaxEncodedSize || size > INT_MAX) {
        LOGE("tex: invalid input (size=%zu)", size);
        return false;
    }

    int w = 0, h = 0, ch = 0;
    if (!stbi_info_from_memory(data, (int)size, &w, &h, &ch)) {
        LOGE("tex: stbi_info failed");
        return false;
    }
    if (w <= 0 || h <= 0 || w > maxDim || h > maxDim) {
        LOGE("tex: dimensions too big: %dx%d", w, h);
        return false;
    }

    unsigned char* img = stbi_load_from_memory(data, (int)size, &w, &h, &ch, 4);
    if (!img) {
        LOGE("tex: stbi_load failed");
        return false;
    }

    out.pixels.assign(img, img + (size_t)w * h * 4);
    out.width = w;
    out.height = h;
    stbi_image_free(img);
    return true;
}

bool upload(const DecodedImage& img, LoadedTexture& out) {
    out = {};
    if (!img.valid()) return false;

    GLuint id = 0;
    glGenTextures(1, &id);
    if (id == 0) {
        LOGE("tex: glGenTextures returned 0 (no EGL context on this thread?)");
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    out.id = id;
    out.width = img.width;
    out.height = img.height;
    return true;
}

void release(LoadedTexture& t) {
    if (t.id) glDeleteTextures(1, &t.id);
    t = {};
}

}  // namespace tex
