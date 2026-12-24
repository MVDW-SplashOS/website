/* The website of SplashOS: a libadwaita app. All text is in content/site.ini,
 * the layout in window.ui, and the look in libadwaita. */
#include <adwaita.h>
#include <emscripten.h>
#include <string.h>

/* the page: library.js */
void site_js_open (const char *uri);
void site_js_page (const char *name, const char *title);
void site_js_image (int id, const char *file);
void site_js_ready (void);
/* the Store: store/src/lib.rs */
GtkWidget *site_store_new (const char *service);
void site_store_show (const char *place);
/* the account: store/src/account.rs */
GtkWidget *site_account_new (const char *service);

static AdwApplication *app;
static GtkBuilder *builder;
static GKeyFile *content;
static GPtrArray *pictures;
static gboolean web_gpu;
static const char *service;     /* the server with the apps; "" without one */
static gboolean store;          /* the Apps page is the Store */
static gboolean leading;        /* the address says where to go */

#define GET(name) (gtk_builder_get_object (builder, name))

static char *
text (const char *group, const char *key)
{
  GError *error = NULL;
  char *value = g_key_file_get_string (content, group, key, &error);
  if (error)
    g_error ("site.ini: %s", error->message);
  return value;
}

static void
fill (const char *id, const char *property, const char *group, const char *key)
{
  g_autofree char *value = text (group, key);
  g_object_set (GET (id), property, value, NULL);
}

static void
each (const char *kind, void (*add) (const char *group, const char *name))
{
  g_auto(GStrv) groups = g_key_file_get_groups (content, NULL);
  gsize n = strlen (kind);

  for (int i = 0; groups[i]; i++)
    if (g_str_has_prefix (groups[i], kind) && groups[i][n] == ' ')
      add (groups[i], groups[i] + n + 1);
}

static char *
repository (const char *group)
{
  g_autofree char *base = text ("site", "source"), *name = text (group, "source");
  return g_strconcat (base, "/", name, NULL);
}

static void
open_link (GtkWidget *widget)
{
  site_js_open (g_object_get_data (G_OBJECT (widget), "uri"));
}

static GtkWidget *
label (const char *string, const char *css_class, gboolean centered)
{
  GtkWidget *widget = gtk_label_new (string);

  gtk_label_set_wrap (GTK_LABEL (widget), TRUE);
  if (centered)
    gtk_label_set_justify (GTK_LABEL (widget), GTK_JUSTIFY_CENTER);
  else
    {
      gtk_label_set_xalign (GTK_LABEL (widget), 0);
      gtk_label_set_max_width_chars (GTK_LABEL (widget), 30);   /* so that cards fit side by side */
    }
  if (css_class)
    gtk_widget_add_css_class (widget, css_class);
  return widget;
}

static GtkWidget *
box (GtkOrientation orientation, int spacing, int margin)
{
  GtkWidget *widget = gtk_box_new (orientation, spacing);

  gtk_widget_set_margin_top (widget, margin);
  gtk_widget_set_margin_bottom (widget, margin);
  gtk_widget_set_margin_start (widget, margin);
  gtk_widget_set_margin_end (widget, margin);
  return widget;
}

/* A flow box takes focus for its children, which here are no buttons or have one inside */
static void
add_to_flow (const char *flow, GtkWidget *widget)
{
  GtkWidget *child = gtk_flow_box_child_new ();

  gtk_widget_set_focusable (child, FALSE);
  gtk_flow_box_child_set_child (GTK_FLOW_BOX_CHILD (child), widget);
  gtk_flow_box_append (GTK_FLOW_BOX (GET (flow)), child);
}

