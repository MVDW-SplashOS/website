/* What the page calls: input, size, frames and the main loop. */
#include "config.h"
#include "gdkprivate-web.h"
#include "gdkclipboard.h"

#include "gdkcursor.h"
#include "gdkkeysyms.h"
#include "gdkdeviceprivate.h"
#include "gdkeventsprivate.h"
#include "gdkprivate.h"
#include "gdkseatdefaultprivate.h"
#include "gdktoplevelprivate.h"

#include <emscripten.h>
#include <string.h>

GList *gdk_web_all_surfaces (void);

/* {{{ Devices */

typedef struct { GdkDevice parent_instance; } GdkWebDevice;
typedef struct { GdkDeviceClass parent_class; } GdkWebDeviceClass;
G_DEFINE_TYPE (GdkWebDevice, gdk_web_device, GDK_TYPE_DEVICE)

static void
device_set_cursor (GdkDevice *device, GdkSurface *surface, GdkCursor *cursor)
{
  const char *name = NULL;

  while (cursor && !(name = gdk_cursor_get_name (cursor)))
    cursor = gdk_cursor_get_fallback (cursor);
  gdk_web_js_cursor (name ? name : "default");  /* GTK uses the names of CSS */
}

static GdkGrabStatus
device_grab (GdkDevice *device, GdkSurface *surface, gboolean owner_events, GdkEventMask mask,
             GdkSurface *confine_to, GdkCursor *cursor, guint32 time)
{
  return GDK_GRAB_SUCCESS;
}

static void
device_ungrab (GdkDevice *device, guint32 time)
{
  GdkDeviceGrabInfo *grab = _gdk_display_get_last_device_grab (GDK_DISPLAY (gdk_web_display), device);

  if (grab)
    grab->serial_end = gdk_web_display->serial;
  gdk_web_display_queue_crossing (gdk_web_display);
}

/* the surface of ours at x, y of the page */
static GdkSurface *
surface_at (double x, double y)
{
  for (GList *l = g_list_last (gdk_web_display->surfaces); l; l = l->prev)
    {
      GdkSurface *surface = l->data;
      double sx = x - GDK_WEB_SURFACE (surface)->root_x, sy = y - GDK_WEB_SURFACE (surface)->root_y;

      if (sx >= 0 && sy >= 0 && sx < surface->width && sy < surface->height &&
          (!surface->input_region || cairo_region_contains_point (surface->input_region, sx, sy)))
        return surface;
    }
  return NULL;
}

static GdkSurface *
device_surface_at (GdkDevice *device, double *x, double *y, GdkModifierType *mask)
{
  GdkWebDisplay *display = gdk_web_display;
  GdkSurface *surface = display->pointer_present ? surface_at (display->x, display->y) : NULL;

  *x = display->x - (surface ? GDK_WEB_SURFACE (surface)->root_x : 0);
  *y = display->y - (surface ? GDK_WEB_SURFACE (surface)->root_y : 0);
  if (mask)
    *mask = display->state;
  return surface;
}

static void
gdk_web_device_class_init (GdkWebDeviceClass *klass)
{
  GdkDeviceClass *device_class = GDK_DEVICE_CLASS (klass);

  device_class->set_surface_cursor = device_set_cursor;
  device_class->grab = device_grab;
  device_class->ungrab = device_ungrab;
  device_class->surface_at_position = device_surface_at;
}

static void
gdk_web_device_init (GdkWebDevice *self)
{
  _gdk_device_add_axis (GDK_DEVICE (self), GDK_AXIS_X, 0, 0, 1);
  _gdk_device_add_axis (GDK_DEVICE (self), GDK_AXIS_Y, 0, 0, 1);
}

static GdkDevice *
new_device (const char *name, GdkInputSource source)
{
  return g_object_new (gdk_web_device_get_type (),
                       "name", name,
                       "source", source,
                       "has-cursor", source == GDK_SOURCE_MOUSE,
                       "display", gdk_web_display,
                       NULL);
}

