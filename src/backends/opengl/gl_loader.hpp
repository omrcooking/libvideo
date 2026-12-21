#pragma once

#include <cstddef>
#include <cstdint>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #define LV_APIENTRY APIENTRY
#else
  #define LV_APIENTRY
#endif

// Minimal OpenGL 3.3 Core Profile declarations (cross-platform, zero external loader dependency)
using GLenum     = unsigned int;
using GLboolean  = unsigned char;
using GLbitfield = unsigned int;
using GLbyte     = signed char;
using GLshort    = short;
using GLint      = int;
using GLsizei    = int;
using GLubyte    = unsigned char;
using GLushort   = unsigned short;
using GLuint     = unsigned int;
using GLfloat    = float;
using GLclampf   = float;
using GLdouble   = double;
using GLchar     = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr   = std::ptrdiff_t;

// Constants
constexpr GLboolean GL_FALSE = 0;
constexpr GLboolean GL_TRUE  = 1;

constexpr GLbitfield GL_COLOR_BUFFER_BIT = 0x00004000;
constexpr GLbitfield GL_DEPTH_BUFFER_BIT = 0x00000100;

constexpr GLenum GL_NO_ERROR = 0;
constexpr GLenum GL_TRIANGLES = 0x0004;
constexpr GLenum GL_UNSIGNED_INT = 0x1405;
constexpr GLenum GL_FRONT_AND_BACK = 0x0408;
constexpr GLenum GL_LINE = 0x1B01;
constexpr GLenum GL_FILL = 0x1B02;
constexpr GLenum GL_LESS = 0x0201;
constexpr GLenum GL_BLEND = 0x0BE2;
constexpr GLenum GL_DEPTH_TEST = 0x0B71;
constexpr GLenum GL_CULL_FACE = 0x0B44;
constexpr GLenum GL_SRC_ALPHA = 0x0302;
constexpr GLenum GL_ONE_MINUS_SRC_ALPHA = 0x0303;
constexpr GLenum GL_ONE = 1;
constexpr GLenum GL_UNSIGNED_BYTE = 0x1401;
constexpr GLenum GL_FLOAT = 0x1406;
constexpr GLenum GL_RGB = 0x1907;
constexpr GLenum GL_RGBA = 0x1908;
constexpr GLenum GL_RED = 0x1903;
constexpr GLenum GL_UNPACK_ALIGNMENT = 0x0CF5;
constexpr GLenum GL_PACK_ALIGNMENT = 0x0D05;

constexpr GLenum GL_TEXTURE_2D = 0x0DE1;
constexpr GLenum GL_TEXTURE0 = 0x84C0;
constexpr GLenum GL_TEXTURE_MIN_FILTER = 0x2801;
constexpr GLenum GL_TEXTURE_MAG_FILTER = 0x2800;
constexpr GLenum GL_TEXTURE_WRAP_S = 0x2802;
constexpr GLenum GL_TEXTURE_WRAP_T = 0x2803;
constexpr GLenum GL_LINEAR = 0x2601;
constexpr GLenum GL_CLAMP_TO_EDGE = 0x812F;

constexpr GLenum GL_ARRAY_BUFFER = 0x8892;
constexpr GLenum GL_ELEMENT_ARRAY_BUFFER = 0x8893;
constexpr GLenum GL_PIXEL_PACK_BUFFER = 0x88EB;
constexpr GLenum GL_STATIC_DRAW = 0x88E4;
constexpr GLenum GL_DYNAMIC_DRAW = 0x88E8;
constexpr GLenum GL_STREAM_READ = 0x88E1;
constexpr GLenum GL_READ_ONLY = 0x88B8;

constexpr GLenum GL_VERTEX_SHADER = 0x8B31;
constexpr GLenum GL_FRAGMENT_SHADER = 0x8B30;
constexpr GLenum GL_COMPILE_STATUS = 0x8B81;
constexpr GLenum GL_LINK_STATUS = 0x8B82;

