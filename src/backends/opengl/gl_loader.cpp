#include "gl_loader.hpp"

#include <GLFW/glfw3.h>
#include <iostream>

namespace lv::gl {

PFNGLCLEARCOLORPROC clearColor = nullptr;
PFNGLCLEARPROC clear = nullptr;
PFNGLVIEWPORTPROC viewport = nullptr;
PFNGLENABLEPROC enable = nullptr;
PFNGLDISABLEPROC disable = nullptr;
PFNGLBLENDFUNCPROC blendFunc = nullptr;
PFNGLBLENDFUNCSEPARATEPROC blendFuncSeparate = nullptr;
PFNGLPIXELSTOREIPROC pixelStorei = nullptr;
PFNGLGETERRORPROC getError = nullptr;
PFNGLGETSTRINGPROC getString = nullptr;
PFNGLREADPIXELSPROC readPixels = nullptr;
PFNGLDRAWARRAYSPROC drawArrays = nullptr;
PFNGLDRAWELEMENTSPROC drawElements = nullptr;
PFNGLDEPTHMASKPROC depthMask = nullptr;
PFNGLDEPTHFUNCPROC depthFunc = nullptr;
PFNGLPOLYGONMODEPROC polygonMode = nullptr;

PFNGLGENBUFFERSPROC genBuffers = nullptr;
PFNGLDELETEBUFFERSPROC deleteBuffers = nullptr;
PFNGLBINDBUFFERPROC bindBuffer = nullptr;
PFNGLBUFFERDATAPROC bufferData = nullptr;
PFNGLBUFFERSUBDATAPROC bufferSubData = nullptr;
PFNGLMAPBUFFERPROC mapBuffer = nullptr;
PFNGLUNMAPBUFFERPROC unmapBuffer = nullptr;

PFNGLGENVERTEXARRAYSPROC genVertexArrays = nullptr;
PFNGLDELETEVERTEXARRAYSPROC deleteVertexArrays = nullptr;
PFNGLBINDVERTEXARRAYPROC bindVertexArray = nullptr;
PFNGLENABLEVERTEXATTRIBARRAYPROC enableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC vertexAttribPointer = nullptr;

PFNGLCREATESHADERPROC createShader = nullptr;
PFNGLDELETESHADERPROC deleteShader = nullptr;
PFNGLSHADERSOURCEPROC shaderSource = nullptr;
PFNGLCOMPILESHADERPROC compileShader = nullptr;
PFNGLGETSHADERIVPROC getShaderiv = nullptr;
PFNGLGETSHADERINFOLOGPROC getShaderInfoLog = nullptr;

PFNGLCREATEPROGRAMPROC createProgram = nullptr;
PFNGLDELETEPROGRAMPROC deleteProgram = nullptr;
PFNGLATTACHSHADERPROC attachShader = nullptr;
PFNGLLINKPROGRAMPROC linkProgram = nullptr;
PFNGLGETPROGRAMIVPROC getProgramiv = nullptr;
PFNGLGETPROGRAMINFOLOGPROC getProgramInfoLog = nullptr;
PFNGLUSEPROGRAMPROC useProgram = nullptr;
PFNGLGETUNIFORMLOCATIONPROC getUniformLocation = nullptr;
PFNGLUNIFORM1IPROC uniform1i = nullptr;
PFNGLUNIFORM1FPROC uniform1f = nullptr;
PFNGLUNIFORM2FPROC uniform2f = nullptr;
PFNGLUNIFORM3FPROC uniform3f = nullptr;
PFNGLUNIFORM4FPROC uniform4f = nullptr;
PFNGLUNIFORMMATRIX4FVPROC uniformMatrix4fv = nullptr;

PFNGLGENTEXTURESPROC genTextures = nullptr;
PFNGLDELETETEXTURESPROC deleteTextures = nullptr;
PFNGLBINDTEXTUREPROC bindTexture = nullptr;
PFNGLACTIVETEXTUREPROC activeTexture = nullptr;
PFNGLTEXIMAGE2DPROC texImage2D = nullptr;
PFNGLTEXSUBIMAGE2DPROC texSubImage2D = nullptr;
PFNGLTEXPARAMETERIPROC texParameteri = nullptr;

PFNGLGENFRAMEBUFFERSPROC genFramebuffers = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC deleteFramebuffers = nullptr;
PFNGLBINDFRAMEBUFFERPROC bindFramebuffer = nullptr;
PFNGLFRAMEBUFFERTEXTURE2DPROC framebufferTexture2D = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC checkFramebufferStatus = nullptr;
PFNGLBLITFRAMEBUFFERPROC blitFramebuffer = nullptr;

PFNGLGENRENDERBUFFERSPROC genRenderbuffers = nullptr;
PFNGLDELETERENDERBUFFERSPROC deleteRenderbuffers = nullptr;
PFNGLBINDRENDERBUFFERPROC bindRenderbuffer = nullptr;
PFNGLRENDERBUFFERSTORAGEPROC renderbufferStorage = nullptr;
PFNGLFRAMEBUFFERRENDERBUFFERPROC framebufferRenderbuffer = nullptr;

template <typename T>
static bool load_fn(T& out, const char* name) {
    out = reinterpret_cast<T>(glfwGetProcAddress(name));
    if (!out) {
        std::cerr << "[vcli] Missing OpenGL function: " << name << "\n";
        return false;
    }
    return true;
}

bool load() {
    bool ok = true;
    ok &= load_fn(clearColor, "glClearColor");
    ok &= load_fn(clear, "glClear");
    ok &= load_fn(viewport, "glViewport");
    ok &= load_fn(enable, "glEnable");
    ok &= load_fn(disable, "glDisable");
    ok &= load_fn(blendFunc, "glBlendFunc");
    ok &= load_fn(blendFuncSeparate, "glBlendFuncSeparate");
    ok &= load_fn(pixelStorei, "glPixelStorei");
    ok &= load_fn(getError, "glGetError");
    ok &= load_fn(getString, "glGetString");
    ok &= load_fn(readPixels, "glReadPixels");
    ok &= load_fn(drawArrays, "glDrawArrays");
    ok &= load_fn(drawElements, "glDrawElements");
    ok &= load_fn(depthMask, "glDepthMask");
    ok &= load_fn(depthFunc, "glDepthFunc");
    ok &= load_fn(polygonMode, "glPolygonMode");

    ok &= load_fn(genBuffers, "glGenBuffers");
    ok &= load_fn(deleteBuffers, "glDeleteBuffers");
    ok &= load_fn(bindBuffer, "glBindBuffer");
    ok &= load_fn(bufferData, "glBufferData");
    ok &= load_fn(bufferSubData, "glBufferSubData");
    ok &= load_fn(mapBuffer, "glMapBuffer");
    ok &= load_fn(unmapBuffer, "glUnmapBuffer");

    ok &= load_fn(genVertexArrays, "glGenVertexArrays");
    ok &= load_fn(deleteVertexArrays, "glDeleteVertexArrays");
    ok &= load_fn(bindVertexArray, "glBindVertexArray");
    ok &= load_fn(enableVertexAttribArray, "glEnableVertexAttribArray");
    ok &= load_fn(vertexAttribPointer, "glVertexAttribPointer");

    ok &= load_fn(createShader, "glCreateShader");
    ok &= load_fn(deleteShader, "glDeleteShader");
    ok &= load_fn(shaderSource, "glShaderSource");
    ok &= load_fn(compileShader, "glCompileShader");
    ok &= load_fn(getShaderiv, "glGetShaderiv");
    ok &= load_fn(getShaderInfoLog, "glGetShaderInfoLog");

    ok &= load_fn(createProgram, "glCreateProgram");
    ok &= load_fn(deleteProgram, "glDeleteProgram");
    ok &= load_fn(attachShader, "glAttachShader");
    ok &= load_fn(linkProgram, "glLinkProgram");
    ok &= load_fn(getProgramiv, "glGetProgramiv");
    ok &= load_fn(getProgramInfoLog, "glGetProgramInfoLog");
    ok &= load_fn(useProgram, "glUseProgram");
    ok &= load_fn(getUniformLocation, "glGetUniformLocation");
    ok &= load_fn(uniform1i, "glUniform1i");
    ok &= load_fn(uniform1f, "glUniform1f");
    ok &= load_fn(uniform2f, "glUniform2f");
    ok &= load_fn(uniform3f, "glUniform3f");
    ok &= load_fn(uniform4f, "glUniform4f");
    ok &= load_fn(uniformMatrix4fv, "glUniformMatrix4fv");

    ok &= load_fn(genTextures, "glGenTextures");
    ok &= load_fn(deleteTextures, "glDeleteTextures");
    ok &= load_fn(bindTexture, "glBindTexture");
    ok &= load_fn(activeTexture, "glActiveTexture");
    ok &= load_fn(texImage2D, "glTexImage2D");
    ok &= load_fn(texSubImage2D, "glTexSubImage2D");
    ok &= load_fn(texParameteri, "glTexParameteri");

    ok &= load_fn(genFramebuffers, "glGenFramebuffers");
    ok &= load_fn(deleteFramebuffers, "glDeleteFramebuffers");
    ok &= load_fn(bindFramebuffer, "glBindFramebuffer");
    ok &= load_fn(framebufferTexture2D, "glFramebufferTexture2D");
    ok &= load_fn(checkFramebufferStatus, "glCheckFramebufferStatus");
    ok &= load_fn(blitFramebuffer, "glBlitFramebuffer");

    ok &= load_fn(genRenderbuffers, "glGenRenderbuffers");
    ok &= load_fn(deleteRenderbuffers, "glDeleteRenderbuffers");
    ok &= load_fn(bindRenderbuffer, "glBindRenderbuffer");
    ok &= load_fn(renderbufferStorage, "glRenderbufferStorage");
    ok &= load_fn(framebufferRenderbuffer, "glFramebufferRenderbuffer");

    return ok;
}

} // namespace lv::gl
