/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "HardwareBufferReader.h"
#include <AK/Format.h>
#include <AK/ScopeGuard.h>

#define EGL_EGLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
// NB: The extensions to OpenGL ES 2 go on top of it.
#include <GLES2/gl2ext.h>
#include <android/hardware_buffer.h>

namespace Ladybird {

namespace {

// A context of its own, which is made current only while a buffer is read, as the main thread draws with no other.
struct ReadingContext {
    EGLDisplay display { EGL_NO_DISPLAY };
    EGLContext context { EGL_NO_CONTEXT };
    EGLSurface surface { EGL_NO_SURFACE };
    PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC get_native_client_buffer { nullptr };
    bool failed { false };
};

}

static ReadingContext& reading_context()
{
    static ReadingContext context;
    static bool initialized = false;
    if (initialized)
        return context;
    initialized = true;

    auto fail = [&](StringView reason) -> ReadingContext& {
        warnln("Cannot read frames that the GPU painted: {}", reason);
        context.failed = true;
        return context;
    };

    context.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (context.display == EGL_NO_DISPLAY || !eglInitialize(context.display, nullptr, nullptr))
        return fail("no EGL display"sv);
    context.get_native_client_buffer = reinterpret_cast<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>(eglGetProcAddress("eglGetNativeClientBufferANDROID"));
    if (!context.get_native_client_buffer)
        return fail("no eglGetNativeClientBufferANDROID"sv);

    EGLint const config_attributes[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig config;
    EGLint config_count = 0;
    if (!eglChooseConfig(context.display, config_attributes, &config, 1, &config_count) || config_count == 0)
        return fail("no EGL configuration"sv);
    EGLint const context_attributes[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    context.context = eglCreateContext(context.display, config, EGL_NO_CONTEXT, context_attributes);
    if (context.context == EGL_NO_CONTEXT)
        return fail("no EGL context"sv);
    EGLint const surface_attributes[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    context.surface = eglCreatePbufferSurface(context.display, config, surface_attributes);
    if (context.surface == EGL_NO_SURFACE)
        return fail("no EGL surface"sv);
    return context;
}

bool read_hardware_buffer(AHardwareBuffer* buffer, Gfx::IntSize size, u8* destination, size_t destination_pitch)
{
    auto& context = reading_context();
    if (context.failed || size.is_empty() || destination_pitch % 4 != 0)
        return false;

    if (!eglMakeCurrent(context.display, context.surface, context.surface, context.context))
        return false;
    ScopeGuard release_context = [&] { eglMakeCurrent(context.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); };

    EGLint const image_attributes[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
    auto image = eglCreateImageKHR(context.display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, context.get_native_client_buffer(buffer), image_attributes);
    if (image == EGL_NO_IMAGE_KHR)
        return false;
    ScopeGuard destroy_image = [&] { eglDestroyImageKHR(context.display, image); };

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, static_cast<GLeglImageOES>(image));
    GLuint framebuffer = 0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    ScopeGuard destroy_objects = [&] {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &texture);
    };
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        return false;

    // NB: The buffer's first row is the frame's top, as the Compositor paints it, and reads back as the first row here.
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glPixelStorei(GL_PACK_ROW_LENGTH, static_cast<GLint>(destination_pitch / 4));
    glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, destination);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    return glGetError() == GL_NO_ERROR;
}

}
