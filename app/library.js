// What the site itself asks of the page: web/main.mjs (Module.site)
addToLibrary({
  site_js_open__deps: ['$UTF8ToString'],
  site_js_open: (uri) => Module.site.open(UTF8ToString(uri)),
  site_js_page__deps: ['$UTF8ToString'],
  site_js_page: (name, title) => Module.site.page(UTF8ToString(name), UTF8ToString(title)),
  site_js_image__deps: ['$UTF8ToString'],
  site_js_image: (id, file) => Module.site.image(id, UTF8ToString(file)),
  // the account: gone with the tab, unless somebody wants to stay signed in
  site_js_stay: (on) => Module.site.stay(!!on),
  site_js_phone: () => Module.site.phone ? 1 : 0,
  site_js_keep__deps: ['$UTF8ToString'],
  site_js_keep: (text) => Module.site.keep(UTF8ToString(text)),
  site_js_kept__deps: ['$stringToNewUTF8'],
  site_js_kept: () => stringToNewUTF8(Module.site.kept()),
  site_js_browser__deps: ['$stringToNewUTF8'],
  site_js_browser: () => stringToNewUTF8(Module.site.browser()),
  site_js_ready: () => Module.site.ready(),
});
