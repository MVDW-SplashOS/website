/* Just enough of AppStream to compile libadwaita: files are never read.
 * adw_about_dialog_new_from_appdata() does not work on the web. */
#pragma once
#include <gio/gio.h>

#define AS_CHECK_VERSION(major, minor, micro) 1
enum { AS_FORMAT_KIND_UNKNOWN, AS_LAUNCHABLE_KIND_DESKTOP_ID, AS_URL_KIND_BUGTRACKER, AS_URL_KIND_HELP, AS_URL_KIND_HOMEPAGE };
typedef GObject AsMetadata, AsComponent, AsLaunchable, AsRelease, AsReleaseList, AsDeveloper;

static inline AsMetadata *as_metadata_new (void) { return g_object_new (G_TYPE_OBJECT, NULL); }
static inline gboolean
as_metadata_parse_file (AsMetadata *metadata, GFile *file, int format, GError **error)
{
  g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "AppStream is not part of the web build");
  return FALSE;
}
#define AS_STUB(type, name, params) static inline type name params { return NULL; }
AS_STUB (AsComponent *, as_metadata_get_component, (AsMetadata *m))
AS_STUB (const char *, as_component_get_id, (AsComponent *c))
AS_STUB (const char *, as_component_get_name, (AsComponent *c))
AS_STUB (const char *, as_component_get_project_license, (AsComponent *c))
AS_STUB (const char *, as_component_get_url, (AsComponent *c, int kind))
AS_STUB (AsLaunchable *, as_component_get_launchable, (AsComponent *c, int kind))
AS_STUB (AsReleaseList *, as_component_get_releases_plain, (AsComponent *c))
AS_STUB (AsDeveloper *, as_component_get_developer, (AsComponent *c))
AS_STUB (const char *, as_developer_get_name, (AsDeveloper *d))
AS_STUB (GPtrArray *, as_release_list_get_entries, (AsReleaseList *l))
AS_STUB (GPtrArray *, as_launchable_get_entries, (AsLaunchable *l))
AS_STUB (const char *, as_release_get_description, (AsRelease *r))
AS_STUB (const char *, as_release_get_version, (AsRelease *r))