void
gdk_web_display_add_devices (GdkWebDisplay *self)
{
  GdkDevice *pointer = new_device ("Pointer", GDK_SOURCE_MOUSE);
  GdkDevice *keyboard = new_device ("Keyboard", GDK_SOURCE_KEYBOARD);
  GdkDevice *touch = new_device ("Touchscreen", GDK_SOURCE_TOUCHSCREEN);
  GdkSeat *seat;

  self->core_pointer = new_device ("Core Pointer", GDK_SOURCE_MOUSE);
  self->core_keyboard = new_device ("Core Keyboard", GDK_SOURCE_KEYBOARD);
  _gdk_device_set_associated_device (self->core_pointer, self->core_keyboard);
  _gdk_device_set_associated_device (self->core_keyboard, self->core_pointer);
  _gdk_device_set_associated_device (pointer, self->core_pointer);
  _gdk_device_set_associated_device (keyboard, self->core_keyboard);
  _gdk_device_set_associated_device (touch, self->core_pointer);
  _gdk_device_add_physical_device (self->core_pointer, touch);

  seat = gdk_seat_default_new_for_logical_pair (self->core_pointer, self->core_keyboard);
  gdk_display_add_seat (GDK_DISPLAY (self), seat);
  gdk_seat_default_add_physical_device (GDK_SEAT_DEFAULT (seat), pointer);
  gdk_seat_default_add_physical_device (GDK_SEAT_DEFAULT (seat), keyboard);
  gdk_seat_default_add_physical_device (GDK_SEAT_DEFAULT (seat), touch);
  g_object_unref (seat);
}

/* }}} */
/* {{{ Sending events */

static guint32 now;

static void
send (GdkEvent *event)
{
  GdkDisplay *display = GDK_DISPLAY (gdk_web_display);
  GList *node = _gdk_event_queue_append (display, event);

  _gdk_windowing_got_event (display, node, event, gdk_web_display->serial);
}

static void
begin_input (guint32 time)
{
  now = time;
  gdk_web_display->serial++;
  _gdk_display_device_grab_update (GDK_DISPLAY (gdk_web_display), gdk_web_display->core_pointer, gdk_web_display->serial);
}

/* the grab that is in effect; an ended one can still be on the list */
static GdkSurface *
grab_surface (gboolean *owner_events, gboolean *implicit)
{
  GdkDeviceGrabInfo *grab = _gdk_display_has_device_grab (GDK_DISPLAY (gdk_web_display),
                                                          gdk_web_display->core_pointer,
                                                          gdk_web_display->serial);
  if (!grab)
    return NULL;
  *owner_events = grab->owner_events;
  *implicit = grab->implicit;
  return grab->surface;
}

/* who gets a pointer event: the grab, or what is under the pointer */
static GdkSurface *
event_surface (void)
{
  gboolean owner_events, implicit;
  GdkSurface *under = gdk_web_display->pointer_present ? surface_at (gdk_web_display->x, gdk_web_display->y) : NULL;
  GdkSurface *grab = grab_surface (&owner_events, &implicit);

  if (!grab)
    return under;
  return owner_events && under ? under : grab;
}

static void
crossing (GdkEventType type, GdkSurface *surface)
{
  send (gdk_crossing_event_new (type, surface, gdk_web_display->core_pointer, now, gdk_web_display->state,
                                gdk_web_display->x - GDK_WEB_SURFACE (surface)->root_x,
                                gdk_web_display->y - GDK_WEB_SURFACE (surface)->root_y,
                                GDK_CROSSING_NORMAL, GDK_NOTIFY_NONLINEAR));
}

/* sends the enter and leave events that belong to where the pointer is now */
static void
update_crossing (void)
{
  GdkWebDisplay *display = gdk_web_display;
  gboolean owner_events, implicit = FALSE;
  GdkSurface *under, *old = display->pointer_surface;

  if (grab_surface (&owner_events, &implicit) && implicit)
    return;     /* a button is down: nothing changes until it is released */

  under = display->pointer_present ? surface_at (display->x, display->y) : NULL;
  if (under == old)
    return;
  display->pointer_surface = under;
  if (old)
    crossing (GDK_LEAVE_NOTIFY, old);
  if (under)
    crossing (GDK_ENTER_NOTIFY, under);
}

static gboolean
crossing_idle (gpointer data)
{
  gdk_web_display->crossing_id = 0;
  begin_input (now);
  update_crossing ();
  return G_SOURCE_REMOVE;
}

/* surfaces moved below a pointer that did not */
void
gdk_web_display_queue_crossing (GdkWebDisplay *self)
{
  if (!self->crossing_id)
    self->crossing_id = g_idle_add (crossing_idle, NULL);
}

