/* SVG loader for gdk-pixbuf, on top of NanoSVG. It stands in for librsvg
 * (Rust and much bigger), so GTK finds and draws its icons without changes.
 *
 * Symbolic icons arrive inside a wrapper that GTK writes: an <svg> with the
 * colours in a <style> and the icon itself as a base64 xi:include. The four
 * colours are read from it and put on the shapes of the icon. */
#include "config.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <glib/gi18n-lib.h>
#include "gdk-pixbuf-private.h"
#define NANOSVG_ALL_COLOR_KEYWORDS
#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>

typedef struct {
  GdkPixbufModuleSizeFunc size;
  GdkPixbufModulePreparedFunc prepared;
  GdkPixbufModuleUpdatedFunc updated;
  gpointer data;
  GString *text;
} Context;

static char *
css_fill (const char *text, const char *selector)
{
  const char *p = strstr (text, selector), *end;

  if (p == NULL || (p = strstr (p, "fill: ")) == NULL)
    return g_strdup ("rgb(0,0,0)");
  p += 6;
  end = strstr (p, " !important");
  return end ? g_strndup (p, end - p) : g_strdup ("rgb(0,0,0)");
}

/* The value of an attribute in the tag from `tag` to `end` */
static char *
attribute (const char *tag, const char *end, const char *name)
{
  gsize n = strlen (name);

  for (const char *p = tag; p + n + 2 < end; p++)
    if (g_ascii_isspace (*p) && strncmp (p + 1, name, n) == 0 && p[n + 1] == '=')
      {
        char quote = p[n + 2];
        const char *value = p + n + 3, *close = memchr (value, quote, end - value);
        return close ? g_strndup (value, close - value) : NULL;
      }
  return NULL;
}

static gboolean
has_class (const char *classes, const char *name)
{
  char **list = g_strsplit_set (classes ? classes : "", " \t\n", -1);
  gboolean found = g_strv_contains ((const char * const *) list, name);
  g_strfreev (list);
  return found;
}

/* What the style sheet of the wrapper says: every rect, circle and path gets
 * the text colour, or the colour of its class. A later style wins in NanoSVG,
 * so the fill goes last in the style attribute. */
static char *
recolor (const char *icon, const char *wrapper)
{
  g_autofree char *fg = css_fill (wrapper, "rect,circle,path {");
  g_autofree char *success = css_fill (wrapper, ".success {");
  g_autofree char *warning = css_fill (wrapper, ".warning {");
  g_autofree char *error = css_fill (wrapper, ".error {");
  GString *out = g_string_new (NULL);
  const char *p = icon, *tag;

  while ((tag = strchr (p, '<')) != NULL)
    {
      const char *name = tag + 1, *end = strchr (tag, '>'), *style_at;
      gsize n = strcspn (name, " \t\r\n/>");

      if (end == NULL)
        break;
      g_string_append_len (out, p, tag - p);
      if ((n == 4 && (!strncmp (name, "rect", 4) || !strncmp (name, "path", 4))) ||
          (n == 6 && !strncmp (name, "circle", 6)))
        {
          g_autofree char *classes = attribute (tag, end, "class");
          g_autofree char *style = attribute (tag, end, "style");
          const char *fill = has_class (classes, "success") ? success :
                             has_class (classes, "error") ? error :
                             has_class (classes, "warning") ? warning : fg;
          const char *close = end[-1] == '/' ? end - 1 : end;

          style_at = style ? g_strstr_len (tag, end - tag, style) : NULL;
          if (style && *style && style_at)
            {
              const char *after = style_at + strlen (style);
              g_string_append_len (out, tag, after - tag);
              g_string_append_printf (out, ";fill:%s", fill);
              g_string_append_len (out, after, close - after);
            }
          else
            {
              g_string_append_len (out, tag, close - tag);
              g_string_append_printf (out, " style=\"fill:%s\"", fill);
            }
          g_string_append (out, close == end ? ">" : "/>");
        }
      else
        g_string_append_len (out, tag, end + 1 - tag);
      p = end + 1;
    }
  g_string_append (out, p);
  return g_string_free (out, FALSE);
}

