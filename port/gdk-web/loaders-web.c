/* TIFF and JPEG are left out of the web build, to keep it small. */
#include "config.h"
#include "loaders/gdkjpegprivate.h"
#include "loaders/gdktiffprivate.h"

static GdkTexture *
unsupported (GError **error)
{
  g_set_error_literal (error, GDK_TEXTURE_ERROR, GDK_TEXTURE_ERROR_UNSUPPORTED_FORMAT,
                       "The web build of GTK has no loader for this format");
  return NULL;
}

GdkTexture *
gdk_load_jpeg (GBytes *bytes, GError **error)
{
  return unsupported (error);
}

GdkTexture *
gdk_load_tiff (GBytes *bytes, GError **error)
{
  return unsupported (error);
}

GBytes *
gdk_save_jpeg (GdkTexture *texture)
{
  return g_bytes_new (NULL, 0);
}

GBytes *
gdk_save_tiff (GdkTexture *texture)
{
  return g_bytes_new (NULL, 0);
}
