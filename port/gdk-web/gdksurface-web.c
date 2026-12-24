#include "config.h"
#include "gdkprivate-web.h"

#include "gdkdeviceprivate.h"
#include "gdkdragsurfaceprivate.h"
#include "gdkframeclockidleprivate.h"
#include "gdkpopupprivate.h"
#include "gdkseatprivate.h"
#include "gdktoplevelprivate.h"
#include "gdktoplevelsizeprivate.h"

G_DEFINE_TYPE (GdkWebSurface, gdk_web_surface, GDK_TYPE_SURFACE)

/* {{{ Position on the page */

static void
place (GdkSurface *surface)
{
  GdkWebSurface *self = GDK_WEB_SURFACE (surface);

  /* a popup stays in the list of its parent for as long as somebody refers to it */
  if (GDK_SURFACE_DESTROYED (surface))
    return;
  self->root_x = surface->x;
  self->root_y = surface->y;
  if (surface->parent)
    {
      self->root_x += GDK_WEB_SURFACE (surface->parent)->root_x;
      self->root_y += GDK_WEB_SURFACE (surface->parent)->root_y;
    }
  gdk_web_js_surface_place (self->id, self->root_x, self->root_y,
                            surface->width, surface->height, gdk_web_display->scale);

  for (GList *l = surface->children; l; l = l->next)
    place (l->data);
}

void
gdk_web_surface_move_resize (GdkSurface *surface,
                             int         x,
                             int         y,
                             int         width,
                             int         height)
{
  gboolean resized;

  width = MAX (width, 1);
  height = MAX (height, 1);
  resized = width != surface->width || height != surface->height;

  surface->x = x;
  surface->y = y;
  surface->width = width;
  surface->height = height;
  place (surface);

  if (resized)
    {
      _gdk_surface_update_size (surface);
      gdk_surface_request_layout (surface);
      gdk_surface_invalidate_rect (surface, NULL);
    }
  gdk_web_display_queue_crossing (gdk_web_display);
}

static void
restack (void)
{
  int z = 0;

  for (GList *l = gdk_web_display->surfaces; l; l = l->next)
    gdk_web_js_surface_show (GDK_WEB_SURFACE (l->data)->id, TRUE, z++);
}

/* a surface goes on top of all others, its popups on top of that */
static void
raise_surface (GdkSurface *surface)
{
  GdkWebDisplay *display = gdk_web_display;

  display->surfaces = g_list_append (g_list_remove (display->surfaces, surface), surface);
  for (GList *l = g_list_last (surface->children); l; l = l->prev)
    if (g_list_find (display->surfaces, l->data))
      raise_surface (l->data);
}

static void
show (GdkSurface *surface)
{
  gboolean was_mapped = GDK_SURFACE_IS_MAPPED (surface);

  if (surface->destroyed)
    return;
  if (!was_mapped)
    gdk_surface_set_is_mapped (surface, TRUE);
  raise_surface (surface);
  restack ();
  if (!was_mapped)
    gdk_surface_invalidate_rect (surface, NULL);
  gdk_web_display_queue_crossing (gdk_web_display);
}

static void
end_grabs (GdkSurface *surface)
{
  GdkDisplay *display = GDK_DISPLAY (gdk_web_display);

  _gdk_display_end_device_grab (display, gdk_web_display->core_pointer, gdk_web_display->serial, surface, TRUE);
  _gdk_display_end_device_grab (display, gdk_web_display->core_keyboard, gdk_web_display->serial, surface, TRUE);
}

static void
web_hide (GdkSurface *surface)
{
  end_grabs (surface);
  gdk_web_display_forget_surface (gdk_web_display, surface);
  gdk_web_js_surface_show (GDK_WEB_SURFACE (surface)->id, FALSE, 0);
  _gdk_surface_clear_update_area (surface);
}

/* }}} */
/* {{{ Frames: the clock waits until the browser has shown the last one */

static void
after_paint (GdkFrameClock *clock, GdkSurface *surface)
{
  GdkWebSurface *self = GDK_WEB_SURFACE (surface);

  if (self->waiting)
    return;
  self->waiting = TRUE;
  gdk_surface_freeze_updates (surface);
  gdk_web_js_request_frame ();
}