static void
add_picture (const char *group, const char *name)
{
  g_autofree char *size = text (group, "size"), *about = text (group, "text");
  int width = atoi (size), height = atoi (strchr (size, 'x') + 1);
  g_autoptr(GdkPaintable) empty = gdk_paintable_new_empty (width, height);
  GtkWidget *picture = gtk_picture_new_for_paintable (empty), *page = box (GTK_ORIENTATION_VERTICAL, 12, 0);
  GtkWidget *clamp = adw_clamp_new ();

  gtk_picture_set_alternative_text (GTK_PICTURE (picture), about);
  adw_clamp_set_maximum_size (ADW_CLAMP (clamp), 860);
  gtk_widget_add_css_class (picture, "card");
  gtk_widget_set_overflow (picture, GTK_OVERFLOW_HIDDEN);
  gtk_widget_set_margin_top (clamp, 6);         /* room for the shadow */
  gtk_widget_set_margin_bottom (clamp, 6);
  adw_clamp_set_child (ADW_CLAMP (clamp), picture);
  gtk_box_append (GTK_BOX (page), clamp);
  gtk_box_append (GTK_BOX (page), label (about, "dim-label", TRUE));
  gtk_widget_set_hexpand (page, TRUE);
  adw_carousel_append (ADW_CAROUSEL (GET ("pictures")), page);
  g_ptr_array_add (pictures, picture);
}

static void
load_picture (const char *group, const char *name)
{
  static int id;
  g_autofree char *file = text (group, "file");
  site_js_image (id++, file);
}

/* The browser has decoded a picture; the pixels are ours to free */
EMSCRIPTEN_KEEPALIVE void
site_image (int id, guchar *data, int width, int height)
{
  gsize size = (gsize) width * height * 4;
  g_autoptr(GBytes) bytes = g_bytes_new_with_free_func (data, size, free, data);
  g_autoptr(GdkTexture) texture = gdk_memory_texture_new (width, height, GDK_MEMORY_R8G8B8A8, bytes, width * 4);

  gtk_picture_set_paintable (g_ptr_array_index (pictures, id), GDK_PAINTABLE (texture));
}

static void
add_feature (const char *group, const char *name)
{
  g_autofree char *icon = text (group, "icon"), *title = text (group, "title"), *about = text (group, "text");
  GtkWidget *card = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0), *inside = box (GTK_ORIENTATION_VERTICAL, 6, 18);
  GtkWidget *image = gtk_image_new_from_icon_name (icon);

  gtk_image_set_pixel_size (GTK_IMAGE (image), 32);
  gtk_widget_set_halign (image, GTK_ALIGN_START);
  gtk_widget_set_margin_bottom (image, 6);
  gtk_widget_add_css_class (image, "accent");
  gtk_box_append (GTK_BOX (inside), image);
  gtk_box_append (GTK_BOX (inside), label (title, "heading", FALSE));
  gtk_box_append (GTK_BOX (inside), label (about, "dim-label", FALSE));
  gtk_box_append (GTK_BOX (card), inside);
  gtk_widget_add_css_class (card, "card");
  add_to_flow ("features", card);
}

static void
show_app (GtkWidget *button, const char *group)
{
  g_autofree char *icon = text (group, "icon"), *about = text (group, "text"), *more = text ("apps", "source-button");
  const char *name = group + strlen ("app ");
  AdwDialog *dialog = adw_dialog_new ();
  GtkWidget *view = adw_toolbar_view_new (), *header = adw_header_bar_new (), *inside = box (GTK_ORIENTATION_VERTICAL, 12, 24);
  GtkWidget *image = gtk_image_new_from_icon_name (icon), *source = gtk_button_new_with_label (more);

  gtk_image_set_pixel_size (GTK_IMAGE (image), 128);
  gtk_widget_set_margin_top (inside, 0);
  gtk_box_append (GTK_BOX (inside), image);
  gtk_box_append (GTK_BOX (inside), label (name, "title-1", TRUE));
  gtk_box_append (GTK_BOX (inside), label (about, NULL, TRUE));
  gtk_widget_add_css_class (source, "pill");
  gtk_widget_set_halign (source, GTK_ALIGN_CENTER);
  gtk_widget_set_margin_top (source, 12);
  g_object_set_data_full (G_OBJECT (source), "uri", repository (group), g_free);
  g_signal_connect (source, "clicked", G_CALLBACK (open_link), NULL);
  gtk_box_append (GTK_BOX (inside), source);

  adw_header_bar_set_show_title (ADW_HEADER_BAR (header), FALSE);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), inside);
  adw_dialog_set_title (dialog, name);
  adw_dialog_set_content_width (dialog, 420);
  adw_dialog_set_child (dialog, view);
  adw_dialog_present (dialog, GTK_WIDGET (GET ("window")));
}

