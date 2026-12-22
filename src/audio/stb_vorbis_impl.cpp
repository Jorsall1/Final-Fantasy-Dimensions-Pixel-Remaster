// stb_vorbis_impl.cpp -- the one translation unit that compiles the vendored
// public-domain stb_vorbis decoder (third_party/stb/stb_vorbis.c). It replaces
// the libvorbis 1.3.2 / libogg code statically linked into libjniproxy.so
// (FUNCTION_MAP.md section 4: "do not decompile, use upstream").
//
// This software may be modified and distributed under the terms of the MIT license.

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
