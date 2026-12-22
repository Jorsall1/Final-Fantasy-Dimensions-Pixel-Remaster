// icp_image.cpp -- see icp_image.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM texture decoding (PNG: Java loadTexture)

#include "render/icp_image.h"

#include <cstring>
#include <memory>

#include "platform/platform.h"
#include "stb_image.h"
#include "stb_image_write.h"

namespace ffd::render {

namespace {

constexpr uint8_t kPngSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
constexpr size_t kInpHeaderSize = 4;

bool Fail(std::string *error, const char *msg) {
    if (error) *error = msg;
    return false;
}

int16_t ReadS16(const uint8_t *p) { return static_cast<int16_t>(p[0] | (p[1] << 8)); }

bool IsPot(int v) { return v > 0 && (v & (v - 1)) == 0; }

bool HasPngSig(const uint8_t *p, size_t n) { return n >= sizeof(kPngSig) && std::memcmp(p, kPngSig, sizeof(kPngSig)) == 0; }

struct StbFree {
    void operator()(stbi_uc *p) const { stbi_image_free(p); }
};
using StbPixels = std::unique_ptr<stbi_uc, StbFree>;

// The Java loadTexture equivalent: PNG -> RGBA8 pixel array.
StbPixels DecodePng(const uint8_t *data, size_t size, int *w, int *h, std::string *error) {
    if (size > static_cast<size_t>(INT32_MAX)) {
        Fail(error, "PNG too large");
        return nullptr;
    }
    int comp = 0;
    StbPixels px(stbi_load_from_memory(data, static_cast<int>(size), w, h, &comp, 4));
    if (!px && error) *error = std::string("PNG decode failed: ") + stbi_failure_reason();
    return px;
}

}  // namespace

TexContainer ClassifyTexture(const uint8_t *data, size_t size) {
    if (size >= 3 && data[0] == 'I') {
        if (data[1] == 'N') return TexContainer::Inp;
        if (data[1] == 'C' && data[2] == 'P') return TexContainer::Icp;
    }
    if (HasPngSig(data, size)) return TexContainer::Png;
    return TexContainer::Unknown;
}

// PARITY: VERIFIED MtxTexture::LoadTextureFromICPBuffer @ 0x37e8f4..0x37eb1c: the ICP header (emu_lib; the size checks are the port's)
bool ParseIcpHeader(const uint8_t *d, size_t size, IcpHeader *out, std::string *error) {
    if (size < kIcpHeaderSize + sizeof(kPngSig)) return Fail(error, "ICP: too small");
    if (ClassifyTexture(d, size) != TexContainer::Icp) return Fail(error, "ICP: bad magic");
    IcpHeader h;
    h.variant = d[3];
    h.width = ReadS16(d + 4);
    h.height = ReadS16(d + 6);
    h.tex_w = ReadS16(d + 8);
    h.tex_h = ReadS16(d + 10);
    if (!IsPot(h.tex_w) || !IsPot(h.tex_h)) return Fail(error, "ICP: texture size not a power of two");
    if (h.width <= 0 || h.height <= 0 || h.width > h.tex_w || h.height > h.tex_h)
        return Fail(error, "ICP: logical size outside texture");
    if (!HasPngSig(d + kIcpHeaderSize, size - kIcpHeaderSize)) return Fail(error, "ICP: no PNG carrier");
    *out = h;
    return true;
}

// PARITY: VERIFIED LoadICPDataBuffer @ 0x37da74..0x37de48 (emu_lib): the first pixel's bytes say which colour channel holds the
// stream's bytes 0, 1 and 2 of every pixel
bool UnpackIcpPixels(const uint8_t *px, size_t count, std::vector<uint8_t> *out) {
    // The engine keeps a place for every byte below 0x80 in a table of 4: real data always has 0..2 there (and alpha 0xff).
    size_t slot[3] = {4, 4, 4};
    for (size_t p = 0; count > 0 && p < 4; ++p)
        if (px[p] < 3) {
            if (slot[px[p]] != 4) return false;
            slot[px[p]] = p;
        }
    for (const size_t s : slot)
        if (s == 4) return false;
    out->resize(count * 3);
    for (size_t i = 0; i < count; ++i)
        for (size_t k = 0; k < 3; ++k) (*out)[i * 3 + k] = px[i * 4 + slot[k]];
    return true;
}

// PARITY: VERIFIED MtxTexture::LoadTextureFromICPBuffer @ 0x37e8f4 (emu_lib): the stream from byte 4 on is the palette, then the
// indices (GL_PALETTE8_RGBA8_OES)
bool DecodeIcpPixels(const IcpHeader &h, const uint8_t *px, size_t count, IcpImage *out, std::string *error) {
    std::vector<uint8_t> stream;
    if (!UnpackIcpPixels(px, count, &stream)) return Fail(error, "ICP: bad channel key");
    const size_t base = kIcpStreamSkip + kIcpPaletteBytes, n = static_cast<size_t>(h.tex_w) * static_cast<size_t>(h.tex_h);
    if (stream.size() < base + n) return Fail(error, "ICP: carrier too small");
    const auto at = [&](size_t k) { return stream.begin() + static_cast<std::ptrdiff_t>(k); };
    out->header = h;
    out->palette.assign(at(kIcpStreamSkip), at(base));
    out->indices.assign(at(base), at(base + n));
    return true;
}

// PARITY: PLATFORM the container's PNG (Java loadTexture), then the VERIFIED DecodeIcpPixels
bool DecodeIcp(const uint8_t *data, size_t size, IcpImage *out, std::string *error) {
    IcpHeader h;
    if (!ParseIcpHeader(data, size, &h, error)) return false;
    int cw = 0, ch = 0;
    const StbPixels px = DecodePng(data + kIcpHeaderSize, size - kIcpHeaderSize, &cw, &ch, error);
    return px && DecodeIcpPixels(h, px.get(), static_cast<size_t>(cw) * static_cast<size_t>(ch), out, error);
}

// PARITY: PLATFORM GL_PALETTE8_RGBA8_OES expanded (glCompressedTexImage2D's work)
void IcpImage::ToRgba(bool crop, std::vector<uint8_t> *out) const {
    const int w = crop ? header.width : header.tex_w;
    const int h = crop ? header.height : header.tex_h;
    out->resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    if (palette.size() < kIcpPaletteBytes) return;
    for (int y = 0; y < h; ++y) {
        const uint8_t *src = &indices[static_cast<size_t>(y) * static_cast<size_t>(header.tex_w)];
        uint8_t *dst = &(*out)[static_cast<size_t>(y) * static_cast<size_t>(w) * 4];
        for (int x = 0; x < w; ++x) std::memcpy(dst + x * 4, &palette[static_cast<size_t>(src[x]) * 4], 4);
    }
}

// PARITY: PLATFORM an INP (4 bytes, then a PNG) as RGBA8 at its own size (the renderer pads it, as LoadImageBuffer @ 0x37de48 does)
bool DecodeInp(const uint8_t *data, size_t size, std::vector<uint8_t> *rgba, int *width, int *height,
               std::string *error) {
    if (size < kInpHeaderSize + sizeof(kPngSig) || ClassifyTexture(data, size) != TexContainer::Inp)
        return Fail(error, "INP: bad header");
    StbPixels px = DecodePng(data + kInpHeaderSize, size - kInpHeaderSize, width, height, error);
    if (!px) return false;
    rgba->assign(px.get(), px.get() + static_cast<size_t>(*width) * static_cast<size_t>(*height) * 4);
    return true;
}

bool DecodeTextureRgba(const uint8_t *data, size_t size, std::vector<uint8_t> *rgba, int *width, int *height,
                       std::string *error) {
    switch (ClassifyTexture(data, size)) {
        case TexContainer::Icp: {
            IcpImage img;
            if (!DecodeIcp(data, size, &img, error)) return false;
            img.ToRgba(true, rgba);
            *width = img.header.width;
            *height = img.header.height;
            return true;
        }
        case TexContainer::Inp:
            return DecodeInp(data, size, rgba, width, height, error);
        case TexContainer::Png: {
            StbPixels px = DecodePng(data, size, width, height, error);
            if (!px) return false;
            rgba->assign(px.get(), px.get() + static_cast<size_t>(*width) * static_cast<size_t>(*height) * 4);
            return true;
        }
        case TexContainer::Unknown:
            break;
    }
    return Fail(error, "unknown texture container");
}

bool WritePng(const std::string &path, const uint8_t *rgba, int width, int height, std::string *error) {
    if (width <= 0 || height <= 0 || width > INT32_MAX / 4) return Fail(error, "WritePng: bad size");
    const auto slash = path.find_last_of("/\\");
    if (slash != std::string::npos && slash > 0 && !platform::MakeDirs(path.substr(0, slash))) {
        if (error) *error = "cannot create directory for " + path;
        return false;
    }
    if (!stbi_write_png(path.c_str(), width, height, 4, rgba, width * 4)) {
        if (error) *error = "cannot write " + path;
        return false;
    }
    return true;
}

}  // namespace ffd::render
