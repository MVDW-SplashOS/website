#include "config.h"
#include "gdkprivate-web.h"
#include "gdkclipboard.h"

#include "gdkkeysprivate.h"
#include "gdkeventsprivate.h"
#include "gdkprivate.h"

GdkWebDisplay *gdk_web_display;

G_DEFINE_TYPE (GdkWebDisplay, gdk_web_display, GDK_TYPE_DISPLAY)

/* The keymap: a "keycode" is simply the keyval, the browser has already
 * applied the layout of the user. */
typedef GdkKeymap GdkWebKeymap;
typedef GdkKeymapClass GdkWebKeymapClass;
G_DEFINE_TYPE (GdkWebKeymap, gdk_web_keymap, GDK_TYPE_KEYMAP)

static PangoDirection
keymap_direction (GdkKeymap *keymap)
{
  return PANGO_DIRECTION_NEUTRAL;
}

static gboolean
keymap_false (GdkKeymap *keymap)
{
  return FALSE;
}

static gboolean
keymap_entries_for_keyval (GdkKeymap *keymap, guint keyval, GArray *result)
{
  GdkKeymapKey key = { keyval, 0, 0 };
  g_array_append_val (result, key);
  return TRUE;
}

static gboolean
keymap_entries_for_keycode (GdkKeymap *keymap, guint keycode, GdkKeymapKey **keys, guint **keyvals, int *n)
{
  if (n)
    *n = 1;
  if (keys)
    {
      *keys = g_new0 (GdkKeymapKey, 1);
      (*keys)->keycode = keycode;
    }
  if (keyvals)
    {
      *keyvals = g_new0 (guint, 1);
      (*keyvals)[0] = keycode;
    }
  return TRUE;
}

static guint
keymap_lookup (GdkKeymap *keymap, const GdkKeymapKey *key)
{
  return key->keycode;
}

static gboolean
keymap_translate (GdkKeymap *keymap, guint keycode, GdkModifierType state, int group,
                  guint *keyval, int *effective_group, int *level, GdkModifierType *consumed)
{
  if (keyval)
    *keyval = keycode;
  if (effective_group)
    *effective_group = 0;
  if (level)
    *level = 0;
  if (consumed)
    *consumed = 0;
  return TRUE;
}

static void
gdk_web_keymap_class_init (GdkWebKeymapClass *klass)
{
  klass->get_direction = keymap_direction;
  klass->have_bidi_layouts = keymap_false;
  klass->get_caps_lock_state = keymap_false;
  klass->get_num_lock_state = keymap_false;
  klass->get_scroll_lock_state = keymap_false;
  klass->get_entries_for_keyval = keymap_entries_for_keyval;
  klass->get_entries_for_keycode = keymap_entries_for_keycode;
  klass->lookup_key = keymap_lookup;
  klass->translate_keyboard_state = keymap_translate;
}

static void
gdk_web_keymap_init (GdkWebKeymap *keymap)
{
}

/* Events are put on the queue by gdkinput-web.c, this source hands them out. */
static gboolean
event_source_prepare (GSource *source, int *timeout)
{
  *timeout = -1;
  return _gdk_event_queue_find_first (GDK_DISPLAY (gdk_web_display)) != NULL;
}

static gboolean
event_source_check (GSource *source)
{
  return _gdk_event_queue_find_first (GDK_DISPLAY (gdk_web_display)) != NULL;
}

static gboolean
event_source_dispatch (GSource *source, GSourceFunc callback, gpointer data)
{
  GdkEvent *event = gdk_display_get_event (GDK_DISPLAY (gdk_web_display));

  if (event)
    {
      _gdk_event_emit (event);
      gdk_event_unref (event);
    }
  return G_SOURCE_CONTINUE;
}

static GSourceFuncs event_source_funcs = { event_source_prepare, event_source_check, event_source_dispatch };

static const char *
display_get_name (GdkDisplay *display)
{
  return "web";
}

static void
display_nothing (GdkDisplay *display)
{
}

static gulong
display_get_next_serial (GdkDisplay *display)
{
  return GDK_WEB_DISPLAY (display)->serial + 1;
}

static void
display_notify_startup_complete (GdkDisplay *display, const char *id)
{
}

