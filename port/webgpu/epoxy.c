/* libepoxy for the web: the functions of its headers that GTK uses, passed on
 * to gl.mjs, which does them with WebGPU. */
#include <epoxy/gl.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* imported functions have no address, so each gets a small function around it */
#define VOID(name, params, args) \
  extern void webgpu_##name params; \
  static void c_##name params { webgpu_##name args; } \
  __typeof__ (epoxy_##name) epoxy_##name = c_##name;
#define VALUE(type, name, params, args) \
  extern type webgpu_##name params; \
  static type c_##name params { return webgpu_##name args; } \
  __typeof__ (epoxy_##name) epoxy_##name = c_##name;
#define LOCAL(name) __typeof__ (epoxy_##name) epoxy_##name = c_##name;

VOID (glActiveTexture, (GLenum unit), (unit))
VOID (glAttachShader, (GLuint program, GLuint shader), (program, shader))
VOID (glBindBuffer, (GLenum target, GLuint buffer), (target, buffer))
VOID (glBindBufferBase, (GLenum target, GLuint index, GLuint buffer), (target, index, buffer))
VOID (glBindFramebuffer, (GLenum target, GLuint framebuffer), (target, framebuffer))
VOID (glBindSampler, (GLuint unit, GLuint sampler), (unit, sampler))
VOID (glBindTexture, (GLenum target, GLuint texture), (target, texture))
VOID (glBlendFunc, (GLenum src, GLenum dst), (src, dst))
VOID (glBlitFramebuffer, (GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter),
      (sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter))
VOID (glBufferData, (GLenum target, GLsizeiptr size, const void *data, GLenum usage), (target, size, data, usage))
VOID (glBufferSubData, (GLenum target, GLintptr offset, GLsizeiptr size, const void *data), (target, offset, size, data))
VOID (glClear, (GLbitfield mask), (mask))
VOID (glClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a), (r, g, b, a))
VALUE (GLuint, glCreateProgram, (void), ())
VALUE (GLuint, glCreateShader, (GLenum type), (type))
VOID (glDeleteBuffers, (GLsizei n, const GLuint *ids), (n, ids))
VOID (glDeleteFramebuffers, (GLsizei n, const GLuint *ids), (n, ids))
VOID (glDeleteProgram, (GLuint program), (program))
VOID (glDeleteSamplers, (GLsizei n, const GLuint *ids), (n, ids))
VOID (glDeleteShader, (GLuint shader), (shader))
VOID (glDeleteTextures, (GLsizei n, const GLuint *ids), (n, ids))
VOID (glDisable, (GLenum cap), (cap))
VOID (glDrawArraysInstancedBaseInstance, (GLenum mode, GLint first, GLsizei count, GLsizei n, GLuint base), (mode, first, count, n, base))
VOID (glEnable, (GLenum cap), (cap))
VOID (glFlush, (void), ())
VOID (glFramebufferTexture2D, (GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level), (target, attachment, textarget, texture, level))
VOID (glGenBuffers, (GLsizei n, GLuint *ids), (n, ids))
VOID (glGenFramebuffers, (GLsizei n, GLuint *ids), (n, ids))
VOID (glGenSamplers, (GLsizei n, GLuint *ids), (n, ids))
VOID (glGenTextures, (GLsizei n, GLuint *ids), (n, ids))
VOID (glGenerateMipmap, (GLenum target), (target))
VOID (glGetIntegerv, (GLenum name, GLint *value), (name, value))
VOID (glPixelStorei, (GLenum name, GLint value), (name, value))
VOID (glReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *data), (x, y, w, h, format, type, data))
VOID (glSamplerParameteri, (GLuint sampler, GLenum name, GLint value), (sampler, name, value))
VOID (glScissor, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h))
VOID (glShaderSource, (GLuint shader, GLsizei n, const GLchar *const *text, const GLint *length), (shader, n, text, length))
VOID (glTexImage2D, (GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void *data),
      (target, level, internal, w, h, border, format, type, data))
VOID (glTexParameteri, (GLenum target, GLenum name, GLint value), (target, name, value))
VOID (glTexSubImage2D, (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *data),
      (target, level, x, y, w, h, format, type, data))
VOID (glUseProgram, (GLuint program), (program))
VOID (glViewport, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h))

/* {{{ No need to leave C for these */

/* the vertex layout comes with the translated shader */
static void c_glBindAttribLocation (GLuint program, GLuint index, const GLchar *name) { }
LOCAL (glBindAttribLocation)
static void c_glVertexAttribPointer (GLuint i, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void *p) { }
LOCAL (glVertexAttribPointer)
static void c_glVertexAttribIPointer (GLuint i, GLint size, GLenum type, GLsizei stride, const void *p) { }
LOCAL (glVertexAttribIPointer)
static void c_glVertexAttribDivisor (GLuint i, GLuint divisor) { }
LOCAL (glVertexAttribDivisor)
static void c_glEnableVertexAttribArray (GLuint i) { }
LOCAL (glEnableVertexAttribArray)
static void c_glGenVertexArrays (GLsizei n, GLuint *ids) { static GLuint last; for (int i = 0; i < n; i++) ids[i] = ++last; }
LOCAL (glGenVertexArrays)
static void c_glBindVertexArray (GLuint id) { }
LOCAL (glBindVertexArray)
static void c_glDeleteVertexArrays (GLsizei n, const GLuint *ids) { }
LOCAL (glDeleteVertexArrays)