void
gdk_web_surface_frame_shown (GdkSurface *surface)
{
  GdkWebSurface *self = GDK_WEB_SURFACE (surface);
  GdkFrameClock *clock = gdk_surface_get_frame_clock (surface);
  GdkFrameTimings *timings;

  if (!self->waiting)
    return;
  self->waiting = FALSE;

  timings = clock ? gdk_frame_clock_get_current_timings (clock) : NULL;
  if (timings && !timings->complete)
    {
      timings->presentation_time = g_get_monotonic_time ();
      timings->refresh_interval = 16667;
      timings->complete = TRUE;
    }
  gdk_surface_thaw_updates (surface);
}

/* }}} */
/* {{{ GdkSurface */

static int last_id;
static GList *all;

GList *gdk_web_all_surfaces (void);
GList *
gdk_web_all_surfaces (void)
{
  return all;
}

static void
web_constructed (GObject *object)
{
  GdkSurface *surface = GDK_SURFACE (object);
  GdkWebSurface *self = GDK_WEB_SURFACE (object);

  self->id = ++last_id;
  gdk_web_js_surface_new (self->id);
  surface->width = surface->height = 1;

  G_OBJECT_CLASS (gdk_web_surface_parent_class)->constructed (object);

  all = g_list_prepend (all, surface);
  g_signal_connect (gdk_surface_get_frame_clock (surface), "after-paint", G_CALLBACK (after_paint), surface);
}

static void
web_destroy (GdkSurface *surface, gboolean foreign)
{
  g_signal_handlers_disconnect_by_func (gdk_surface_get_frame_clock (surface), after_paint, surface);
  if (GDK_WEB_SURFACE (surface)->waiting)
    {
      GDK_WEB_SURFACE (surface)->waiting = FALSE;
      gdk_surface_thaw_updates (surface);
    }
  all = g_list_remove (all, surface);
  end_grabs (surface);
  gdk_web_display_forget_surface (gdk_web_display, surface);
  gdk_web_js_surface_destroy (GDK_WEB_SURFACE (surface)->id);
}

static void
web_destroy_notify (GdkSurface *surface)
{
  if (!GDK_SURFACE_DESTROYED (surface))
    _gdk_surface_destroy (surface, TRUE);
}

static void
web_get_geometry (GdkSurface *surface, int *x, int *y, int *width, int *height)
{
  if (x)
    *x = surface->x;
  if (y)
    *y = surface->y;
  if (width)
    *width = surface->width;
  if (height)
    *height = surface->height;
}

static void
web_get_root_coords (GdkSurface *surface, int x, int y, int *root_x, int *root_y)
{
  if (root_x)
    *root_x = x + GDK_WEB_SURFACE (surface)->root_x;
  if (root_y)
    *root_y = y + GDK_WEB_SURFACE (surface)->root_y;
}

static gboolean
web_get_device_state (GdkSurface *surface, GdkDevice *device, double *x, double *y, GdkModifierType *mask)
{
  if (GDK_SURFACE_DESTROYED (surface))
    return FALSE;

  *x = gdk_web_display->x - GDK_WEB_SURFACE (surface)->root_x;
  *y = gdk_web_display->y - GDK_WEB_SURFACE (surface)->root_y;
  *mask = gdk_web_display->state;
  return *x >= 0 && *y >= 0 && *x < surface->width && *y < surface->height;
}

static void
web_set_input_region (GdkSurface *surface, cairo_region_t *region)
{
  gdk_web_display_queue_crossing (gdk_web_display);
}

static double
web_get_scale (GdkSurface *surface)
{
  return gdk_web_display->scale;
}

static GdkDrag *
web_drag_begin (GdkSurface         *surface,
                GdkDevice          *device,
                GdkContentProvider *content,
                GdkDragAction       actions,
                double              dx,
                double              dy)
{
  return NULL;  /* no drag and drop */
}

static void
compute_toplevel_size (GdkSurface *surface)
{
  GdkWebSurface *self = GDK_WEB_SURFACE (surface);
  GdkRectangle bounds;
  GdkToplevelSize size;
  int width, height, x, y;

  gdk_monitor_get_geometry (gdk_web_display->monitor, &bounds);
  gdk_toplevel_size_init (&size, bounds.width, bounds.height);
  gdk_toplevel_notify_compute_size (GDK_TOPLEVEL (surface), &size);

  self->min_width = size.min_width;
  self->min_height = size.min_height;
  if (size.shadow.is_valid)
    {
      self->shadow_left = size.shadow.left;
      self->shadow_right = size.shadow.right;
      self->shadow_top = size.shadow.top;
      self->shadow_bottom = size.shadow.bottom;
    }

  if (self->maximized)
    {
      gdk_web_surface_move_resize (surface, 0, 0, bounds.width, bounds.height);
      return;
    }

  width = MAX (size.width, size.min_width);
  height = MAX (size.height, size.min_height);
  if (width == self->computed_width && height == self->computed_height)
    return;
  self->computed_width = width;
  self->computed_height = height;

  x = surface->x;
  y = surface->y;
  if (!self->placed)
    {
      x = MAX ((bounds.width - width) / 2, -self->shadow_left);
      y = MAX ((bounds.height - height) / 2, -self->shadow_top);
    }
  gdk_web_surface_move_resize (surface, x, y, width, height);
}

