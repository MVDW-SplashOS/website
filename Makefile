# Builds GTK 4, libadwaita (SplashAdwaita) and the site to WebAssembly.
#   make -j4            everything, into _site/
#   make deps           only the libraries
# Needs: Emscripten (emcc in PATH), meson, ninja, cmake and the GLib tools of the host.
SHELL := /bin/bash
.SHELLFLAGS := -euo pipefail -c
export WORK ?= $(CURDIR)/_work
SRC := $(WORK)/src
B := $(WORK)/build
export PREFIX := $(WORK)/prefix
S := $(WORK)/stamp
J ?= 6
OPT ?= -O2
CF := $(OPT) -DNDEBUG -g0 -I$(PREFIX)/include -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types -Wno-gnu-zero-variadic-macro-arguments -Wno-c2y-extensions
CROSS := $(WORK)/cross.ini
export PKG_CONFIG_LIBDIR := $(PREFIX)/lib/pkgconfig:$(PREFIX)/share/pkgconfig
export PKG_CONFIG_PATH :=
export EM_PKG_CONFIG_PATH := $(PKG_CONFIG_LIBDIR)

SPLASHADWAITA ?= $(CURDIR)/../SplashAdwaita

.DELETE_ON_ERROR:
.PHONY: deps fetch
deps: $(S)/libadwaita
fetch:
	scripts/fetch.sh
$(shell mkdir -p $(S) $(B) $(PREFIX)/lib/pkgconfig)

$(CROSS): Makefile port/cross.ini.in
	@sed 's#@PREFIX@#$(PREFIX)#g; s#@CFLAGS@#$(foreach f,$(CF),'\''$(f)'\'',)#g' port/cross.ini.in > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@   # everything depends on it, so only when it is different