static void
add_app (const char *group, const char *name)
{
  g_autofree char *icon = text (group, "icon"), *summary = text (group, "summary");
  GtkWidget *button = gtk_button_new (), *inside = box (GTK_ORIENTATION_HORIZONTAL, 12, 12);
  GtkWidget *words = gtk_box_new (GTK_ORIENTATION_VERTICAL, 3), *image = gtk_image_new_from_icon_name (icon);

  gtk_image_set_pixel_size (GTK_IMAGE (image), 64);
  gtk_widget_set_valign (words, GTK_ALIGN_CENTER);
  gtk_widget_set_hexpand (words, TRUE);
  gtk_box_append (GTK_BOX (words), label (name, "heading", FALSE));
  gtk_box_append (GTK_BOX (words), label (summary, "dim-label", FALSE));
  gtk_box_append (GTK_BOX (inside), image);
  gtk_box_append (GTK_BOX (inside), words);
  gtk_button_set_child (GTK_BUTTON (button), inside);
  gtk_widget_add_css_class (button, "card");
  g_signal_connect_data (button, "clicked", G_CALLBACK (show_app), g_strdup (group), (GClosureNotify) g_free, 0);
  add_to_flow ("apps", button);
}

static void
add_link (const char *group, const char *name)
{
  g_autofree char *list = text (group, "list"), *title = text (group, "title"), *about = text (group, "text");
  GtkWidget *row = adw_action_row_new ();

  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  adw_action_row_set_subtitle (ADW_ACTION_ROW (row), about);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), gtk_image_new_from_icon_name ("adw-external-link-symbolic"));
  gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);
  g_object_set_data_full (G_OBJECT (row), "uri", repository (group), g_free);
  g_signal_connect (row, "activated", G_CALLBACK (open_link), NULL);
  adw_preferences_group_add (ADW_PREFERENCES_GROUP (GET (list)), row);
}

static void
say_page (const char *name, const char *title)
{
  adw_window_title_set_title (ADW_WINDOW_TITLE (GET ("title")), title);
  site_js_page (name, title);
}

/* Called by the Store, for the address */
EMSCRIPTEN_KEEPALIVE void
site_store_moved (const char *place, const char *title)
{
  g_autofree char *name = *place ? g_strconcat ("apps/", place, NULL) : g_strdup ("apps");
  g_autofree char *apps = text ("titles", "apps");

  if (g_str_equal (adw_view_stack_get_visible_child_name (ADW_VIEW_STACK (GET ("stack"))), "apps"))
    say_page (name, *place ? title : apps);
}

static void
page_changed (AdwViewStack *stack)
{
  const char *name = adw_view_stack_get_visible_child_name (stack);
  g_autofree char *title = text ("titles", name);

  if (g_str_equal (name, "account") && !adw_bin_get_child (ADW_BIN (GET ("account"))))
    adw_bin_set_child (ADW_BIN (GET ("account")), site_account_new (service));

  if (!g_str_equal (name, "apps") || !*service)
    {
      say_page (name, title);
      return;
    }
  if (!store)                   /* not before somebody wants to see it */
    {
      store = TRUE;
      adw_bin_set_child (ADW_BIN (GET ("store")), site_store_new (service));
    }
  if (!leading)
    site_store_show (NULL);
}