static gboolean
web_compute_size (GdkSurface *surface)
{
  if (GDK_IS_TOPLEVEL (surface))
    compute_toplevel_size (surface);
  return FALSE;
}

static void
gdk_web_surface_class_init (GdkWebSurfaceClass *klass)
{
  GdkSurfaceClass *surface_class = GDK_SURFACE_CLASS (klass);

  G_OBJECT_CLASS (klass)->constructed = web_constructed;

  surface_class->hide = web_hide;
  surface_class->get_geometry = web_get_geometry;
  surface_class->get_root_coords = web_get_root_coords;
  surface_class->get_device_state = web_get_device_state;
  surface_class->set_input_region = web_set_input_region;
  surface_class->destroy = web_destroy;
  surface_class->destroy_notify = web_destroy_notify;
  surface_class->drag_begin = web_drag_begin;
  surface_class->get_scale = web_get_scale;
  surface_class->compute_size = web_compute_size;
}

static void
gdk_web_surface_init (GdkWebSurface *self)
{
}

static void
own_frame_clock (GdkSurface *surface)
{
  GdkFrameClock *clock = _gdk_frame_clock_idle_new ();

  gdk_surface_set_frame_clock (surface, clock);
  g_object_unref (clock);
}

/* }}} */
/* {{{ Popups */

typedef struct { GdkWebSurface parent_instance; } GdkWebPopup;
typedef struct { GdkWebSurfaceClass parent_class; } GdkWebPopupClass;

static void popup_iface_init (GdkPopupInterface *iface);
G_DEFINE_TYPE_WITH_CODE (GdkWebPopup, gdk_web_popup, gdk_web_surface_get_type (),
                         G_IMPLEMENT_INTERFACE (GDK_TYPE_POPUP, popup_iface_init))

static void
popup_constructed (GObject *object)
{
  GdkSurface *surface = GDK_SURFACE (object);

  gdk_surface_set_frame_clock (surface, gdk_surface_get_frame_clock (surface->parent));
  G_OBJECT_CLASS (gdk_web_popup_parent_class)->constructed (object);
}

static void
popup_get_property (GObject *object, guint id, GValue *value, GParamSpec *pspec)
{
  GdkSurface *surface = GDK_SURFACE (object);

  if (id == 1 + GDK_POPUP_PROP_PARENT)
    g_value_set_object (value, surface->parent);
  else if (id == 1 + GDK_POPUP_PROP_AUTOHIDE)
    g_value_set_boolean (value, surface->autohide);
  else
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, id, pspec);
}

static void
popup_set_property (GObject *object, guint id, const GValue *value, GParamSpec *pspec)
{
  GdkSurface *surface = GDK_SURFACE (object);

  if (id == 1 + GDK_POPUP_PROP_PARENT)
    {
      surface->parent = g_value_dup_object (value);
      if (surface->parent != NULL)
        surface->parent->children = g_list_prepend (surface->parent->children, surface);
    }
  else if (id == 1 + GDK_POPUP_PROP_AUTOHIDE)
    surface->autohide = g_value_get_boolean (value);
  else
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, id, pspec);
}

static void
gdk_web_popup_class_init (GdkWebPopupClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->constructed = popup_constructed;
  object_class->get_property = popup_get_property;
  object_class->set_property = popup_set_property;
  gdk_popup_install_properties (object_class, 1);
}

static void
gdk_web_popup_init (GdkWebPopup *popup)
{
}

static void
show_grabbing (GdkSeat *seat, GdkSurface *surface, gpointer data)
{
  show (surface);
}

