#include "config.h"
#include "gdkprivate-web.h"

#include "gdkcairo.h"
#include "gdkcolorstateprivate.h"
#include "gdkdrawcontextprivate.h"

#include <math.h>

/* Cairo: draws in memory, then copies the picture to the canvas. */

typedef struct { GdkCairoContext parent_instance; cairo_surface_t *image; } GdkWebCairoContext;
typedef struct { GdkCairoContextClass parent_class; } GdkWebCairoContextClass;
G_DEFINE_TYPE (GdkWebCairoContext, gdk_web_cairo_context, GDK_TYPE_CAIRO_CONTEXT)

static void
cairo_begin_frame (GdkDrawContext  *context,
                   GdkMemoryDepth   depth,
                   cairo_region_t  *region,
                   GdkColorState  **out_color_state,
                   GdkMemoryDepth  *out_depth)
{
  GdkWebCairoContext *self = (GdkWebCairoContext *) context;
  GdkSurface *surface = gdk_draw_context_get_surface (context);
  double scale = gdk_surface_get_scale (surface);
  int width = ceil (surface->width * scale), height = ceil (surface->height * scale);

  if (self->image &&
      (cairo_image_surface_get_width (self->image) != width ||
       cairo_image_surface_get_height (self->image) != height))
    g_clear_pointer (&self->image, cairo_surface_destroy);

  if (!self->image)
    {
      self->image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
      cairo_surface_set_device_scale (self->image, scale, scale);
      cairo_region_union_rectangle (region, &(cairo_rectangle_int_t) { 0, 0, surface->width, surface->height });
    }

  cairo_t *cr = cairo_create (self->image);
  gdk_cairo_region (cr, region);
  cairo_set_operator (cr, CAIRO_OPERATOR_CLEAR);
  cairo_fill (cr);
  cairo_destroy (cr);

  *out_color_state = GDK_COLOR_STATE_SRGB;
  *out_depth = gdk_color_state_get_depth (GDK_COLOR_STATE_SRGB);
}

static void
cairo_end_frame (GdkDrawContext *context,
                 cairo_region_t *painted)
{
  GdkWebCairoContext *self = (GdkWebCairoContext *) context;

  cairo_surface_flush (self->image);
  gdk_web_js_put_image (GDK_WEB_SURFACE (gdk_draw_context_get_surface (context))->id,
                        cairo_image_surface_get_data (self->image),
                        cairo_image_surface_get_width (self->image),
                        cairo_image_surface_get_height (self->image),
                        cairo_image_surface_get_stride (self->image));
}

static void
no_new_frame (GdkDrawContext *context)
{
}

static void
cairo_resized (GdkDrawContext *context)
{
}

static cairo_t *
cairo_create_context (GdkCairoContext *context)
{
  return cairo_create (((GdkWebCairoContext *) context)->image);
}

static void
cairo_finalize (GObject *object)
{
  g_clear_pointer (&((GdkWebCairoContext *) object)->image, cairo_surface_destroy);
  G_OBJECT_CLASS (gdk_web_cairo_context_parent_class)->finalize (object);
}

static void
gdk_web_cairo_context_class_init (GdkWebCairoContextClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = cairo_finalize;
  GDK_DRAW_CONTEXT_CLASS (klass)->begin_frame = cairo_begin_frame;
  GDK_DRAW_CONTEXT_CLASS (klass)->end_frame = cairo_end_frame;
  GDK_DRAW_CONTEXT_CLASS (klass)->empty_frame = no_new_frame;
  GDK_DRAW_CONTEXT_CLASS (klass)->surface_resized = cairo_resized;
  GDK_CAIRO_CONTEXT_CLASS (klass)->cairo_create = cairo_create_context;
}

static void
gdk_web_cairo_context_init (GdkWebCairoContext *self)
{
}

/* GL: the calls end up in port/webgpu/gl.mjs, which does them with WebGPU.
 * There is one set of textures and buffers; a context only says to which
 * canvas framebuffer 0 belongs. */

typedef struct { GdkGLContext parent_instance; int width, height; } GdkWebGLContext;
typedef struct { GdkGLContextClass parent_class; } GdkWebGLContextClass;
G_DEFINE_TYPE (GdkWebGLContext, gdk_web_gl_context, GDK_TYPE_GL_CONTEXT)

static GdkGLContext *current;

static GdkGLAPI
gl_realize (GdkGLContext *context, GError **error)
{
  gdk_gl_context_set_version (context, &GDK_GL_VERSION_INIT (3, 3));
  return GDK_GL_API_GL;
}

static gboolean
gl_make_current (GdkGLContext *context, gboolean surfaceless)
{
  GdkSurface *surface = gdk_gl_context_get_surface (context);

  current = context;
  gdk_web_js_gl_current (surface && !surfaceless ? GDK_WEB_SURFACE (surface)->id : 0);
  return TRUE;
}

static gboolean
gl_clear_current (GdkGLContext *context)
{
  current = NULL;
  gdk_web_js_gl_current (0);
  return TRUE;
}

static gboolean
gl_is_current (GdkGLContext *context)
{
  return current == context;
}

static gboolean
gl_is_shared (GdkGLContext *context, GdkGLContext *other)
{
  return TRUE;
}

static cairo_region_t *
gl_get_damage (GdkGLContext *context)
{
  GdkWebGLContext *self = (GdkWebGLContext *) context;
  GdkSurface *surface = gdk_gl_context_get_surface (context);
  double scale = gdk_surface_get_scale (surface);
  int width = ceil (surface->width * scale), height = ceil (surface->height * scale);

  /* what was drawn before is still there, unless the size is new */
  if (width == self->width && height == self->height)
    return cairo_region_create ();

  self->width = width;
  self->height = height;
  return cairo_region_create_rectangle (&(cairo_rectangle_int_t) { 0, 0, surface->width, surface->height });
}

static void
gl_end_frame (GdkDrawContext *context, cairo_region_t *painted)
{
  gdk_gl_context_make_current (GDK_GL_CONTEXT (context));
  gdk_web_js_gl_present (GDK_WEB_SURFACE (gdk_draw_context_get_surface (context))->id);
}

static void
gdk_web_gl_context_class_init (GdkWebGLContextClass *klass)
{
  GdkGLContextClass *gl_class = GDK_GL_CONTEXT_CLASS (klass);

  gl_class->backend_type = GDK_GL_EGL;
  gl_class->realize = gl_realize;
  gl_class->make_current = gl_make_current;
  gl_class->clear_current = gl_clear_current;
  gl_class->is_current = gl_is_current;
  gl_class->is_shared = gl_is_shared;
  gl_class->get_damage = gl_get_damage;
  GDK_DRAW_CONTEXT_CLASS (klass)->end_frame = gl_end_frame;
  GDK_DRAW_CONTEXT_CLASS (klass)->empty_frame = no_new_frame;
}

static void
gdk_web_gl_context_init (GdkWebGLContext *self)
{
}
