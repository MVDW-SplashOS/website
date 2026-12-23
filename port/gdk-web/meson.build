gdk_web_public_headers = []
gdk_web_deps = []
libgdk_web = static_library('gdk-web',
  sources: files('gdkdisplay-web.c', 'gdksurface-web.c', 'gdkdraw-web.c', 'gdkinput-web.c') + gdk_gen_headers,
  include_directories: [confinc, gdkinc],
  c_args: ['-DGTK_COMPILATION', '-DG_LOG_DOMAIN="Gdk"'] + common_cflags,
  dependencies: gdk_deps,
)
