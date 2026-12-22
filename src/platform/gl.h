// gl.h -- the GL entry points the engine renderer uses: the GLES 1.x
// fixed-function subset that libjniproxy.so imports from libGLESv1_CM, plus the
// common GLES 2.0 state/draw calls (FUNCTION_MAP.md section 3).
//
// Desktop builds use the OpenGL compatibility profile, which already has every
// fixed-function call by the same name. GLES 1.1 spells a few float variants
// with an `f` suffix (glOrthof, glFrustumf, glClearDepthf); FFD_GL_* wrappers
// paper over that so renderer code stays identical on both APIs.
//
// Build with -DFFD_GLES1=1 to target a native GLES 1.1 driver (Switch, Android,
// embedded Linux). Default is desktop GL.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#if defined(FFD_GLES1) && FFD_GLES1
#include <GLES/gl.h>
#include <GLES/glext.h>
#define FFD_GL_ORTHO(l, r, b, t, n, f) glOrthof((l), (r), (b), (t), (n), (f))
#define FFD_GL_FRUSTUM(l, r, b, t, n, f) glFrustumf((l), (r), (b), (t), (n), (f))
#define FFD_GL_CLEAR_DEPTH(d) glClearDepthf(d)
#else
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/gl.h>
#define FFD_GL_ORTHO(l, r, b, t, n, f) glOrtho((l), (r), (b), (t), (n), (f))
#define FFD_GL_FRUSTUM(l, r, b, t, n, f) glFrustum((l), (r), (b), (t), (n), (f))
#define FFD_GL_CLEAR_DEPTH(d) glClearDepth(d)
#endif

// GL 1.1 headers on Windows stop before 1.2; the engine clamps sprite UVs.
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
// GL 1.3 / GLES 1.1 texture combiners (Windows' GL/gl.h stops at 1.1).
#ifndef GL_COMBINE
#define GL_COMBINE 0x8570
#define GL_COMBINE_RGB 0x8571
#define GL_COMBINE_ALPHA 0x8572
#define GL_PRIMARY_COLOR 0x8577
#endif
#ifndef GL_SRC0_RGB
#define GL_SRC0_RGB 0x8580
#define GL_SRC1_RGB 0x8581
#define GL_SRC0_ALPHA 0x8588
#define GL_SRC1_ALPHA 0x8589
#endif
#ifndef GL_OPERAND0_RGB
#define GL_OPERAND0_RGB 0x8590
#define GL_OPERAND0_ALPHA 0x8598
#define GL_OPERAND1_ALPHA 0x8599
#endif