/* they are always translated and linked already */
static void c_glCompileShader (GLuint shader) { }
LOCAL (glCompileShader)
static void c_glLinkProgram (GLuint program) { }
LOCAL (glLinkProgram)
static void c_glDetachShader (GLuint program, GLuint shader) { }
LOCAL (glDetachShader)
static void c_glGetShaderiv (GLuint shader, GLenum name, GLint *value) { *value = name == GL_COMPILE_STATUS; }
LOCAL (glGetShaderiv)
static void c_glGetProgramiv (GLuint program, GLenum name, GLint *value) { *value = name == GL_LINK_STATUS; }
LOCAL (glGetProgramiv)
static GLint c_glGetUniformLocation (GLuint program, const GLchar *name) { return 0; }
LOCAL (glGetUniformLocation)
static void c_glUniform1i (GLint location, GLint value) { }
LOCAL (glUniform1i)

static GLenum c_glCheckFramebufferStatus (GLenum target) { return GL_FRAMEBUFFER_COMPLETE; }
LOCAL (glCheckFramebufferStatus)
static void c_glDrawBuffers (GLsizei n, const GLenum *buffers) { }
LOCAL (glDrawBuffers)
static GLenum c_glGetError (void) { return GL_NO_ERROR; }
LOCAL (glGetError)

/* WebGPU keeps everything in order by itself */
static GLsync c_glFenceSync (GLenum condition, GLbitfield flags) { return NULL; }
LOCAL (glFenceSync)
static GLenum c_glClientWaitSync (GLsync sync, GLbitfield flags, GLuint64 timeout) { return GL_ALREADY_SIGNALED; }
LOCAL (glClientWaitSync)
static void c_glWaitSync (GLsync sync, GLbitfield flags, GLuint64 timeout) { }
LOCAL (glWaitSync)
static void c_glDeleteSync (GLsync sync) { }
LOCAL (glDeleteSync)

static const GLubyte *
c_glGetString (GLenum name)
{
  switch (name)
    {
    case GL_VENDOR: return (const GLubyte *) "SplashOS";
    case GL_RENDERER: return (const GLubyte *) "WebGPU";
    case GL_VERSION: return (const GLubyte *) "3.3 WebGPU";
    case GL_SHADING_LANGUAGE_VERSION: return (const GLubyte *) "3.30";
    default: return (const GLubyte *) "";
    }
}
LOCAL (glGetString)

/* }}} */

bool epoxy_has_gl_extension (const char *name) { return !strcmp (name, "GL_ARB_base_instance"); }
bool epoxy_is_desktop_gl (void) { return true; }
int epoxy_gl_version (void) { return 33; }
int epoxy_glsl_version (void) { return 330; }

/* GTK mentions these, but does not get to them on the web */
static void
missing (void)
{
  fputs ("GTK used an OpenGL function that port/webgpu does not have\n", stderr);
  abort ();
}
#define MISSING(name) __typeof__ (epoxy_##name) epoxy_##name = (__typeof__ (epoxy_##name)) (void *) missing;
MISSING (glBindRenderbuffer)
MISSING (glBufferStorage)
MISSING (glDebugMessageCallback)
MISSING (glDeleteRenderbuffers)
MISSING (glDrawArrays)
MISSING (glDrawArraysInstanced)
MISSING (glEGLImageTargetTexture2DOES)
MISSING (glFramebufferRenderbuffer)
MISSING (glGenRenderbuffers)
MISSING (glGetFramebufferParameteriv)
MISSING (glGetProgramInfoLog)
MISSING (glGetRenderbufferParameteriv)
MISSING (glGetShaderInfoLog)
MISSING (glGetShaderSource)
MISSING (glGetTexImage)
MISSING (glGetTexLevelParameteriv)
MISSING (glMapBufferRange)
MISSING (glObjectLabel)
MISSING (glPopDebugGroup)
MISSING (glPopDebugGroupKHR)
MISSING (glPushDebugGroup)
MISSING (glPushDebugGroupKHR)
MISSING (glRenderbufferStorage)
MISSING (glUnmapBuffer)

/* All other functions of OpenGL (missing.c, made by the Makefile). GTK's old
 * GL renderer refers to them, but it is never started. */
void webgpu_missing (void);
void
webgpu_missing (void)
{
  fputs ("GTK uses a function of OpenGL that gl.mjs does not have\n", stderr);
  abort ();
}