static GdkKeymap *
display_get_keymap (GdkDisplay *display)
{
  GdkWebDisplay *self = GDK_WEB_DISPLAY (display);

  if (!self->keymap)
    {
      self->keymap = g_object_new (gdk_web_keymap_get_type (), NULL);
      self->keymap->display = display;
    }
  return self->keymap;
}

static GListModel *
display_get_monitors (GdkDisplay *display)
{
  return G_LIST_MODEL (GDK_WEB_DISPLAY (display)->monitors);
}

static gboolean
display_get_setting (GdkDisplay *display, const char *name, GValue *value)
{
  if (g_str_equal (name, "gtk-decoration-layout"))
    g_value_set_string (value, ":");     /* a page has no window buttons */
  else if (g_str_equal (name, "gtk-font-name"))
    g_value_set_string (value, "Adwaita Sans 11");
  else if (g_str_equal (name, "gtk-xft-dpi"))
    g_value_set_int (value, 96 * 1024);
  else if (g_str_equal (name, "gtk-enable-animations"))
    g_value_set_boolean (value, !gdk_web_js_setting ("reduced-motion"));
  else if (g_str_equal (name, "gtk-icon-theme-name"))
    g_value_set_string (value, "Adwaita");
  else
    return FALSE;
  return TRUE;
}

static GdkGLContext *
display_init_gl (GdkDisplay *display, GError **error)
{
  if (!gdk_web_js_has_webgpu ())
    {
      g_set_error_literal (error, GDK_GL_ERROR, GDK_GL_ERROR_NOT_AVAILABLE, "This browser has no WebGPU");
      return NULL;
    }
  if (!gdk_gl_backend_can_be_used (GDK_GL_EGL, error))
    return NULL;
  gdk_gl_backend_use (GDK_GL_EGL);
  return g_object_new (gdk_web_gl_context_get_type (), "display", display, NULL);
}

static void
gdk_web_display_class_init (GdkWebDisplayClass *klass)
{
  GdkDisplayClass *display_class = GDK_DISPLAY_CLASS (klass);

  display_class->toplevel_type = gdk_web_toplevel_get_type ();
  display_class->popup_type = gdk_web_popup_get_type ();
  display_class->cairo_context_type = gdk_web_cairo_context_get_type ();
  display_class->get_name = display_get_name;
  display_class->beep = display_nothing;
  display_class->sync = display_nothing;
  display_class->flush = display_nothing;
  display_class->queue_events = display_nothing;
  display_class->get_next_serial = display_get_next_serial;
  display_class->notify_startup_complete = display_notify_startup_complete;
  display_class->get_keymap = display_get_keymap;
  display_class->init_gl = display_init_gl;
  display_class->get_monitors = display_get_monitors;
  display_class->get_setting = display_get_setting;
}

static void
gdk_web_display_init (GdkWebDisplay *self)
{
  GdkDisplay *display = GDK_DISPLAY (self);

  gdk_display_set_input_shapes (display, TRUE);
  gdk_display_set_composited (display, TRUE);
  gdk_display_set_rgba (display, TRUE);

  self->scale = 1;
  self->monitor = gdk_monitor_new (display);
  gdk_monitor_set_manufacturer (self->monitor, "browser");
  gdk_monitor_set_connector (self->monitor, "web");
  gdk_monitor_set_geometry (self->monitor, &(GdkRectangle) { 0, 0, 1280, 800 });
  self->monitors = g_list_store_new (GDK_TYPE_MONITOR);
  g_list_store_append (self->monitors, self->monitor);
}

GdkDisplay *
_gdk_web_display_open (const char *name)
{
  if (gdk_web_display)
    return GDK_DISPLAY (gdk_web_display);

  gdk_web_display = g_object_new (gdk_web_display_get_type (), NULL);
  gdk_web_display_add_devices (gdk_web_display);

  gdk_web_display->event_source = g_source_new (&event_source_funcs, sizeof (GSource));
  g_source_set_static_name (gdk_web_display->event_source, "GDK Web Event source");
  g_source_set_priority (gdk_web_display->event_source, GDK_PRIORITY_EVENTS);
  g_source_attach (gdk_web_display->event_source, NULL);

  g_signal_connect (gdk_display_get_clipboard (GDK_DISPLAY (gdk_web_display)), "changed", G_CALLBACK (gdk_web_clipboard_changed), NULL);
  g_signal_emit_by_name (gdk_web_display, "opened");
  return GDK_DISPLAY (gdk_web_display);
}
