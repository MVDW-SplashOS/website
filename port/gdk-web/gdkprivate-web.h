/* GDK backend for the web: every surface is a <canvas>, drawn with WebGPU
 * (through GSK's GL renderer, see port/webgpu) or, without WebGPU, by Cairo.
 *
 * C calls the page through the gdk_web_js_* functions (library.js, gdk-web.mjs);
 * the page calls the exported gdk_web_* functions in gdkinput-web.c and then
 * runs the main loop with gdk_web_iterate().
 */
#pragma once

#include "gdkdisplayprivate.h"
#include "gdksurfaceprivate.h"
#include "gdkmonitorprivate.h"
#include "gdkcairocontextprivate.h"
#include "gdkglcontextprivate.h"

G_BEGIN_DECLS

typedef struct _GdkWebDisplay GdkWebDisplay;
struct _GdkWebDisplay
{
  GdkDisplay parent_instance;

  GListStore *monitors;
  GdkMonitor *monitor;
  GdkKeymap *keymap;
  GSource *event_source;

  GdkDevice *core_pointer;
  GdkDevice *core_keyboard;

  double scale;
  gulong serial;

  GList *surfaces;              /* visible ones, bottom to top */
  GdkSurface *focus;

  /* the pointer, in page coordinates */
  double x, y;
  GdkModifierType state;
  gboolean pointer_present;
  GdkSurface *pointer_surface;  /* the surface that got the last enter event */
  guint crossing_id;

  /* a window being moved or resized by the user */
  GdkSurface *drag_surface;
  gboolean drag_resize;
  GdkSurfaceEdge drag_edge;
  double drag_x, drag_y;
  GdkRectangle drag_start;
};
typedef struct { GdkDisplayClass parent_class; } GdkWebDisplayClass;

typedef struct _GdkWebSurface GdkWebSurface;
struct _GdkWebSurface
{
  GdkSurface parent_instance;

  int id;
  int root_x, root_y;
  gboolean maximized;
  gboolean placed;
  gboolean waiting;             /* for the browser to show the last frame */
  GdkRectangle unmaximized;
  int computed_width, computed_height;
  int min_width, min_height;
  int shadow_left, shadow_right, shadow_top, shadow_bottom;
};
typedef struct { GdkSurfaceClass parent_class; } GdkWebSurfaceClass;

GType gdk_web_display_get_type (void);
GType gdk_web_surface_get_type (void);
GType gdk_web_toplevel_get_type (void);
GType gdk_web_popup_get_type (void);
GType gdk_web_drag_surface_get_type (void);
GType gdk_web_device_get_type (void);
GType gdk_web_keymap_get_type (void);
GType gdk_web_cairo_context_get_type (void);
GType gdk_web_gl_context_get_type (void);

#define GDK_WEB_DISPLAY(o) ((GdkWebDisplay *) (o))
#define GDK_WEB_SURFACE(o) ((GdkWebSurface *) (o))

extern GdkWebDisplay *gdk_web_display;

GdkDisplay *   _gdk_web_display_open            (const char *name);
void           gdk_web_display_add_devices      (GdkWebDisplay *self);
void           gdk_web_display_queue_crossing   (GdkWebDisplay *self);
void           gdk_web_display_set_focus        (GdkWebDisplay *self,
                                                 GdkSurface    *surface);
void           gdk_web_display_forget_surface   (GdkWebDisplay *self,
                                                 GdkSurface    *surface);
void           gdk_web_surface_move_resize      (GdkSurface *surface,
                                                 int x, int y,
                                                 int width, int height);
void           gdk_web_surface_frame_shown      (GdkSurface *surface);

/* the page: library.js */
void gdk_web_js_surface_new     (int id);
void gdk_web_js_surface_destroy (int id);
void gdk_web_js_surface_place   (int id, int x, int y, int width, int height, double scale);
void gdk_web_js_surface_show    (int id, int visible, int z);
void gdk_web_js_put_image       (int id, const guchar *data, int width, int height, int stride);
void gdk_web_js_cursor          (const char *css);
void gdk_web_js_copy            (const char *text);
void gdk_web_clipboard_changed (GdkClipboard *clipboard);
void gdk_web_js_request_frame   (void);
int  gdk_web_js_setting         (const char *name);
void gdk_web_js_gl_current      (int id);
void gdk_web_js_gl_present      (int id);
int  gdk_web_js_has_webgpu      (void);

G_END_DECLS