static gboolean
popup_present (GdkPopup *popup, int width, int height, GdkPopupLayout *layout)
{
  GdkSurface *surface = GDK_SURFACE (popup);
  GdkRectangle bounds, rect;

  /* the monitor is the page, with its corner at 0,0 */
  gdk_monitor_get_geometry (gdk_web_display->monitor, &bounds);
  gdk_surface_layout_popup_helper (surface, width, height, 0, 0, 0, 0,
                                   gdk_web_display->monitor, &bounds, layout, &rect);
  gdk_web_surface_move_resize (surface, rect.x, rect.y, rect.width, rect.height);

  if (GDK_SURFACE_IS_MAPPED (surface))
    return TRUE;

  if (surface->autohide)
    gdk_seat_grab (gdk_display_get_default_seat (surface->display), surface, GDK_SEAT_CAPABILITY_ALL,
                   TRUE, NULL, NULL, show_grabbing, NULL);
  else
    show (surface);
  return GDK_SURFACE_IS_MAPPED (surface);
}

static GdkGravity
popup_surface_anchor (GdkPopup *popup)
{
  return GDK_SURFACE (popup)->popup.surface_anchor;
}

static GdkGravity
popup_rect_anchor (GdkPopup *popup)
{
  return GDK_SURFACE (popup)->popup.rect_anchor;
}

static int
popup_x (GdkPopup *popup)
{
  return GDK_SURFACE (popup)->x;
}

static int
popup_y (GdkPopup *popup)
{
  return GDK_SURFACE (popup)->y;
}

static void
popup_iface_init (GdkPopupInterface *iface)
{
  iface->present = popup_present;
  iface->get_surface_anchor = popup_surface_anchor;
  iface->get_rect_anchor = popup_rect_anchor;
  iface->get_position_x = popup_x;
  iface->get_position_y = popup_y;
}

/* }}} */
/* {{{ Toplevels */

typedef struct { GdkWebSurface parent_instance; char *title; } GdkWebToplevel;
typedef struct { GdkWebSurfaceClass parent_class; } GdkWebToplevelClass;

static void toplevel_iface_init (GdkToplevelInterface *iface);
G_DEFINE_TYPE_WITH_CODE (GdkWebToplevel, gdk_web_toplevel, gdk_web_surface_get_type (),
                         G_IMPLEMENT_INTERFACE (GDK_TYPE_TOPLEVEL, toplevel_iface_init))

static void
toplevel_constructed (GObject *object)
{
  own_frame_clock (GDK_SURFACE (object));
  G_OBJECT_CLASS (gdk_web_toplevel_parent_class)->constructed (object);
}

static void
toplevel_finalize (GObject *object)
{
  g_free (((GdkWebToplevel *) object)->title);
  G_OBJECT_CLASS (gdk_web_toplevel_parent_class)->finalize (object);
}

static void
toplevel_set_property (GObject *object, guint id, const GValue *value, GParamSpec *pspec)
{
  GdkSurface *surface = GDK_SURFACE (object);
  GdkWebToplevel *self = (GdkWebToplevel *) object;

  switch (id - 1)
    {
    case GDK_TOPLEVEL_PROP_TITLE:
      g_free (self->title);
      self->title = g_value_dup_string (value);
      break;
    case GDK_TOPLEVEL_PROP_TRANSIENT_FOR:
      surface->transient_for = g_value_get_object (value);
      break;
    case GDK_TOPLEVEL_PROP_MODAL:
      surface->modal_hint = g_value_get_boolean (value);
      break;
    case GDK_TOPLEVEL_PROP_STARTUP_ID:
    case GDK_TOPLEVEL_PROP_ICON_LIST:
    case GDK_TOPLEVEL_PROP_DECORATED:
    case GDK_TOPLEVEL_PROP_DELETABLE:
    case GDK_TOPLEVEL_PROP_FULLSCREEN_MODE:
    case GDK_TOPLEVEL_PROP_SHORTCUTS_INHIBITED:
      return;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, id, pspec);
      return;
    }
  g_object_notify_by_pspec (object, pspec);
}

static void
toplevel_get_property (GObject *object, guint id, GValue *value, GParamSpec *pspec)
{
  GdkSurface *surface = GDK_SURFACE (object);

  switch (id - 1)
    {
    case GDK_TOPLEVEL_PROP_STATE:
      g_value_set_flags (value, surface->state);
      break;
    case GDK_TOPLEVEL_PROP_TITLE:
      g_value_set_string (value, ((GdkWebToplevel *) object)->title);
      break;
    case GDK_TOPLEVEL_PROP_TRANSIENT_FOR:
      g_value_set_object (value, surface->transient_for);
      break;
    case GDK_TOPLEVEL_PROP_MODAL:
      g_value_set_boolean (value, surface->modal_hint);
      break;
    case GDK_TOPLEVEL_PROP_SHORTCUTS_INHIBITED:
      g_value_set_boolean (value, surface->shortcuts_inhibited);
      break;
    case GDK_TOPLEVEL_PROP_STARTUP_ID:
    case GDK_TOPLEVEL_PROP_ICON_LIST:
    case GDK_TOPLEVEL_PROP_DECORATED:
    case GDK_TOPLEVEL_PROP_DELETABLE:
    case GDK_TOPLEVEL_PROP_FULLSCREEN_MODE:
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, id, pspec);
      break;
    }
}