constexpr GLenum GL_FRAMEBUFFER = 0x8D40;
constexpr GLenum GL_RENDERBUFFER = 0x8D41;
constexpr GLenum GL_DEPTH_COMPONENT24 = 0x81A6;
constexpr GLenum GL_COLOR_ATTACHMENT0 = 0x8CE0;
constexpr GLenum GL_DEPTH_ATTACHMENT = 0x8D00;
constexpr GLenum GL_FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr GLenum GL_READ_FRAMEBUFFER = 0x8CA8;
constexpr GLenum GL_DRAW_FRAMEBUFFER = 0x8CA9;

constexpr GLenum GL_RENDERER = 0x1F01;
constexpr GLenum GL_VERSION = 0x1F02;
constexpr GLenum GL_VENDOR = 0x1F00;

namespace lv::gl {

// Function pointer typedefs
using PFNGLCLEARCOLORPROC = void (LV_APIENTRY*)(GLfloat, GLfloat, GLfloat, GLfloat);
using PFNGLCLEARPROC = void (LV_APIENTRY*)(GLbitfield);
using PFNGLVIEWPORTPROC = void (LV_APIENTRY*)(GLint, GLint, GLsizei, GLsizei);
using PFNGLENABLEPROC = void (LV_APIENTRY*)(GLenum);
using PFNGLDISABLEPROC = void (LV_APIENTRY*)(GLenum);
using PFNGLBLENDFUNCPROC = void (LV_APIENTRY*)(GLenum, GLenum);
using PFNGLBLENDFUNCSEPARATEPROC = void (LV_APIENTRY*)(GLenum, GLenum, GLenum, GLenum);
using PFNGLPIXELSTOREIPROC = void (LV_APIENTRY*)(GLenum, GLint);
using PFNGLGETERRORPROC = GLenum (LV_APIENTRY*)();
using PFNGLGETSTRINGPROC = const GLubyte* (LV_APIENTRY*)(GLenum);
using PFNGLREADPIXELSPROC = void (LV_APIENTRY*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
using PFNGLDRAWARRAYSPROC = void (LV_APIENTRY*)(GLenum, GLint, GLsizei);
using PFNGLDRAWELEMENTSPROC = void (LV_APIENTRY*)(GLenum, GLsizei, GLenum, const void*);
using PFNGLDEPTHMASKPROC = void (LV_APIENTRY*)(GLboolean);
using PFNGLDEPTHFUNCPROC = void (LV_APIENTRY*)(GLenum);
using PFNGLPOLYGONMODEPROC = void (LV_APIENTRY*)(GLenum, GLenum);

using PFNGLGENBUFFERSPROC = void (LV_APIENTRY*)(GLsizei, GLuint*);
using PFNGLDELETEBUFFERSPROC = void (LV_APIENTRY*)(GLsizei, const GLuint*);
using PFNGLBINDBUFFERPROC = void (LV_APIENTRY*)(GLenum, GLuint);
using PFNGLBUFFERDATAPROC = void (LV_APIENTRY*)(GLenum, GLsizeiptr, const void*, GLenum);
using PFNGLBUFFERSUBDATAPROC = void (LV_APIENTRY*)(GLenum, GLintptr, GLsizeiptr, const void*);
using PFNGLMAPBUFFERPROC = void* (LV_APIENTRY*)(GLenum, GLenum);
using PFNGLUNMAPBUFFERPROC = GLboolean (LV_APIENTRY*)(GLenum);

using PFNGLGENVERTEXARRAYSPROC = void (LV_APIENTRY*)(GLsizei, GLuint*);
using PFNGLDELETEVERTEXARRAYSPROC = void (LV_APIENTRY*)(GLsizei, const GLuint*);
using PFNGLBINDVERTEXARRAYPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLENABLEVERTEXATTRIBARRAYPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLVERTEXATTRIBPOINTERPROC = void (LV_APIENTRY*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);

using PFNGLCREATESHADERPROC = GLuint (LV_APIENTRY*)(GLenum);
using PFNGLDELETESHADERPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLSHADERSOURCEPROC = void (LV_APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using PFNGLCOMPILESHADERPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLGETSHADERIVPROC = void (LV_APIENTRY*)(GLuint, GLenum, GLint*);
using PFNGLGETSHADERINFOLOGPROC = void (LV_APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);

using PFNGLCREATEPROGRAMPROC = GLuint (LV_APIENTRY*)();
using PFNGLDELETEPROGRAMPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLATTACHSHADERPROC = void (LV_APIENTRY*)(GLuint, GLuint);
using PFNGLLINKPROGRAMPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLGETPROGRAMIVPROC = void (LV_APIENTRY*)(GLuint, GLenum, GLint*);
using PFNGLGETPROGRAMINFOLOGPROC = void (LV_APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLUSEPROGRAMPROC = void (LV_APIENTRY*)(GLuint);
using PFNGLGETUNIFORMLOCATIONPROC = GLint (LV_APIENTRY*)(GLuint, const GLchar*);
using PFNGLUNIFORM1IPROC = void (LV_APIENTRY*)(GLint, GLint);
using PFNGLUNIFORM1FPROC = void (LV_APIENTRY*)(GLint, GLfloat);
using PFNGLUNIFORM2FPROC = void (LV_APIENTRY*)(GLint, GLfloat, GLfloat);
using PFNGLUNIFORM3FPROC = void (LV_APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORM4FPROC = void (LV_APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORMMATRIX4FVPROC = void (LV_APIENTRY*)(GLint, GLsizei, GLboolean, const GLfloat*);

using PFNGLGENTEXTURESPROC = void (LV_APIENTRY*)(GLsizei, GLuint*);
using PFNGLDELETETEXTURESPROC = void (LV_APIENTRY*)(GLsizei, const GLuint*);
using PFNGLBINDTEXTUREPROC = void (LV_APIENTRY*)(GLenum, GLuint);
using PFNGLACTIVETEXTUREPROC = void (LV_APIENTRY*)(GLenum);
using PFNGLTEXIMAGE2DPROC = void (LV_APIENTRY*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
using PFNGLTEXSUBIMAGE2DPROC = void (LV_APIENTRY*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*);
using PFNGLTEXPARAMETERIPROC = void (LV_APIENTRY*)(GLenum, GLenum, GLint);

using PFNGLGENFRAMEBUFFERSPROC = void (LV_APIENTRY*)(GLsizei, GLuint*);
using PFNGLDELETEFRAMEBUFFERSPROC = void (LV_APIENTRY*)(GLsizei, const GLuint*);
using PFNGLBINDFRAMEBUFFERPROC = void (LV_APIENTRY*)(GLenum, GLuint);
using PFNGLFRAMEBUFFERTEXTURE2DPROC = void (LV_APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using PFNGLCHECKFRAMEBUFFERSTATUSPROC = GLenum (LV_APIENTRY*)(GLenum);
using PFNGLBLITFRAMEBUFFERPROC = void (LV_APIENTRY*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);

using PFNGLGENRENDERBUFFERSPROC = void (LV_APIENTRY*)(GLsizei, GLuint*);
using PFNGLDELETERENDERBUFFERSPROC = void (LV_APIENTRY*)(GLsizei, const GLuint*);
using PFNGLBINDRENDERBUFFERPROC = void (LV_APIENTRY*)(GLenum, GLuint);
using PFNGLRENDERBUFFERSTORAGEPROC = void (LV_APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei);
using PFNGLFRAMEBUFFERRENDERBUFFERPROC = void (LV_APIENTRY*)(GLenum, GLenum, GLenum, GLuint);

extern PFNGLCLEARCOLORPROC clearColor;
extern PFNGLCLEARPROC clear;
extern PFNGLVIEWPORTPROC viewport;
extern PFNGLENABLEPROC enable;
extern PFNGLDISABLEPROC disable;
extern PFNGLBLENDFUNCPROC blendFunc;
extern PFNGLBLENDFUNCSEPARATEPROC blendFuncSeparate;
extern PFNGLPIXELSTOREIPROC pixelStorei;
extern PFNGLGETERRORPROC getError;
extern PFNGLGETSTRINGPROC getString;
extern PFNGLREADPIXELSPROC readPixels;
extern PFNGLDRAWARRAYSPROC drawArrays;
extern PFNGLDRAWELEMENTSPROC drawElements;
extern PFNGLDEPTHMASKPROC depthMask;
extern PFNGLDEPTHFUNCPROC depthFunc;
extern PFNGLPOLYGONMODEPROC polygonMode;

extern PFNGLGENBUFFERSPROC genBuffers;
extern PFNGLDELETEBUFFERSPROC deleteBuffers;
extern PFNGLBINDBUFFERPROC bindBuffer;
extern PFNGLBUFFERDATAPROC bufferData;
extern PFNGLBUFFERSUBDATAPROC bufferSubData;
extern PFNGLMAPBUFFERPROC mapBuffer;
extern PFNGLUNMAPBUFFERPROC unmapBuffer;

extern PFNGLGENVERTEXARRAYSPROC genVertexArrays;
extern PFNGLDELETEVERTEXARRAYSPROC deleteVertexArrays;
extern PFNGLBINDVERTEXARRAYPROC bindVertexArray;
extern PFNGLENABLEVERTEXATTRIBARRAYPROC enableVertexAttribArray;
extern PFNGLVERTEXATTRIBPOINTERPROC vertexAttribPointer;

extern PFNGLCREATESHADERPROC createShader;
extern PFNGLDELETESHADERPROC deleteShader;
extern PFNGLSHADERSOURCEPROC shaderSource;
extern PFNGLCOMPILESHADERPROC compileShader;
extern PFNGLGETSHADERIVPROC getShaderiv;
extern PFNGLGETSHADERINFOLOGPROC getShaderInfoLog;

extern PFNGLCREATEPROGRAMPROC createProgram;
extern PFNGLDELETEPROGRAMPROC deleteProgram;
extern PFNGLATTACHSHADERPROC attachShader;
extern PFNGLLINKPROGRAMPROC linkProgram;
extern PFNGLGETPROGRAMIVPROC getProgramiv;
extern PFNGLGETPROGRAMINFOLOGPROC getProgramInfoLog;
extern PFNGLUSEPROGRAMPROC useProgram;
extern PFNGLGETUNIFORMLOCATIONPROC getUniformLocation;
extern PFNGLUNIFORM1IPROC uniform1i;
extern PFNGLUNIFORM1FPROC uniform1f;
extern PFNGLUNIFORM2FPROC uniform2f;
extern PFNGLUNIFORM3FPROC uniform3f;
extern PFNGLUNIFORM4FPROC uniform4f;
extern PFNGLUNIFORMMATRIX4FVPROC uniformMatrix4fv;

extern PFNGLGENTEXTURESPROC genTextures;
extern PFNGLDELETETEXTURESPROC deleteTextures;
extern PFNGLBINDTEXTUREPROC bindTexture;
extern PFNGLACTIVETEXTUREPROC activeTexture;
extern PFNGLTEXIMAGE2DPROC texImage2D;
extern PFNGLTEXSUBIMAGE2DPROC texSubImage2D;
extern PFNGLTEXPARAMETERIPROC texParameteri;

extern PFNGLGENFRAMEBUFFERSPROC genFramebuffers;
extern PFNGLDELETEFRAMEBUFFERSPROC deleteFramebuffers;
extern PFNGLBINDFRAMEBUFFERPROC bindFramebuffer;
extern PFNGLFRAMEBUFFERTEXTURE2DPROC framebufferTexture2D;
extern PFNGLCHECKFRAMEBUFFERSTATUSPROC checkFramebufferStatus;
extern PFNGLBLITFRAMEBUFFERPROC blitFramebuffer;

extern PFNGLGENRENDERBUFFERSPROC genRenderbuffers;
extern PFNGLDELETERENDERBUFFERSPROC deleteRenderbuffers;
extern PFNGLBINDRENDERBUFFERPROC bindRenderbuffer;
extern PFNGLRENDERBUFFERSTORAGEPROC renderbufferStorage;
extern PFNGLFRAMEBUFFERRENDERBUFFERPROC framebufferRenderbuffer;

bool load();

} // namespace lv::gl
