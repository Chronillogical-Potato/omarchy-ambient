PREFIX ?= /usr/local
DESTDIR ?=
# The selector plugin loads from a directory named after it: the shell caches
# QML by path, so a new release must not reuse the old one.
VERSION ?= 0.7.4

BUILD := build
VENDOR := vendor/gtk4-layer-shell
PROTOCOLS := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
LAYER_XML := $(VENDOR)/protocol/wlr-layer-shell-unstable-v1.xml \
	$(PROTOCOLS)/stable/xdg-shell/xdg-shell.xml \
	$(PROTOCOLS)/staging/ext-session-lock/ext-session-lock-v1.xml
DISMISS_XML := $(PROTOCOLS)/staging/ext-idle-notify/ext-idle-notify-v1.xml
SVG_EXTRA_XML := $(PROTOCOLS)/staging/fractional-scale/fractional-scale-v1.xml \
	$(PROTOCOLS)/stable/viewporter/viewporter.xml
SVG_XML := $(VENDOR)/protocol/wlr-layer-shell-unstable-v1.xml \
	$(PROTOCOLS)/stable/xdg-shell/xdg-shell.xml \
	$(SVG_EXTRA_XML)
# The zero-GL video engine: dmabuf buffers, crossfades with an alpha
# multiplier, and a one-pixel placeholder.
VDIRECT_EXTRA_XML := $(PROTOCOLS)/stable/linux-dmabuf/linux-dmabuf-v1.xml \
	$(PROTOCOLS)/staging/alpha-modifier/alpha-modifier-v1.xml \
	$(PROTOCOLS)/staging/single-pixel-buffer/single-pixel-buffer-v1.xml
XML := $(LAYER_XML) $(DISMISS_XML) $(SVG_EXTRA_XML) $(VDIRECT_EXTRA_XML)

protocol_headers = $(patsubst %,$(BUILD)/%-client.h,$(basename $(notdir $(1))))
protocol_glue = $(patsubst %,$(BUILD)/%.c,$(basename $(notdir $(1))))

