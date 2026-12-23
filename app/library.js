// What the site itself asks of the page: web/main.mjs (Module.site)
addToLibrary({
  site_js_open__deps: ['$UTF8ToString'],
  site_js_open: (uri) => Module.site.open(UTF8ToString(uri)),
  site_js_page__deps: ['$UTF8ToString'],
  site_js_page: (name, title) => Module.site.page(UTF8ToString(name), UTF8ToString(title)),
  site_js_image__deps: ['$UTF8ToString'],
  site_js_image: (id, file) => Module.site.image(id, UTF8ToString(file)),
  site_js_ready: () => Module.site.ready(),
});