void
gdk_web_display_set_focus (GdkWebDisplay *self, GdkSurface *surface)
{
  if (self->focus == surface)
    return;
  self->serial++;
  if (self->focus)
    send (gdk_focus_event_new (self->focus, self->core_keyboard, FALSE));
  self->focus = surface;
  if (surface)
    send (gdk_focus_event_new (surface, self->core_keyboard, TRUE));
}

void
gdk_web_display_forget_surface (GdkWebDisplay *self, GdkSurface *surface)
{
  self->surfaces = g_list_remove (self->surfaces, surface);
  if (self->pointer_surface == surface)
    self->pointer_surface = NULL;
  if (self->drag_surface == surface)
    self->drag_surface = NULL;
  if (self->focus == surface)
    {
      self->focus = NULL;
      for (GList *l = g_list_last (self->surfaces); l; l = l->prev)
        if (GDK_IS_TOPLEVEL (l->data))
          {
            gdk_web_display_set_focus (self, l->data);
            break;
          }
    }
  gdk_web_display_queue_crossing (self);
}

/* }}} */
/* {{{ Called by the page */

static gboolean
drag_window (gboolean release)
{
  GdkWebDisplay *display = gdk_web_display;
  GdkSurface *surface = display->drag_surface;
  GdkRectangle r = display->drag_start;
  int dx = display->x - display->drag_x, dy = display->y - display->drag_y;

  if (!surface)
    return FALSE;

  if (display->drag_resize)
    {
      GdkWebSurface *web = GDK_WEB_SURFACE (surface);
      GdkSurfaceEdge edge = display->drag_edge;
      gboolean west = edge == GDK_SURFACE_EDGE_WEST || edge == GDK_SURFACE_EDGE_NORTH_WEST || edge == GDK_SURFACE_EDGE_SOUTH_WEST;
      gboolean east = edge == GDK_SURFACE_EDGE_EAST || edge == GDK_SURFACE_EDGE_NORTH_EAST || edge == GDK_SURFACE_EDGE_SOUTH_EAST;
      gboolean north = edge == GDK_SURFACE_EDGE_NORTH || edge == GDK_SURFACE_EDGE_NORTH_WEST || edge == GDK_SURFACE_EDGE_NORTH_EAST;
      gboolean south = edge == GDK_SURFACE_EDGE_SOUTH || edge == GDK_SURFACE_EDGE_SOUTH_WEST || edge == GDK_SURFACE_EDGE_SOUTH_EAST;
      int width = MAX (r.width + (east ? dx : west ? -dx : 0), web->min_width);
      int height = MAX (r.height + (south ? dy : north ? -dy : 0), web->min_height);

      if (west)
        r.x += r.width - width;
      if (north)
        r.y += r.height - height;
      r.width = width;
      r.height = height;
    }
  else
    {
      r.x += dx;
      r.y += dy;
    }
  gdk_web_surface_move_resize (surface, r.x, r.y, r.width, r.height);
  if (release)
    display->drag_surface = NULL;
  return TRUE;
}

/* type: 0 moved, 1 pressed, 2 released, 3 left the page */
EMSCRIPTEN_KEEPALIVE void
gdk_web_pointer (int type, double x, double y, int button, int state, guint32 time)
{
  GdkWebDisplay *display = gdk_web_display;
  GdkSurface *surface;

  begin_input (time);
  display->x = x;
  display->y = y;
  display->state = state;
  display->pointer_present = type != 3;

  if (drag_window (type == 2) && type != 2)
    return;

  if (type != 2)
    update_crossing ();

  surface = event_surface ();
  if (surface && type != 3)
    {
      x -= GDK_WEB_SURFACE (surface)->root_x;
      y -= GDK_WEB_SURFACE (surface)->root_y;

      if (type == 0)
        send (gdk_motion_event_new (surface, display->core_pointer, NULL, time, state, x, y, NULL));
      else
        send (gdk_button_event_new (type == 1 ? GDK_BUTTON_PRESS : GDK_BUTTON_RELEASE, surface,
                                    display->core_pointer, NULL, time, state, button, x, y, NULL));
      if (type == 1)
        {
          GdkSurface *toplevel = surface;
          while (toplevel->parent)
            toplevel = toplevel->parent;
          if (GDK_IS_TOPLEVEL (toplevel) && toplevel != display->focus)
            gdk_toplevel_focus (GDK_TOPLEVEL (toplevel), time);
        }
    }
  if (type == 2)
    {
      display->state &= ~(GDK_BUTTON1_MASK << (button - 1));
      update_crossing ();
    }
}

