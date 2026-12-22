// icp_image.h -- decoder for the engine's "ICP" / "INP" texture containers.
//
// Reconstructed from libjniproxy.so (v1.2.0, arm64-v8a):
//   MtxTexture::LoadTextureFromICPBuffer(bytearray&)   @ 0x37e8f4
//   LoadICPDataBuffer(bytearray&, int&)                @ 0x37da74
//   SetICPData(char*, char*, int)                      @ 0x37d7d4 (same unpack, unused here)
// and the Java side it calls through JNI, MainActivity.loadTexture([B)[I
// (base.apk classes.dex): BitmapFactory.decodeByteArray + getPixels, returning
// int[]{width, height, argb...}.
//
// ICP layout (all little-endian):
//   +0  char[3] "ICP"
//   +3  u8      variant          bit 0 copied to MtxTexture+0x64 (use not yet traced)
//   +4  s16     width, height    logical image size
//   +8  s16     tex_w, tex_h     power-of-two texture size
//   +12 PNG                      a *carrier*: opaque RGB pixels whose bytes form a
//                                byte stream, 3 bytes per pixel, row-major.
// The first carrier pixel is a channel-order key: its byte at position p holds
// the stream slot (0..2) that byte belongs to, so the unpack is independent of
// the platform's in-memory pixel order (Android hands over BGRA ints; stb_image
// gives RGBA bytes; both decode identically). The stream from byte 4 on is a
// GL_PALETTE8_RGBA8_OES blob, which the engine passes straight to
// glCompressedTexImage2D(GL_TEXTURE_2D, 0, 0x8B96, tex_w, tex_h, 0,
// tex_w*tex_h + 1024, stream + 4):
//   256 x RGBA8 palette (1024 bytes), then tex_w*tex_h 8-bit indices.
// The texture is created GL_NEAREST / GL_CLAMP_TO_EDGE.
//
// INP layout: "IN", any byte, u8 variant, then a plain PNG (LoadImageBuffer).
//
// Everything here is CPU-only (no GL), so the decoder can be validated
// headless over every main.obb entry (--verify-icp).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ffd::render {

constexpr size_t kIcpHeaderSize = 12;
constexpr size_t kIcpPaletteEntries = 256;
constexpr size_t kIcpPaletteBytes = kIcpPaletteEntries * 4;  // RGBA8
constexpr size_t kIcpStreamSkip = 4;                         // stream bytes before the palette

struct IcpHeader {
    uint8_t variant = 0;
    int width = 0, height = 0;  // logical
    int tex_w = 0, tex_h = 0;   // power-of-two storage
};

// Paletted image exactly as the engine uploads it.
struct IcpImage {
    IcpHeader header;
    std::vector<uint8_t> palette;  // kIcpPaletteBytes, RGBA8
    std::vector<uint8_t> indices;  // tex_w * tex_h

    // Expand to RGBA8. crop=true gives width x height, else tex_w x tex_h.
    void ToRgba(bool crop, std::vector<uint8_t> *out) const;
};

enum class TexContainer : uint8_t { Unknown, Icp, Inp, Png };

// Classify by magic the way LoadTextureFromICPBuffer does ('I' then 'N' -> INP,
// 'I','C','P' -> ICP), plus raw PNG.
TexContainer ClassifyTexture(const uint8_t *data, size_t size);

// Header only; validates POT storage and logical size <= storage.
bool ParseIcpHeader(const uint8_t *data, size_t size, IcpHeader *out, std::string *error);

// Full decode: header + PNG carrier -> palette + indices.
bool DecodeIcp(const uint8_t *data, size_t size, IcpImage *out, std::string *error);

// The steps of the two decodes after the PNG: the carrier's pixels -> the byte stream -> palette + indices.
bool UnpackIcpPixels(const uint8_t *px, size_t count, std::vector<uint8_t> *out);
bool DecodeIcpPixels(const IcpHeader &h, const uint8_t *px, size_t count, IcpImage *out, std::string *error);

// INP: skip the 4-byte tag and decode the PNG to RGBA8.
bool DecodeInp(const uint8_t *data, size_t size, std::vector<uint8_t> *rgba, int *width, int *height,
               std::string *error);

// Decode any supported container (ICP, INP, PNG) to cropped RGBA8.
bool DecodeTextureRgba(const uint8_t *data, size_t size, std::vector<uint8_t> *rgba, int *width, int *height,
                       std::string *error);

// Write RGBA8 pixels (top-down rows) as a PNG, creating parent directories.
bool WritePng(const std::string &path, const uint8_t *rgba, int width, int height, std::string *error);

}  // namespace ffd::render