/* The page of the address, also when the visitor goes back in the browser */
EMSCRIPTEN_KEEPALIVE void
site_show (const char *name)
{
  AdwViewStack *stack = ADW_VIEW_STACK (GET ("stack"));
  g_auto(GStrv) parts = g_strsplit (name, "/", 2);

  if (!parts[0] || !adw_view_stack_get_child_by_name (stack, parts[0]))
    return;
  if (g_str_equal (parts[0], "account") && !*service)
    return;
  leading = TRUE;
  adw_view_stack_set_visible_child_name (stack, parts[0]);
  leading = FALSE;
  if (store && g_str_equal (parts[0], "apps"))
    site_store_show (parts[1] ? parts[1] : "");
}

static void
go_home (void)
{
  site_show ("home");
}

static void
go_to_apps (void)
{
  site_show ("apps");
}

static void
go_to_get (void)
{
  site_show ("get");
}

/* What the browser prefers, until the visitor chooses */
EMSCRIPTEN_KEEPALIVE void
site_dark (int dark)
{
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (GET ("dark-button")), dark);
}

static void
dark_changed (GtkToggleButton *button)
{
  adw_style_manager_set_color_scheme (adw_style_manager_get_default (), gtk_toggle_button_get_active (button)
                                      ? ADW_COLOR_SCHEME_FORCE_DARK : ADW_COLOR_SCHEME_FORCE_LIGHT);
}

/* For the keyboard of a phone (web/keyboard.mjs): the entry with the focus */
static GtkWidget *
typing_in (void)
{
  GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (GET ("window")));

  return GTK_IS_TEXT (focus) && gtk_editable_get_editable (GTK_EDITABLE (focus)) && gtk_widget_is_sensitive (focus) ? focus : NULL;
}

EMSCRIPTEN_KEEPALIVE GtkWidget *
site_typing_in (void)
{
  return typing_in ();
}

/* 0: nothing to type in, 1: text, 2: an email address, 3: a password */
EMSCRIPTEN_KEEPALIVE int
site_typing (void)
{
  GtkWidget *focus = typing_in ();

  if (!focus)
    return 0;
  switch (gtk_text_get_input_purpose (GTK_TEXT (focus)))
    {
    case GTK_INPUT_PURPOSE_EMAIL:
      return 2;
    case GTK_INPUT_PURPOSE_PASSWORD:
      return 3;
    default:
      return 1;
    }
}

/* The keyboard took a part of the screen */
EMSCRIPTEN_KEEPALIVE void
site_typing_show (void)
{
  GtkWidget *focus = typing_in (), *viewport = focus ? gtk_widget_get_ancestor (focus, GTK_TYPE_VIEWPORT) : NULL;

  if (viewport)
    gtk_viewport_scroll_to (GTK_VIEWPORT (viewport), focus, NULL);
}

static void
first_frame (GdkFrameClock *clock)
{
  g_signal_handlers_disconnect_by_func (clock, first_frame, NULL);
  site_js_ready ();
  each ("picture", load_picture);
}