static GHashTable *touches;     /* id -> surface it began on */
static int first_touch;

/* type: 0 begin, 1 update, 2 end, 3 cancel */
EMSCRIPTEN_KEEPALIVE void
gdk_web_touch (int type, int id, double x, double y, int state, guint32 time)
{
  static const GdkEventType types[] = { GDK_TOUCH_BEGIN, GDK_TOUCH_UPDATE, GDK_TOUCH_END, GDK_TOUCH_CANCEL };
  GdkWebDisplay *display = gdk_web_display;
  GdkSurface *surface;

  begin_input (time);
  if (!touches)
    touches = g_hash_table_new (NULL, NULL);
  if (type == 0 && g_hash_table_size (touches) == 0)
    first_touch = id;

  if (id == first_touch)
    {
      display->x = x;
      display->y = y;
      if (type && drag_window (type >= 2) && type < 2)
        return;
    }

  if (type == 0)
    {
      gboolean owner_events = TRUE, implicit;
      GdkSurface *grab = grab_surface (&owner_events, &implicit);

      surface = surface_at (x, y);
      if (grab && (!surface || !owner_events))
        surface = grab;
      if (!surface)
        return;
      g_hash_table_insert (touches, GINT_TO_POINTER (id), surface);
    }
  else
    surface = g_hash_table_lookup (touches, GINT_TO_POINTER (id));

  if (surface && g_list_find (display->surfaces, surface))
    send (gdk_touch_event_new (types[type], GINT_TO_POINTER (id), surface, display->core_pointer, time,
                               state | (type < 2 ? GDK_BUTTON1_MASK : 0),
                               x - GDK_WEB_SURFACE (surface)->root_x, y - GDK_WEB_SURFACE (surface)->root_y,
                               NULL, id == first_touch));
  if (type >= 2)
    g_hash_table_remove (touches, GINT_TO_POINTER (id));
}

EMSCRIPTEN_KEEPALIVE void
gdk_web_scroll (double dx, double dy, int stop, int state, guint32 time)
{
  GdkSurface *surface;

  begin_input (time);
  surface = event_surface ();
  if (surface)
    send (gdk_scroll_event_new (surface, gdk_web_display->core_pointer, NULL, time, state,
                                dx, dy, stop, GDK_SCROLL_UNIT_SURFACE));
}

/* key: what KeyboardEvent.key says. Returns whether the key is known. */
EMSCRIPTEN_KEEPALIVE int
gdk_web_key (int press, const char *key, int keypad, int state, guint32 time)
{
  static const struct { const char *web; guint keyval, keypad; } names[] = {
    { "ArrowLeft", GDK_KEY_Left, GDK_KEY_KP_Left }, { "ArrowRight", GDK_KEY_Right, GDK_KEY_KP_Right },
    { "ArrowUp", GDK_KEY_Up, GDK_KEY_KP_Up }, { "ArrowDown", GDK_KEY_Down, GDK_KEY_KP_Down },
    { "Enter", GDK_KEY_Return, GDK_KEY_KP_Enter }, { "Backspace", GDK_KEY_BackSpace },
    { "PageUp", GDK_KEY_Page_Up, GDK_KEY_KP_Page_Up }, { "PageDown", GDK_KEY_Page_Down, GDK_KEY_KP_Page_Down },
    { "Shift", GDK_KEY_Shift_L }, { "Control", GDK_KEY_Control_L }, { "Alt", GDK_KEY_Alt_L },
    { "Meta", GDK_KEY_Super_L }, { "AltGraph", GDK_KEY_ISO_Level3_Shift }, { "CapsLock", GDK_KEY_Caps_Lock },
    { "ContextMenu", GDK_KEY_Menu },
  };
  GdkWebDisplay *display = gdk_web_display;
  GdkTranslatedKey translated = { 0, };
  guint keyval = GDK_KEY_VoidSymbol;

  begin_input (time);
  for (guint i = 0; i < G_N_ELEMENTS (names); i++)
    if (g_str_equal (key, names[i].web))
      keyval = keypad && names[i].keypad ? names[i].keypad : names[i].keyval;
  if (keyval == GDK_KEY_VoidSymbol && g_utf8_strlen (key, -1) == 1)
    keyval = gdk_unicode_to_keyval (g_utf8_get_char (key));
  if (keyval == GDK_KEY_VoidSymbol)     /* Escape, Tab, Home, F5, ...: the same name */
    keyval = gdk_keyval_from_name (key);
  if (keyval == GDK_KEY_Tab && (state & GDK_SHIFT_MASK))
    keyval = GDK_KEY_ISO_Left_Tab;
  if (keyval == GDK_KEY_VoidSymbol || !display->focus)
    return FALSE;

  translated.keyval = keyval;
  send (gdk_key_event_new (press ? GDK_KEY_PRESS : GDK_KEY_RELEASE, display->focus, display->core_keyboard,
                           time, keyval, state, FALSE, &translated, &translated, NULL));
  return TRUE;
}