SOURCES := layer/omarchy-ambient-layer.c $(wildcard $(VENDOR)/src/*.c) $(call protocol_glue,$(LAYER_XML))
DISMISS_SOURCES := dismiss/omarchy-ambient-dismiss.c $(call protocol_glue,$(DISMISS_XML))
SVG_SOURCES := svg/omarchy-ambient-svg.c $(call protocol_glue,$(SVG_XML))
SVG_DEPS := librsvg-2.0 cairo libxml-2.0 egl glesv2 wayland-client wayland-egl
# The native GLES 3.0 renderer of crystal-drift and signal-field: no WebKit,
# GTK, librsvg or cairo.
GL_XML := $(SVG_XML)
GL_SOURCES := gl/omarchy-ambient-gl.c $(call protocol_glue,$(GL_XML))
GL_DEPS := egl glesv2 wayland-client wayland-egl
VIDEO_XML := $(SVG_XML)
VIDEO_SOURCES := video/omarchy-ambient-video.c $(call protocol_glue,$(VIDEO_XML))
VIDEO_HEADERS := video/drm_dpms.h video/source_res.h video/still_decode.h video/transcode.h
VIDEO_DEPS := mpv libavformat libavcodec libswscale libavutil epoxy egl wayland-client wayland-egl
HAVE_VIDEO := $(shell pkg-config --exists $(VIDEO_DEPS) 2>/dev/null && echo yes)
# omarchy-ambient-vdirect links wayland-client, libva and libav* only: no
# libmpv, EGL, GL or epoxy. With SLIM_FFMPEG_DIR (the prefix
# video/build-slim-ffmpeg.sh installs into) libav* is linked statically from
# there instead of the system's shared libraries.
VDIRECT_XML := $(SVG_XML) $(VDIRECT_EXTRA_XML)
VDIRECT_SOURCES := video/omarchy-ambient-vdirect.c $(call protocol_glue,$(VDIRECT_XML))
VDIRECT_HEADERS := video/drm_dpms.h video/still_decode.h video/transcode.h video/vdirect_util.h
VDIRECT_SYS_DEPS := libva libva-drm wayland-client
VDIRECT_AV_DEPS := libavformat libavcodec libswscale libavutil
SLIM_FFMPEG_DIR ?=
ifneq ($(SLIM_FFMPEG_DIR),)
SLIM_FFMPEG_ABS := $(abspath $(SLIM_FFMPEG_DIR))
VDIRECT_AV_CFLAGS := -I$(SLIM_FFMPEG_ABS)/include
# The archives by path, so no shared libav* on the system is ever picked up;
# their own system dependencies (libva, zlib, libm) stay shared.
VDIRECT_AV_LIBS := $(SLIM_FFMPEG_ABS)/lib/libavformat.a $(SLIM_FFMPEG_ABS)/lib/libavcodec.a \
	$(SLIM_FFMPEG_ABS)/lib/libswscale.a $(SLIM_FFMPEG_ABS)/lib/libavutil.a -lz
HAVE_VDIRECT := $(shell test -f $(SLIM_FFMPEG_ABS)/lib/libavcodec.a && pkg-config --exists $(VDIRECT_SYS_DEPS) 2>/dev/null && echo yes)
# The static archives were built with -ffunction-sections -fdata-sections:
# the linker keeps only what the engine reaches.
VDIRECT_OPT_CFLAGS := -Os -ffunction-sections -fdata-sections
VDIRECT_OPT_LDFLAGS := -Wl,--gc-sections
else
VDIRECT_AV_CFLAGS := $(shell pkg-config --cflags $(VDIRECT_AV_DEPS) 2>/dev/null)
VDIRECT_AV_LIBS := $(shell pkg-config --libs $(VDIRECT_AV_DEPS) 2>/dev/null)
HAVE_VDIRECT := $(shell pkg-config --exists $(VDIRECT_SYS_DEPS) $(VDIRECT_AV_DEPS) 2>/dev/null && echo yes)
VDIRECT_OPT_CFLAGS :=
VDIRECT_OPT_LDFLAGS :=
endif

CFLAGS ?= -O2
CFLAGS += -std=gnu11 -fPIC -Wall -I$(BUILD) -I$(VENDOR)/src $(shell pkg-config --cflags wayland-client)
LDLIBS := $(shell pkg-config --libs wayland-client)

LAYER := $(BUILD)/omarchy-ambient-layer.so
DISMISS := $(BUILD)/omarchy-ambient-dismiss
SVG := $(BUILD)/omarchy-ambient-svg
GL := $(BUILD)/omarchy-ambient-gl
VIDEO := $(BUILD)/omarchy-ambient-video
VDIRECT := $(BUILD)/omarchy-ambient-vdirect

SELECTOR := contrib/background-selector
NATIVE_SRC := $(SELECTOR)/live-preview/native/AmbientCells
NATIVE := $(BUILD)/native/libambientcells.so
QT_MODULES := Qt6Quick Qt6Qml Qt6Gui
QT_LIBEXEC ?= /usr/lib/qt6
HAVE_QT := $(shell pkg-config --exists $(QT_MODULES) 2>/dev/null && [ -x $(QT_LIBEXEC)/moc ] && [ -x $(QT_LIBEXEC)/rcc ] && [ -x $(QT_LIBEXEC)/bin/qsb ] && echo yes)
PLUGIN_DIR = $(DESTDIR)$(PREFIX)/share/omarchy-ambient/plugin
# The selector card shader ships compiled beside its source, so the plugin
# installs without Qt's shader tools; with them, it is rebuilt when it changes.
# Every GLSL variant from ES 100 (Intel crocus) up, plus HLSL and MSL.
SHADER_DIR := $(SELECTOR)/live-preview/shaders
MORPH_QSB := $(SHADER_DIR)/morphcard.frag.qsb
QSB_TARGETS := --glsl "100 es,120,150,300 es" --hlsl 50 --msl 12
HAVE_QSB := $(shell [ -x $(QT_LIBEXEC)/bin/qsb ] && echo yes)

all: $(LAYER) $(DISMISS) $(SVG) $(GL) video vdirect native shaders

$(BUILD):
	mkdir -p $@

$(BUILD)/%-client.h: | $(BUILD)
	wayland-scanner client-header $(filter %/$*.xml,$(XML)) $@

$(BUILD)/%.c: | $(BUILD)
	wayland-scanner private-code $(filter %/$*.xml,$(XML)) $@

$(LAYER): $(SOURCES) $(call protocol_headers,$(LAYER_XML))
	$(CC) $(CFLAGS) $(LDFLAGS) -shared -o $@ $(SOURCES) $(LDLIBS)

$(DISMISS): $(DISMISS_SOURCES) $(call protocol_headers,$(DISMISS_XML))
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(DISMISS_SOURCES) $(LDLIBS)

$(SVG): $(SVG_SOURCES) svg/theme.h svg/layers.h svg/fps_hud.h video/drm_dpms.h $(call protocol_headers,$(SVG_XML))
	$(CC) $(CFLAGS) -Wextra -Ivideo $(shell pkg-config --cflags $(SVG_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(SVG_SOURCES) $(shell pkg-config --libs $(SVG_DEPS)) -lm

$(GL): $(GL_SOURCES) svg/theme.h svg/fps_hud.h video/drm_dpms.h $(call protocol_headers,$(GL_XML))
	$(CC) $(CFLAGS) -Wextra -Isvg -Ivideo $(shell pkg-config --cflags $(GL_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(GL_SOURCES) $(shell pkg-config --libs $(GL_DEPS)) -lm

ifeq ($(HAVE_VIDEO),yes)
video: $(VIDEO)
else
video:
	@echo "No libmpv/libav/epoxy development files: native video wallpapers unavailable" >&2
endif

$(VIDEO): $(VIDEO_SOURCES) $(VIDEO_HEADERS) $(call protocol_headers,$(VIDEO_XML))
	$(CC) $(CFLAGS) -Wextra -Ivideo $(shell pkg-config --cflags $(VIDEO_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(VIDEO_SOURCES) $(shell pkg-config --libs $(VIDEO_DEPS)) -lpthread -lm

ifeq ($(HAVE_VDIRECT),yes)
vdirect: $(VDIRECT)
else
vdirect:
	@echo "No libva/libav development files: the zero-GL video engine is unavailable" >&2
endif

# Protocol callbacks receive arguments they have no use for: unused
# parameters are the one warning not worth spelling out.
$(VDIRECT): $(VDIRECT_SOURCES) $(VDIRECT_HEADERS) $(call protocol_headers,$(VDIRECT_XML))
	$(CC) $(CFLAGS) $(VDIRECT_OPT_CFLAGS) -Wextra -Wno-unused-parameter -Ivideo $(VDIRECT_AV_CFLAGS) $(shell pkg-config --cflags $(VDIRECT_SYS_DEPS)) $(LDFLAGS) $(VDIRECT_OPT_LDFLAGS) -Wl,--as-needed -o $@ $(VDIRECT_SOURCES) $(VDIRECT_AV_LIBS) $(shell pkg-config --libs $(VDIRECT_SYS_DEPS)) -lpthread -lm

# The GPU painter for the carousel previews. Without Qt's development files
# and shader tools the carousel draws them with Canvas instead.
ifeq ($(HAVE_QT),yes)
native: $(NATIVE)
else
native:
	@echo "No Qt 6 development files or shader tools: the selector previews use Canvas" >&2
endif

$(NATIVE): $(NATIVE_SRC)/cellpreview.cpp $(NATIVE_SRC)/cells.vert $(NATIVE_SRC)/cells.frag $(NATIVE_SRC)/cells.qrc | $(BUILD)
	rm -rf $(BUILD)/native-src && mkdir -p $(BUILD)/native-src $(BUILD)/native
	cp $(NATIVE_SRC)/cellpreview.cpp $(NATIVE_SRC)/cells.vert $(NATIVE_SRC)/cells.frag $(NATIVE_SRC)/cells.qrc $(BUILD)/native-src/
	cd $(BUILD)/native-src && for stage in vert frag; do $(QT_LIBEXEC)/bin/qsb --glsl "100 es,120,150" -o cells.$$stage.qsb cells.$$stage || exit 1; done
	cd $(BUILD)/native-src && $(QT_LIBEXEC)/rcc -name ambientcells cells.qrc -o qrc_cells.cpp
	$(QT_LIBEXEC)/moc $(shell pkg-config --cflags $(QT_MODULES) 2>/dev/null) $(BUILD)/native-src/cellpreview.cpp -o $(BUILD)/native-src/cellpreview.moc
	$(CXX) $(CXXFLAGS) -O2 -std=c++17 -fPIC -shared -I$(BUILD)/native-src $(BUILD)/native-src/cellpreview.cpp $(BUILD)/native-src/qrc_cells.cpp -o $@ $(LDFLAGS) $(shell pkg-config --cflags --libs $(QT_MODULES) 2>/dev/null)

ifeq ($(HAVE_QSB),yes)
shaders: $(MORPH_QSB)

$(MORPH_QSB): $(SHADER_DIR)/morphcard.frag
	$(QT_LIBEXEC)/bin/qsb $(QSB_TARGETS) -o $@ $<
else
shaders:
	@echo "No Qt shader tools: installing the prebuilt $(MORPH_QSB)" >&2
endif

install: install-core install-selector

install-core: $(LAYER) $(DISMISS) $(SVG) $(GL) video vdirect
	install -Dm755 bin/omarchy-ambient $(DESTDIR)$(PREFIX)/bin/omarchy-ambient
	install -Dm755 $(LAYER) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/omarchy-ambient-layer.so
	install -Dm755 $(DISMISS) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/omarchy-ambient-dismiss
	install -Dm755 $(SVG) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/svg/omarchy-ambient-svg
	install -Dm755 $(GL) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/gl/omarchy-ambient-gl
	if [ -x $(VIDEO) ]; then \
		install -Dm755 $(VIDEO) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/video/omarchy-ambient-video; \
	fi
	if [ -x $(VDIRECT) ]; then \
		install -Dm755 $(VDIRECT) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/video/omarchy-ambient-vdirect; \
	fi
	mkdir -p $(DESTDIR)$(PREFIX)/share/omarchy-ambient
	cp -r sources $(DESTDIR)$(PREFIX)/share/omarchy-ambient/
	# The host of HTML scenes, the runtime it puts in front of them, and the
	# Three.js they import.
	install -Dm755 web/host.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/host.py
	install -Dm644 web/runtime.js $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/runtime.js
	if [ -f web/svg-stage.html ]; then \
		install -Dm644 web/svg-stage.html $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/svg-stage.html; \
	fi
	install -Dm644 -t $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/lib/three web/lib/three/*
	# What omarchy-bg-live installed. Not all of share/omarchy-bg-live: with
	# PREFIX=~/.local that is where the sources keep their downloads too.
	rm -rf $(DESTDIR)$(PREFIX)/bin/omarchy-bg-live $(DESTDIR)$(PREFIX)/lib/omarchy-bg-live $(DESTDIR)$(PREFIX)/share/omarchy-bg-live/sources

# The background selector: a command, the Omarchy shell plugin it opens, and
# the posters of the scenes. omarchy-ambient selector enable links the plugin
# for the user.
install-selector: native shaders | $(BUILD)
	install -Dm755 $(SELECTOR)/background_selector.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/background_selector.py
	install -Dm755 $(SELECTOR)/run-preview.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/run-preview.py
	install -Dm644 $(SELECTOR)/catalog.json $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/catalog.json
	# The renderer runs the previews under this name.
	ln -sfn $(PREFIX)/bin/omarchy-ttfx-layer $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/ttfx-ambient-preview
	mkdir -p $(DESTDIR)$(PREFIX)/share/omarchy-ambient/posters
	install -m644 $(SELECTOR)/posters/* $(DESTDIR)$(PREFIX)/share/omarchy-ambient/posters/
	printf '%s\n' '#!/bin/bash' \
		'# The background selector of omarchy-ambient, with the files this package installed.' \
		'export OMARCHY_AMBIENT_BIN=$(PREFIX)/bin/omarchy-ambient' \
		'export OMARCHY_AMBIENT_POSTERS=$(PREFIX)/share/omarchy-ambient/posters' \
		'export OMARCHY_AMBIENT_SOURCES=$(PREFIX)/share/omarchy-ambient/sources' \
		'if [[ -x $$OMARCHY_AMBIENT_BIN ]]; then' \
		'  case $${1:-} in' \
		'    --preview-web)   (( $$# == 4 || $$# == 5 )) && { shift; exec "$$OMARCHY_AMBIENT_BIN" preview "$$@"; } ;;' \
		'    --preview-video) (( $$# == 4 || $$# == 5 )) && exec "$$OMARCHY_AMBIENT_BIN" preview video "$$3" "$$4" "$${5:-0}" "$$2" ;;' \
		'    --restore)       (( $$# == 1 )) && exec "$$OMARCHY_AMBIENT_BIN" restore ;;' \
		'  esac' \
		'fi' \
		'exec python3 $(PREFIX)/lib/omarchy-ambient/selector/background_selector.py "$$@"' >$(BUILD)/omarchy-ambient-select
	install -Dm755 $(BUILD)/omarchy-ambient-select $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-select
	ln -sfn omarchy-ambient-select $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-background-select
	rm -rf $(PLUGIN_DIR) && mkdir -p $(PLUGIN_DIR)/v$(VERSION)/bin
	# Every QML file and script: Service, BackgroundSwitcher, MorphCard,
	# SelectorModel and PreviewGrid.
	install -m644 $(SELECTOR)/live-preview/*.qml $(SELECTOR)/live-preview/*.js $(PLUGIN_DIR)/v$(VERSION)/
	install -Dm644 $(MORPH_QSB) $(PLUGIN_DIR)/v$(VERSION)/shaders/morphcard.frag.qsb
	install -m755 $(SELECTOR)/live-preview/bin/list.sh $(PLUGIN_DIR)/v$(VERSION)/bin/list.sh
	printf '%s\n' '#!/bin/bash' 'exec $(PREFIX)/bin/omarchy-ambient-select "$$@"' >$(PLUGIN_DIR)/v$(VERSION)/bin/select
	chmod 755 $(PLUGIN_DIR)/v$(VERSION)/bin/select
	ln -sfn $(PREFIX)/lib/omarchy-ambient/selector/ttfx-ambient-preview $(PLUGIN_DIR)/v$(VERSION)/bin/preview-daemon
	if [ -f $(NATIVE) ]; then \
		install -Dm755 $(NATIVE) $(PLUGIN_DIR)/v$(VERSION)/native/AmbientCells/libambientcells.so; \
		install -m644 $(NATIVE_SRC)/qmldir $(PLUGIN_DIR)/v$(VERSION)/native/AmbientCells/qmldir; \
	fi
	jq --arg v $(VERSION) '.version = $$v | .entryPoints.service = "v\($$v)/Service.qml"' \
		$(SELECTOR)/live-preview/manifest.json >$(PLUGIN_DIR)/manifest.json

uninstall:
	rm -rf $(DESTDIR)$(PREFIX)/bin/omarchy-ambient $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-select $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-background-select $(DESTDIR)$(PREFIX)/lib/omarchy-ambient $(DESTDIR)$(PREFIX)/share/omarchy-ambient

test:
	@for test in test/*-test.sh; do bash "$$test" || exit 1; done

clean:
	rm -rf $(BUILD)

.PHONY: all video vdirect native shaders install install-core install-selector uninstall test clean
