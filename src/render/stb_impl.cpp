// stb_impl.cpp -- the single translation unit that instantiates the vendored
// public-domain stb_image / stb_image_write (third_party/stb/).
//
// This software may be modified and distributed under the terms of the MIT license.

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