# meson <package>: options, then the build and install, logged to build/<package>.log
define meson
	@echo "  $(notdir $@)"
	@d=$(B)/$(notdir $@); rm -rf $$d; { \
	  meson setup $$d $(or $(2),$(SRC)/$(notdir $@)) --cross-file $(CROSS) --prefix $(PREFIX) --libdir lib \
	    --default-library static --wrap-mode nofallback -Dbuildtype=plain $(1) && \
	  ninja -C $$d -j$(J) && meson install -C $$d --no-rebuild && sed -i "s,-pthread,,g" $(PREFIX)/lib/pkgconfig/*.pc; } > $$d.log 2>&1 || { tail -40 $$d.log; exit 1; }
	@touch $@
endef
define conf
	@echo "  $(notdir $@)"
	@d=$(B)/$(notdir $@); rm -rf $$d; { $(1) ; } > $$d.log 2>&1 || { tail -40 $$d.log; exit 1; }
	@touch $@
endef
define cmake
	$(call conf,emcmake cmake -S $(SRC)/$(notdir $@) -B $$d -G Ninja -DCMAKE_INSTALL_PREFIX=$(PREFIX) -DCMAKE_BUILD_TYPE=None \
	  -DCMAKE_C_FLAGS="$(CF)" -DBUILD_SHARED_LIBS=OFF -DCMAKE_FIND_ROOT_PATH=$(PREFIX) $(1) && ninja -C $$d -j$(J) install)
endef

$(S)/zlib:
	$(call conf,cp -r $(SRC)/zlib $$d && cd $$d && CFLAGS="$(CF)" emconfigure ./configure --static --prefix=$(PREFIX) && emmake make -j$(J) libz.a && emmake make install)
$(S)/expat:
	$(call cmake,-DEXPAT_BUILD_TOOLS=OFF -DEXPAT_BUILD_EXAMPLES=OFF -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF)
$(S)/pcre2:
	$(call cmake,-DPCRE2_BUILD_PCRE2GREP=OFF -DPCRE2_BUILD_TESTS=OFF -DPCRE2_SUPPORT_UNICODE=ON)
$(S)/libpng: $(S)/zlib
	$(call cmake,-DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DZLIB_LIBRARY=$(PREFIX)/lib/libz.a -DZLIB_INCLUDE_DIR=$(PREFIX)/include)
$(S)/libffi: port/libffi/ffi.c port/libffi/ffi.h
	$(call conf,mkdir -p $$d $(PREFIX)/include && cp port/libffi/ffi.h $(PREFIX)/include && emcc $(CF) -c port/libffi/ffi.c -o $$d/ffi.o && \
	  emar rcs $(PREFIX)/lib/libffi.a $$d/ffi.o && printf 'Name: libffi\nDescription: calls through the function table\nVersion: 3.4.6\nLibs: -L$(PREFIX)/lib -lffi\nCflags: -I$(PREFIX)/include\n' > $(PREFIX)/lib/pkgconfig/libffi.pc)

$(S)/freetype: $(CROSS) $(S)/libpng
	$(call meson,-Dbrotli=disabled -Dbzip2=disabled -Dharfbuzz=disabled -Dpng=enabled -Dzlib=system)
$(S)/fribidi: $(CROSS)
	$(call meson,-Dtests=false -Ddocs=false -Dbin=false)
$(S)/pixman: $(CROSS)
	$(call meson,-Dtests=disabled -Ddemos=disabled -Dopenmp=disabled -Dgtk=disabled -Dlibpng=disabled)
$(S)/fontconfig: $(CROSS) $(S)/freetype $(S)/expat
	$(call meson,-Ddoc=disabled -Dtests=disabled -Dtools=disabled -Dcache-build=disabled -Dnls=disabled)
$(S)/stubs: port/stubs/resolv.c
	$(call conf,mkdir -p $$d && emcc $(CF) -c port/stubs/resolv.c -o $$d/resolv.o && emar rcs $(PREFIX)/lib/libresolv.a $$d/resolv.o)
$(S)/glib: $(CROSS) $(S)/stubs $(S)/libffi $(S)/pcre2 $(S)/zlib
	$(call meson,-Dtests=false -Dintrospection=disabled -Dnls=disabled -Dselinux=disabled -Dxattr=false -Dlibmount=disabled -Dglib_debug=disabled -Dglib_assert=false -Dman-pages=disabled -Ddocumentation=false)
$(S)/harfbuzz: $(CROSS) $(S)/freetype $(S)/glib
	$(call meson,-Dglib=enabled -Dgobject=disabled -Dcairo=disabled -Dicu=disabled -Dfreetype=enabled -Dtests=disabled -Ddocs=disabled -Dutilities=disabled -Dbenchmark=disabled -Dintrospection=disabled)
$(S)/graphene: $(CROSS) $(S)/glib
	$(call meson,-Dtests=false -Dinstalled_tests=false -Dintrospection=disabled -Dgobject_types=true -Dgcc_vector=false -Dsse2=false -Darm_neon=false)
$(S)/cairo: $(CROSS) $(S)/pixman $(S)/fontconfig $(S)/glib $(S)/libpng
	$(call meson,-Dtests=disabled -Dxlib=disabled -Dxcb=disabled -Dspectre=disabled -Dfreetype=enabled -Dfontconfig=enabled -Dglib=enabled -Dpng=enabled -Dzlib=enabled -Dsymbol-lookup=disabled)
# With an own loader for SVG, the format of nearly all icons
$(S)/nanosvg: port/svg/io-svg.c
	$(call conf,mkdir -p $$d $(PREFIX)/include && cp $(SRC)/nanosvg/src/*.h $(PREFIX)/include/ && cp port/svg/io-svg.c $(SRC)/gdk-pixbuf/gdk-pixbuf/)
$(S)/gdk-pixbuf: $(CROSS) $(S)/glib $(S)/libpng $(S)/nanosvg
	$(call meson,-Dpng=enabled -Djpeg=disabled -Dtiff=disabled -Dgif=disabled -Dothers=disabled -Dbuiltin_loaders=all -Dgio_sniffing=false -Dintrospection=disabled -Dman=false -Dtests=false -Dinstalled_tests=false -Dgtk_doc=false -Ddocs=false)
$(S)/pango: $(CROSS) $(S)/cairo $(S)/harfbuzz $(S)/fribidi $(S)/fontconfig
	$(call meson,-Dintrospection=disabled -Dbuild-testsuite=false -Dbuild-examples=false -Dfontconfig=enabled -Dfreetype=enabled -Dcairo=enabled)

# GL headers from libepoxy; the functions are in port/webgpu/epoxy.c
$(S)/libepoxy: port/webgpu/epoxy.c
	$(call conf,mkdir -p $$d/include/epoxy $(PREFIX)/include/epoxy && \
	  python3 $(SRC)/libepoxy/src/gen_dispatch.py --header --no-source --includedir $$d --outputdir $$d $(SRC)/libepoxy/registry/gl.xml && \
	  cp $$(find $$d -name gl_generated.h) $(SRC)/libepoxy/include/epoxy/common.h $(SRC)/libepoxy/include/epoxy/gl.h $(PREFIX)/include/epoxy/ && \
	  { echo 'void webgpu_missing (void);'; grep -o 'epoxy_gl[A-Za-z0-9]*' $(PREFIX)/include/epoxy/gl_generated.h | sort -u | \
	    sed 's/.*/__attribute__((weak)) void *& = (void *) webgpu_missing;/'; } > $$d/missing.c && \
	  emcc $(CF) -c port/webgpu/epoxy.c -o $$d/epoxy.o && emcc $(CF) -c $$d/missing.c -o $$d/missing.o && \
	  emar rcs $(PREFIX)/lib/libepoxy.a $$d/epoxy.o $$d/missing.o && \
	  printf 'epoxy_has_glx=0\nepoxy_has_egl=0\nepoxy_has_wgl=0\nName: epoxy\nDescription: OpenGL on WebGPU\nVersion: 1.5.10\nLibs: -L$(PREFIX)/lib -lepoxy\nCflags: -I$(PREFIX)/include\n' > $(PREFIX)/lib/pkgconfig/epoxy.pc)

GDK_WEB := $(wildcard port/gdk-web/*.c port/gdk-web/*.h port/gdk-web/meson.build)
$(S)/gdk-web: $(GDK_WEB)
	@mkdir -p $(SRC)/gtk/gdk/web && cp $(GDK_WEB) $(SRC)/gtk/gdk/web/ && touch $@
$(S)/gtk: $(CROSS) $(S)/gdk-web $(S)/pango $(S)/gdk-pixbuf $(S)/graphene $(S)/libepoxy
	$(call meson,-Dx11-backend=false -Dwayland-backend=false -Dbroadway-backend=false -Dvulkan=disabled -Dmedia-gstreamer=disabled -Dprint-cups=disabled -Dprint-cpdb=disabled -Dintrospection=disabled -Dbuild-demos=false -Dbuild-testsuite=false -Dbuild-examples=false -Dbuild-tests=false -Df16c=disabled)

# Only for the about dialog that reads an AppStream file, which a page has no use for
$(S)/appstream: port/stubs/appstream.h $(S)/glib
	$(call conf,mkdir -p $$d && cp port/stubs/appstream.h $(PREFIX)/include/ && printf 'Name: appstream\nDescription: stub\nVersion: 1.0.0\nCflags: -I$(PREFIX)/include\n' > $(PREFIX)/lib/pkgconfig/appstream.pc)
# A copy without subprojects/, whose wrap files point to things that are not there
$(S)/libadwaita-src: $(shell git -C $(SPLASHADWAITA) ls-files src data 2>/dev/null | sed 's,^,$(SPLASHADWAITA)/,' | grep -v ' ')
	@rm -rf $(SRC)/libadwaita && mkdir -p $(SRC)/libadwaita && \
	  git -C $(SPLASHADWAITA) ls-files -z --cached | grep -zv '^subprojects/' | tar -C $(SPLASHADWAITA) --null -T - -c | tar x -C $(SRC)/libadwaita && touch $@
$(S)/libadwaita: $(CROSS) $(S)/gtk $(S)/appstream $(S)/libadwaita-src
	$(call meson,-Dintrospection=disabled -Dvapi=false -Dtests=false -Dexamples=false -Dgtk_doc=false)

# ---- the site

NAGA ?= naga
PYFTSUBSET ?= pyftsubset
LINK ?= -O1
WASM_OPT ?= $(dir $(shell readlink -f $$(which emcc)))../bin/wasm-opt
# what every browser with WebGPU has had for years
WASM_FEATURES := --mvp-features $(addprefix --enable-,mutable-globals sign-ext nontrapping-float-to-int bulk-memory bulk-memory-opt multivalue reference-types call-indirect-overlong)
APP := $(B)/app
OUT := $(CURDIR)/_site
.PHONY: site
.DEFAULT_GOAL := site
site: $(OUT)/site.wasm $(OUT)/shaders.json $(OUT)/index.html

# The Store: the pages of the app, from SplashKit. CARGO_FLAGS="--config file" can
# point to a working copy of it.
CARGO_FLAGS ?=
LOCKED ?= --locked
STORE := $(B)/store/wasm32-unknown-emscripten/release/libsite_store.a
SPLASH_NET := $(B)/store/splash-net.js
$(STORE): store/Cargo.toml store/Cargo.lock $(wildcard store/src/*.rs) $(S)/libadwaita
	cd store && PKG_CONFIG_ALLOW_CROSS=1 cargo build $(LOCKED) --release --target wasm32-unknown-emscripten --target-dir $(B)/store $(CARGO_FLAGS)
	@touch $@
# what splash-net needs of the page is in its crate
$(SPLASH_NET): $(STORE) scripts/crate.py
	cp "$$(cd store && cargo metadata $(LOCKED) --format-version 1 $(CARGO_FLAGS) | ../scripts/crate.py splash-net)/web.js" $@

$(APP)/res/site.gresource.xml: scripts/resources.sh app/window.ui content/site.ini $(wildcard app/icons/* app/apps/*)
	scripts/resources.sh $(APP)/res
$(APP)/resources.c: $(APP)/res/site.gresource.xml
	glib-compile-resources --generate-source --sourcedir=$(APP)/res --target=$@ $<
# the one font of the interface, all weights, without the scripts the site does not use
$(APP)/fs/fonts/AdwaitaSans.ttf: Makefile versions app/fonts.conf
	@mkdir -p $(@D) && cp app/fonts.conf $(@D)
	$(PYFTSUBSET) $(SRC)/adwaita-fonts/sans/AdwaitaSans-Regular.ttf --output-file=$@ \
	  --unicodes=U+0020-024F,U+2000-206F,U+20AC,U+2122,U+2190-2193,U+2212,U+25CF,U+2605,U+2606 --layout-features=kern,liga,calt,ccmp,mark,mkmk,locl,tnum
$(APP)/fs/schemas/gschemas.compiled: $(S)/libadwaita
	@mkdir -p $(@D) && glib-compile-schemas --targetdir=$(@D) $(PREFIX)/share/glib-2.0/schemas

# libadwaita as a whole, for its style sheets that nothing refers to; it has its own
# copy of four functions of GtkBuilder, so multiple definitions are fine
$(OUT)/site.wasm: $(STORE) $(SPLASH_NET) app/main.c app/library.js port/gdk-web/library.js $(APP)/resources.c $(APP)/fs/fonts/AdwaitaSans.ttf $(APP)/fs/schemas/gschemas.compiled $(S)/libadwaita
	@mkdir -p $(OUT)
	emcc $(CF) $(LINK) app/main.c $(APP)/resources.c $$(pkg-config --static --cflags --libs libadwaita-1 | sed 's/-Wl,--export-dynamic//g') -o $(OUT)/site.mjs \
	  --js-library port/gdk-web/library.js --js-library app/library.js \
	  --preload-file $(APP)/fs/fonts@/fonts --preload-file $(APP)/fs/schemas@/schemas \
	  -Wl,--allow-multiple-definition -Wl,--whole-archive -ladwaita-1 -Wl,--no-whole-archive $(STORE) --js-library $(SPLASH_NET) \
  -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=64MB -sSTACK_SIZE=1MB \
	  -sEMULATE_FUNCTION_POINTER_CASTS -sBINARYEN_EXTRA_PASSES=--pass-arg=max-func-params@20 \
	  -sEXPORTED_FUNCTIONS=_main,_malloc,_free -sEXPORTED_RUNTIME_METHODS=callMain,HEAPU8,HEAP32,HEAPU32,UTF8ToString,stringToNewUTF8
	@# apart from emcc, whose own -O2 trips over the emulation of function casts
	$(WASM_OPT) $(WASM_FEATURES) -Os $@ -o $@.new && mv $@.new $@
$(OUT)/shaders.json: port/webgpu/shaders.mjs versions
	@mkdir -p $(OUT)
	NAGA=$(NAGA) node port/webgpu/shaders.mjs $(SRC)/gtk $@
$(OUT)/index.html: web/index.html web/main.mjs web/keyboard.mjs web/settings.mjs content/site.ini scripts/page.py $(wildcard web/images/*) port/gdk-web/gdk-web.mjs port/webgpu/gl.mjs
	@mkdir -p $(OUT)
	cp -r web/main.mjs web/keyboard.mjs web/settings.mjs web/favicon.png web/images port/gdk-web/gdk-web.mjs port/webgpu/gl.mjs $(OUT)/
	scripts/page.py content/site.ini web/index.html > $@