static void
activate (void)
{
  g_autoptr(GBytes) ini = g_resources_lookup_data ("/com/splashos/Website/site.ini", 0, NULL);
  static const char * const pages[] = { "home", "apps", "get", "account" };
  GtkWidget *window;

  content = g_key_file_new ();
  if (!g_key_file_load_from_bytes (content, ini, 0, NULL))
    g_error ("site.ini cannot be read");
  pictures = g_ptr_array_new ();
  builder = gtk_builder_new_from_resource ("/com/splashos/Website/window.ui");
  window = GTK_WIDGET (GET ("window"));

  for (guint i = 0; i < G_N_ELEMENTS (pages); i++)
    {
      AdwViewStack *stack = ADW_VIEW_STACK (GET ("stack"));
      g_autofree char *title = text ("titles", pages[i]);
      adw_view_stack_page_set_title (adw_view_stack_get_page (stack, adw_view_stack_get_child_by_name (stack, pages[i])), title);
    }
  adw_view_stack_page_set_visible (adw_view_stack_get_page (ADW_VIEW_STACK (GET ("stack")), GTK_WIDGET (GET ("account"))), *service);
  fill ("name", "label", "site", "name");
  fill ("summary", "label", "site", "summary");
  fill ("get-button", "label", "home", "get-button");
  fill ("apps-button", "label", "home", "apps-button");
  fill ("features-title", "label", "home", "features");
  fill ("try", "title", "home", "try");
  fill ("try", "description", "home", "try-text");
  fill ("apps-title", "label", "apps", "title");
  fill ("apps-text", "label", "apps", "text");
  fill ("get", "title", "get", "title");
  fill ("get", "description", "get", "text");
  fill ("build", "title", "get", "build");
  fill ("follow", "title", "get", "follow");
  adw_action_row_set_subtitle (ADW_ACTION_ROW (GET ("renderer")), web_gpu ? "WebGPU" : "Cairo, because this browser has no WebGPU");

  each ("picture", add_picture);
  each ("feature", add_feature);
  each ("app", add_app);
  each ("link", add_link);

  g_object_bind_property (GET ("dark-button"), "active", GET ("dark-row"), "active", G_BINDING_BIDIRECTIONAL | G_BINDING_SYNC_CREATE);
  g_signal_connect (GET ("dark-button"), "toggled", G_CALLBACK (dark_changed), NULL);
  g_signal_connect (GET ("logo-button"), "clicked", G_CALLBACK (go_home), NULL);
  g_signal_connect (GET ("apps-button"), "clicked", G_CALLBACK (go_to_apps), NULL);
  g_signal_connect (GET ("get-button"), "clicked", G_CALLBACK (go_to_get), NULL);
  g_signal_connect (GET ("stack"), "notify::visible-child", G_CALLBACK (page_changed), NULL);
  dark_changed (GTK_TOGGLE_BUTTON (GET ("dark-button")));
  page_changed (ADW_VIEW_STACK (GET ("stack")));

  gtk_window_set_application (GTK_WINDOW (window), GTK_APPLICATION (app));
  gtk_window_present (GTK_WINDOW (window));
  g_signal_connect (gtk_widget_get_frame_clock (window), "after-paint", G_CALLBACK (first_frame), NULL);
}

/* Returns at once: from here the page runs the main loop, see gdk-web.mjs */
int
main (int argc, char **argv)
{
  web_gpu = argc > 1 && strcmp (argv[1], "webgpu") == 0;
  service = argc > 2 ? g_strdup (argv[2]) : "";

  g_setenv ("GSK_RENDERER", web_gpu ? "ngl" : "cairo", TRUE);
  g_setenv ("GSETTINGS_BACKEND", "memory", TRUE);
  g_setenv ("GSETTINGS_SCHEMA_DIR", "/schemas", TRUE);
  g_setenv ("FONTCONFIG_FILE", "/fonts/fonts.conf", TRUE);
  g_setenv ("GTK_A11Y", "none", TRUE);          /* the page has the text for screen readers */
  g_setenv ("ADW_DISABLE_PORTAL", "1", TRUE);
  g_setenv ("GIO_USE_VFS", "local", TRUE);
  g_setenv ("DBUS_SESSION_BUS_ADDRESS", "disabled:", TRUE);
  g_setenv ("DBUS_SYSTEM_BUS_ADDRESS", "disabled:", TRUE);

  /* Looked up by name in AdwEntryRow, which only finds what has been used */
  g_type_ensure (G_TYPE_SIGNAL_GROUP);

  /* No compositor blurs what is behind a window here: solid surfaces */
  GSettings *desktop = g_settings_new ("com.splashos.desktop");
  g_settings_set_boolean (desktop, "reduced-graphics", TRUE);
  g_object_unref (desktop);

  app = ADW_APPLICATION (g_object_new (ADW_TYPE_APPLICATION, "application-id", "com.splashos.Website",
                                       "resource-base-path", "/com/splashos/Website",
                                       "flags", G_APPLICATION_NON_UNIQUE, NULL));
  g_signal_connect (app, "activate", G_CALLBACK (activate), NULL);
  if (!g_application_register (G_APPLICATION (app), NULL, NULL))
    return 1;
  g_application_activate (G_APPLICATION (app));
  return 0;
}