/* {{{ Clipboard: the text of the page's, at the moment of a paste, and ours goes there */

static gboolean pasting;

static void
copied (GObject *clipboard, GAsyncResult *result, gpointer data)
{
  g_autofree char *text = gdk_clipboard_read_text_finish (GDK_CLIPBOARD (clipboard), result, NULL);

  if (text)
    gdk_web_js_copy (text);
}

void
gdk_web_clipboard_changed (GdkClipboard *clipboard)
{
  if (!pasting && gdk_clipboard_is_local (clipboard))
    gdk_clipboard_read_text_async (clipboard, NULL, copied, NULL);
}

EMSCRIPTEN_KEEPALIVE void
gdk_web_paste (const char *text)
{
  pasting = TRUE;
  gdk_clipboard_set_text (gdk_display_get_clipboard (GDK_DISPLAY (gdk_web_display)), text);
  pasting = FALSE;
}

/* }}} */

EMSCRIPTEN_KEEPALIVE void
gdk_web_resize (int width, int height, double scale)
{
  GdkWebDisplay *display = gdk_web_display;
  gboolean new_scale = scale != display->scale;

  gdk_monitor_set_geometry (display->monitor, &(GdkRectangle) { 0, 0, width, height });
  gdk_monitor_set_physical_size (display->monitor, width * 25.4 / 96, height * 25.4 / 96);
  gdk_monitor_set_scale (display->monitor, scale);
  display->scale = scale;

  for (GList *l = gdk_web_all_surfaces (); l; l = l->next)
    {
      GdkSurface *surface = l->data;

      if (GDK_WEB_SURFACE (surface)->maximized)
        gdk_web_surface_move_resize (surface, 0, 0, width, height);
      else
        {
          GDK_WEB_SURFACE (surface)->computed_width = 0;        /* place it again */
          gdk_surface_request_layout (surface);
        }
      if (new_scale)
        {
          gdk_web_surface_move_resize (surface, surface->x, surface->y, surface->width, surface->height);
          g_object_notify (G_OBJECT (surface), "scale-factor");
          g_object_notify (G_OBJECT (surface), "scale");
          gdk_surface_invalidate_rect (surface, NULL);
        }
    }
}

/* the browser is about to show the next frame */
EMSCRIPTEN_KEEPALIVE void
gdk_web_frame (void)
{
  GList *surfaces = g_list_copy_deep (gdk_web_all_surfaces (), (GCopyFunc) (void *) g_object_ref, NULL);

  for (GList *l = surfaces; l; l = l->next)
    if (!GDK_SURFACE_DESTROYED (l->data))
      gdk_web_surface_frame_shown (l->data);
  g_list_free_full (surfaces, g_object_unref);
}

/* Runs the main loop for at most @budget ms and returns after how many ms it
 * has to run again; -1 for not until something happens. */
EMSCRIPTEN_KEEPALIVE int
gdk_web_iterate (int budget)
{
  GMainContext *context = g_main_context_default ();
  gint64 end = g_get_monotonic_time () + budget * 1000;
  GPollFD fds[16];
  int priority, timeout, n;

  if (!g_main_context_acquire (context))
    return 0;
  do
    {
      g_main_context_prepare (context, &priority);
      n = MIN (g_main_context_query (context, priority, &timeout, fds, G_N_ELEMENTS (fds)), (int) G_N_ELEMENTS (fds));
      for (int i = 0; i < n; i++)
        fds[i].revents = 0;
      if (timeout != 0)
        break;
      if (g_main_context_check (context, priority, fds, n))
        g_main_context_dispatch (context);
    }
  while (g_get_monotonic_time () < end);
  g_main_context_release (context);
  return timeout;
}

/* }}} */