static void
gdk_web_toplevel_class_init (GdkWebToplevelClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->constructed = toplevel_constructed;
  object_class->finalize = toplevel_finalize;
  object_class->get_property = toplevel_get_property;
  object_class->set_property = toplevel_set_property;
  gdk_toplevel_install_properties (object_class, 1);
}

static void
gdk_web_toplevel_init (GdkWebToplevel *self)
{
}

static void
set_maximized (GdkSurface *surface, gboolean maximized)
{
  GdkWebSurface *self = GDK_WEB_SURFACE (surface);

  if (self->maximized == maximized)
    return;
  self->maximized = maximized;
  if (maximized)
    {
      self->unmaximized = (GdkRectangle) { surface->x, surface->y, surface->width, surface->height };
      gdk_synthesize_surface_state (surface, 0, GDK_TOPLEVEL_STATE_MAXIMIZED);
    }
  else
    {
      gdk_synthesize_surface_state (surface, GDK_TOPLEVEL_STATE_MAXIMIZED, 0);
      self->computed_width = self->computed_height = 0;
      self->placed = FALSE;
    }
}

static void
toplevel_present (GdkToplevel *toplevel, GdkToplevelLayout *layout)
{
  GdkSurface *surface = GDK_SURFACE (toplevel);
  gboolean maximize;

  if (gdk_toplevel_layout_get_maximized (layout, &maximize))
    set_maximized (surface, maximize);
  compute_toplevel_size (surface);
  show (surface);
  gdk_surface_request_layout (surface);
  gdk_web_display_set_focus (gdk_web_display, surface);
}

static gboolean
toplevel_no (GdkToplevel *toplevel)
{
  return FALSE;
}

static void
toplevel_focus (GdkToplevel *toplevel, guint32 time)
{
  if (!GDK_SURFACE_IS_MAPPED (GDK_SURFACE (toplevel)))
    return;
  raise_surface (GDK_SURFACE (toplevel));
  restack ();
  gdk_web_display_set_focus (gdk_web_display, GDK_SURFACE (toplevel));
}

static gboolean
toplevel_show_window_menu (GdkToplevel *toplevel, GdkEvent *event)
{
  return FALSE;
}

/* The pointer moves the window until its button is released: gdkinput-web.c */
static void
begin_drag (GdkSurface *surface, gboolean resize, GdkSurfaceEdge edge, double x, double y)
{
  GdkWebDisplay *display = gdk_web_display;

  if (GDK_SURFACE_DESTROYED (surface) || GDK_WEB_SURFACE (surface)->maximized || display->drag_surface)
    return;
  display->drag_surface = surface;
  display->drag_resize = resize;
  display->drag_edge = edge;
  display->drag_x = display->x;
  display->drag_y = display->y;
  display->drag_start = (GdkRectangle) { surface->x, surface->y, surface->width, surface->height };
  GDK_WEB_SURFACE (surface)->placed = TRUE;
}

static void
toplevel_begin_move (GdkToplevel *toplevel, GdkDevice *device, int button, double x, double y, guint32 time)
{
  begin_drag (GDK_SURFACE (toplevel), FALSE, 0, x, y);
}

static void
toplevel_begin_resize (GdkToplevel *toplevel, GdkSurfaceEdge edge, GdkDevice *device, int button, double x, double y, guint32 time)
{
  begin_drag (GDK_SURFACE (toplevel), TRUE, edge, x, y);
}

static void
toplevel_iface_init (GdkToplevelInterface *iface)
{
  iface->present = toplevel_present;
  iface->minimize = toplevel_no;
  iface->lower = toplevel_no;
  iface->focus = toplevel_focus;
  iface->show_window_menu = toplevel_show_window_menu;
  iface->begin_move = toplevel_begin_move;
  iface->begin_resize = toplevel_begin_resize;
}

/* }}} */