static NSVGimage *
parse (const char *text)
{
  static const char start[] = "<xi:include href=\"data:text/xml;base64,";
  const char *include = strstr (text, start);
  g_autofree char *svg = NULL;

  if (include)
    {
      const char *data = include + strlen (start), *end = strchr (data, '"');
      g_autofree char *encoded = g_strndup (data, end ? end - data : 0), *icon = NULL;
      gsize len = 0;
      guchar *raw = g_base64_decode (encoded, &len);

      icon = g_strndup ((char *) raw, len);
      g_free (raw);
      svg = recolor (icon, text);
    }
  else
    svg = g_strdup (text);
  return nsvgParse (svg, "px", 96);   /* writes in the text */
}

static GdkPixbuf *
render (NSVGimage *image, int width, int height)
{
  GdkPixbuf *pixbuf = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, width, height);
  NSVGrasterizer *raster = nsvgCreateRasterizer ();

  if (pixbuf && raster)
    {
      gdk_pixbuf_fill (pixbuf, 0);
      nsvgRasterize (raster, image, 0, 0,
                     MIN (width / image->width, height / image->height),
                     gdk_pixbuf_get_pixels (pixbuf), width, height,
                     gdk_pixbuf_get_rowstride (pixbuf));
    }
  if (raster)
    nsvgDeleteRasterizer (raster);
  return pixbuf;
}

static gpointer
begin_load (GdkPixbufModuleSizeFunc size, GdkPixbufModulePreparedFunc prepared,
            GdkPixbufModuleUpdatedFunc updated, gpointer data, GError **error)
{
  Context *context = g_new0 (Context, 1);

  context->size = size;
  context->prepared = prepared;
  context->updated = updated;
  context->data = data;
  context->text = g_string_new (NULL);
  return context;
}

static gboolean
load_increment (gpointer data, const guchar *buf, guint size, GError **error)
{
  g_string_append_len (((Context *) data)->text, (const char *) buf, size);
  return TRUE;
}

static gboolean
stop_load (gpointer data, GError **error)
{
  Context *context = data;
  NSVGimage *image = parse (context->text->str);
  GdkPixbuf *pixbuf = NULL;

  if (image && image->width > 0 && image->height > 0)
    {
      int width = ceilf (image->width), height = ceilf (image->height);

      if (context->size)
        context->size (&width, &height, context->data);
      if (width > 0 && height > 0)
        pixbuf = render (image, width, height);
    }
  if (pixbuf)
    {
      if (context->prepared)
        context->prepared (pixbuf, NULL, context->data);
      if (context->updated)
        context->updated (pixbuf, 0, 0, gdk_pixbuf_get_width (pixbuf),
                          gdk_pixbuf_get_height (pixbuf), context->data);
      g_object_unref (pixbuf);
    }
  else
    g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                         "The SVG could not be read");
  if (image)
    nsvgDelete (image);
  g_string_free (context->text, TRUE);
  g_free (context);
  return pixbuf != NULL;
}

void
_gdk_pixbuf__svg_fill_vtable (GdkPixbufModule *module)
{
  module->begin_load = begin_load;
  module->stop_load = stop_load;
  module->load_increment = load_increment;
}

void
_gdk_pixbuf__svg_fill_info (GdkPixbufFormat *info)
{
  static const GdkPixbufModulePattern signature[] = {
    { " <svg", "*    ", 100 },
    { " <!DOCTYPE svg", "*             ", 100 },
    { "<?xml ", "      ", 90 },
    { NULL, NULL, 0 }
  };
  static const char *mime_types[] = { "image/svg+xml", "image/svg", "image/svg-xml", NULL };
  static const char *extensions[] = { "svg", NULL };

  info->name = "svg";
  info->signature = (GdkPixbufModulePattern *) signature;
  info->description = "Scalable Vector Graphics";
  info->mime_types = (char **) mime_types;
  info->extensions = (char **) extensions;
  info->flags = GDK_PIXBUF_FORMAT_SCALABLE | GDK_PIXBUF_FORMAT_THREADSAFE;
  info->license = "LGPL";
}
