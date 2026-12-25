PREFIX ?= /usr/local
DESTDIR ?=
# The selector plugin loads from a directory named after it: the shell caches
# QML by path, so a new release must not reuse the old one.
VERSION ?= 0.9.15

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
VIDEO_HEADERS := layer/fps_label.h svg/fps_text.h video/drm_dpms.h video/source_res.h video/still_decode.h video/transcode.h
VIDEO_DEPS := mpv libavformat libavcodec libswscale libavutil epoxy egl wayland-client wayland-egl
HAVE_VIDEO := $(shell pkg-config --exists $(VIDEO_DEPS) 2>/dev/null && echo yes)
# omarchy-ambient-vdirect links wayland-client, libva and libav* only: no
# libmpv, EGL, GL or epoxy. Path C (vdirect_egl.h) loads libEGL.so.1 and
# libwayland-egl.so.1 with dlopen when, and only when, it is chosen, and a
# clip played with sound (vdirect_audio.h) loads libpipewire-0.3.so.0 the
# same way, so none of them may ever be NEEDED, nor libpulse (checked after
# the link). The PipeWire headers are compile-time only: without them the
# engine builds, and every sound plays muted. With SLIM_FFMPEG_DIR (the prefix
# video/build-slim-ffmpeg.sh installs into) libav* and libswresample are
# linked statically from there instead of the system's shared libraries.
VDIRECT_XML := $(SVG_XML) $(VDIRECT_EXTRA_XML)
VDIRECT_SOURCES := video/omarchy-ambient-vdirect.c $(call protocol_glue,$(VDIRECT_XML))
VDIRECT_HEADERS := layer/fps_label.h svg/fps_text.h video/drm_dpms.h video/still_decode.h video/tile_damage.h video/transcode.h video/vdirect_util.h \
	video/vdirect_egl.h video/vdirect_shm.h video/vdirect_audio.h
VDIRECT_SYS_DEPS := libva libva-drm wayland-client
VDIRECT_AV_DEPS := libavformat libavcodec libswscale libswresample libavutil
# Headers only (types, SPA pod builders): no -lpipewire, ever.
VDIRECT_PW_CFLAGS := $(shell pkg-config --exists libpipewire-0.3 2>/dev/null && echo -DOM_VD_HAVE_PIPEWIRE=1 $$(pkg-config --cflags libpipewire-0.3))
SLIM_FFMPEG_DIR ?=
ifneq ($(SLIM_FFMPEG_DIR),)
SLIM_FFMPEG_ABS := $(abspath $(SLIM_FFMPEG_DIR))
VDIRECT_AV_CFLAGS := -I$(SLIM_FFMPEG_ABS)/include
# The archives by path, so no shared libav* on the system is ever picked up;
# their own system dependencies (libva, zlib, libdav1d if built, libm) stay shared.
SLIM_DAV1D_LIB := $(shell grep -q 'dav1d' "$(SLIM_FFMPEG_ABS)/lib/pkgconfig/libavcodec.pc" 2>/dev/null && echo -ldav1d)
# libswresample.a: a slim build from before the audio decoders has none, and
# the engine then links the system's (shared) one as a last resort.
SLIM_SWR_LIB := $(shell test -f "$(SLIM_FFMPEG_ABS)/lib/libswresample.a" && echo "$(SLIM_FFMPEG_ABS)/lib/libswresample.a" || echo -lswresample)
VDIRECT_AV_LIBS := $(SLIM_FFMPEG_ABS)/lib/libavformat.a $(SLIM_FFMPEG_ABS)/lib/libavcodec.a \
	$(SLIM_FFMPEG_ABS)/lib/libswscale.a $(SLIM_SWR_LIB) $(SLIM_FFMPEG_ABS)/lib/libavutil.a $(SLIM_DAV1D_LIB) -lz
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
CXXFLAGS ?= -O2
CFLAGS += -std=gnu11 -fPIC -Wall -I$(BUILD) -I$(VENDOR)/src $(shell pkg-config --cflags wayland-client)
LDLIBS := $(shell pkg-config --libs wayland-client)

LAYER := $(BUILD)/omarchy-ambient-layer.so
DISMISS := $(BUILD)/omarchy-ambient-dismiss
SVG := $(BUILD)/omarchy-ambient-svg
GL := $(BUILD)/omarchy-ambient-gl
VIDEO := $(BUILD)/omarchy-ambient-video
VDIRECT := $(BUILD)/omarchy-ambient-vdirect
WPE := $(BUILD)/omarchy-ambient-wpe
WPE_XML := $(SVG_XML) $(PROTOCOLS)/stable/linux-dmabuf/linux-dmabuf-v1.xml
WPE_SOURCES := web/omarchy-ambient-wpe.c $(call protocol_glue,$(WPE_XML))
WPE_DEPS := wpe-webkit-2.0 wpe-platform-2.0 wayland-client
HAVE_WPE := $(shell pkg-config --exists $(WPE_DEPS) 2>/dev/null && echo yes)

# Generic browser-less JS + Direct WebGL2/GLES3 runtime (JSC Raw C API + Cairo + libxml2).
JSGL := $(BUILD)/omarchy-ambient-jsgl
JSGL_XML := $(SVG_XML)
JSGL_SOURCES := jsgl/jsgl_main.c jsgl/jsgl_webgl2.c jsgl/jsgl_canvas2d.c jsgl/jsgl_esm.c jsgl/jsgl_worker.c jsgl/jsgl_hud.c jsgl/jsgl_audio.c $(call protocol_glue,$(JSGL_XML))
JSGL_DEPS := javascriptcoregtk-4.1 wayland-client wayland-egl egl glesv2 cairo pangocairo libxml-2.0 xkbcommon
HAVE_JSGL := $(shell pkg-config --exists $(JSGL_DEPS) 2>/dev/null && echo yes)

# Native C11 WebKit2GTK 4.1 host for HTML/Three.js scenes (zero Python).
WEB := $(BUILD)/omarchy-ambient-web
WEB_SOURCES := web/omarchy-ambient-web.c
WEB_DEPS := webkit2gtk-4.1 gtk+-3.0 gio-2.0 glib-2.0
HAVE_WEB := $(shell pkg-config --exists $(WEB_DEPS) 2>/dev/null && echo yes)

# Minimal PipeWire-backed GStreamer autoaudiosink shim so WebKitGTK Web Audio
# works out of the box on stock Omarchy without installing gst-plugins-good.
GST_SHIM := $(BUILD)/gst/libgstambientautoaudio.so
GST_SHIM_SRC := web/gst-autoaudiosink-pipewire.c
HAVE_GST := $(shell pkg-config --exists gstreamer-1.0 2>/dev/null && echo yes)

SELECTOR := contrib/background-selector
SELECTOR_BIN := $(BUILD)/omarchy-ambient-selector
SELECTOR_SRC := $(SELECTOR)/selector.cpp
NATIVE_SRC := $(SELECTOR)/live-preview/native/AmbientCells
NATIVE := $(BUILD)/native/libambientcells.so
QT_MODULES := Qt6Quick Qt6Qml Qt6Gui
QT_LIBEXEC ?= /usr/lib/qt6
HAVE_QT := $(shell pkg-config --exists $(QT_MODULES) 2>/dev/null && [ -x $(QT_LIBEXEC)/moc ] && [ -x $(QT_LIBEXEC)/rcc ] && [ -x $(QT_LIBEXEC)/bin/qsb ] && echo yes)

# Native Qt Quick / Qt Quick 3D drop-in scene runner (no compile-time Qt6Quick3D link).
QML_BIN := $(BUILD)/omarchy-ambient-qml
QML_SRC := qml/omarchy-ambient-qml.cpp
QML_HDR := qml/ambient_input.h qml/flock.h
QML_MOC := $(BUILD)/omarchy-ambient-qml.moc
QML_HDR_MOC := $(BUILD)/moc_ambient_input.cpp $(BUILD)/moc_flock.cpp
QML_MODULES := Qt6Quick Qt6Qml Qt6Gui Qt6Core
HAVE_QML := $(shell pkg-config --exists $(QML_MODULES) 2>/dev/null && [ -x $(QT_LIBEXEC)/moc ] && [ -f /usr/include/LayerShellQt/window.h ] && (ldconfig -p 2>/dev/null | grep -q libLayerShellQtInterface || [ -e /usr/lib/libLayerShellQtInterface.so ] || [ -e /usr/local/lib/libLayerShellQtInterface.so ]) && echo yes)
PLUGIN_DIR = $(DESTDIR)$(PREFIX)/share/omarchy-ambient/plugin
# The selector card shader ships compiled beside its source, so the plugin
# installs without Qt's shader tools; with them, it is rebuilt when it changes.
# Every GLSL variant from ES 100 (Intel crocus) up, plus HLSL and MSL.
SHADER_DIR := $(SELECTOR)/live-preview/shaders
MORPH_QSB_PREBUILT := $(SHADER_DIR)/morphcard.frag.qsb
MORPH_QSB_BUILT := $(BUILD)/morphcard.frag.qsb
QSB_TARGETS := --glsl "100 es,120,150,300 es" --hlsl 50 --msl 12
HAVE_QSB := $(shell [ -x $(QT_LIBEXEC)/bin/qsb ] && echo yes)
ifeq ($(HAVE_QSB),yes)
MORPH_QSB := $(MORPH_QSB_BUILT)
else
MORPH_QSB := $(MORPH_QSB_PREBUILT)
endif

all: $(LAYER) $(DISMISS) $(SVG) $(GL) $(SELECTOR_BIN) web jsgl qml video vdirect wpe native shaders

$(BUILD):
	mkdir -p $@

$(BUILD)/%-client.h: | $(BUILD)
	wayland-scanner client-header $(filter %/$*.xml,$(XML)) $@

$(BUILD)/%.c: | $(BUILD)
	wayland-scanner private-code $(filter %/$*.xml,$(XML)) $@

$(LAYER): $(SOURCES) layer/fps_label.h svg/fps_text.h $(call protocol_headers,$(LAYER_XML))
	$(CC) $(CFLAGS) $(LDFLAGS) -shared -o $@ $(SOURCES) $(LDLIBS)

$(DISMISS): $(DISMISS_SOURCES) $(call protocol_headers,$(DISMISS_XML))
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(DISMISS_SOURCES) $(LDLIBS)

$(SVG): $(SVG_SOURCES) svg/theme.h svg/layers.h svg/layer_cache.h svg/still_probe.h svg/still_webp.h svg/fps_hud.h svg/fps_text.h video/drm_dpms.h $(call protocol_headers,$(SVG_XML))
	$(CC) $(CFLAGS) -Wextra -Ivideo $(shell pkg-config --cflags $(SVG_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(SVG_SOURCES) $(shell pkg-config --libs $(SVG_DEPS)) -lm

$(GL): $(GL_SOURCES) svg/theme.h svg/fps_hud.h svg/fps_text.h video/drm_dpms.h $(call protocol_headers,$(GL_XML))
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
	$(CC) $(CFLAGS) $(VDIRECT_OPT_CFLAGS) -Wextra -Wno-unused-parameter -Ivideo $(VDIRECT_AV_CFLAGS) $(VDIRECT_PW_CFLAGS) $(shell pkg-config --cflags $(VDIRECT_SYS_DEPS)) $(LDFLAGS) $(VDIRECT_OPT_LDFLAGS) -Wl,--as-needed -o $@ $(VDIRECT_SOURCES) $(VDIRECT_AV_LIBS) $(shell pkg-config --libs $(VDIRECT_SYS_DEPS)) -ldl -lpthread -lm
	@if command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -Eq 'libEGL|libGLES|libGL\.|libwayland-egl|libmpv|libepoxy|libpipewire|libpulse'; then \
		echo "$@ must not link EGL, GLES, wayland-egl, libmpv, libpipewire or libpulse (they are dlopened):" >&2; \
		readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi
	@if [ -n "$(SLIM_FFMPEG_DIR)" ] && [ -f "$(SLIM_FFMPEG_ABS)/lib/libswresample.a" ] && command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -q 'libav\|libswscale\|libswresample'; then \
		echo "$@ must link the slim FFmpeg statically:" >&2; readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi

ifeq ($(HAVE_WPE),yes)
wpe: $(WPE)
else
wpe:
	@echo "No wpewebkit development files: HTML scenes use omarchy-ambient-web (WebKitGTK)" >&2
endif

$(WPE): $(WPE_SOURCES) $(call protocol_headers,$(WPE_XML))
	$(CC) $(CFLAGS) -Wextra -Wno-unused-parameter $(shell pkg-config --cflags $(WPE_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(WPE_SOURCES) $(shell pkg-config --libs $(WPE_DEPS)) -lm
	@if command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -Eq 'libgtk|libgdk|libEGL|libGLES|libGL\.|libwayland-egl|libpython'; then \
		echo "$@ must not link GTK, EGL, GLES, wayland-egl or Python:" >&2; \
		readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi

ifeq ($(HAVE_JSGL),yes)
jsgl: $(JSGL)
else
jsgl:
	@echo "No javascriptcoregtk-4.1/EGL/Cairo/libxml2 development files: omarchy-ambient-jsgl unavailable" >&2
endif

$(JSGL): $(JSGL_SOURCES) jsgl/jsgl.h svg/theme.h svg/fps_hud.h svg/fps_text.h $(call protocol_headers,$(JSGL_XML)) | $(BUILD)
	$(CC) $(CFLAGS) -Wextra -Wno-unused-parameter -Isvg $(VDIRECT_PW_CFLAGS) $(shell pkg-config --cflags $(JSGL_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(JSGL_SOURCES) $(shell pkg-config --libs $(JSGL_DEPS)) -ldl -lpthread -lm
	@if command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -Eq 'libwebkit|libgtk|libgdk|libgstreamer|libpipewire|libpulse|libpython'; then \
		echo "$@ must not link WebKit, GTK, GStreamer, PipeWire, PulseAudio or Python:" >&2; \
		readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi

ifeq ($(HAVE_WEB),yes)
ifeq ($(HAVE_GST),yes)
web: $(WEB) $(GST_SHIM)
else
web: $(WEB)
endif
else
web:
	@echo "No webkit2gtk-4.1 development files: native WebKitGTK HTML host unavailable" >&2
endif

$(GST_SHIM): $(GST_SHIM_SRC) | $(BUILD)
	mkdir -p $(BUILD)/gst
	$(CC) $(CFLAGS) -shared -Wextra -Wno-unused-parameter $(shell pkg-config --cflags gstreamer-1.0) $(LDFLAGS) -Wl,--as-needed -o $@ $(GST_SHIM_SRC) $(shell pkg-config --libs gstreamer-1.0)

$(WEB): $(WEB_SOURCES) | $(BUILD)
	$(CC) $(CFLAGS) -Wextra -Wno-unused-parameter $(shell pkg-config --cflags $(WEB_DEPS)) $(LDFLAGS) -Wl,--as-needed -o $@ $(WEB_SOURCES) $(shell pkg-config --libs $(WEB_DEPS)) -lpthread -lm
	@if command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -Eq 'libpython'; then \
		echo "$@ must not link Python:" >&2; \
		readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi

$(SELECTOR_BIN): $(SELECTOR_SRC) | $(BUILD)
	$(CXX) $(CXXFLAGS) -std=c++17 -Wall -Wextra -Wno-unused-parameter $(LDFLAGS) -Wl,--as-needed -o $@ $(SELECTOR_SRC) -lpthread
	@if command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -Eq 'libpython'; then \
		echo "$@ must not link Python:" >&2; \
		readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi

ifeq ($(HAVE_QML),yes)
qml: $(QML_BIN)
else
qml:
	@echo "No Qt 6 Quick/Qml/LayerShellQt development files: omarchy-ambient-qml unavailable" >&2
endif

$(QML_MOC): $(QML_SRC) | $(BUILD)
	$(QT_LIBEXEC)/moc $(shell pkg-config --cflags $(QML_MODULES) 2>/dev/null) $(QML_SRC) -o $@

$(QML_HDR_MOC): $(BUILD)/moc_%.cpp: qml/%.h | $(BUILD)
	$(QT_LIBEXEC)/moc $(shell pkg-config --cflags $(QML_MODULES) 2>/dev/null) -p ../qml $< -o $@

$(QML_BIN): $(QML_SRC) $(QML_HDR) qml/model_store.h $(QML_MOC) $(QML_HDR_MOC) | $(BUILD)
	$(CXX) $(CXXFLAGS) -std=c++17 -fPIC -Wall -Wextra -Wno-unused-parameter -I$(BUILD) $(shell pkg-config --cflags $(QML_MODULES)) $(QML_SRC) -o $@ $(LDFLAGS) -Wl,--as-needed $(shell pkg-config --libs $(QML_MODULES)) -lLayerShellQtInterface
	@if command -v readelf >/dev/null 2>&1 && readelf -d $@ | grep NEEDED | grep -Eq 'Qt6Quick3D|libpython'; then \
		echo "$@ must not link Qt6Quick3D or Python:" >&2; \
		readelf -d $@ | grep NEEDED >&2; rm -f $@; exit 1; fi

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
	$(CXX) $(CXXFLAGS) -std=c++17 -fPIC -shared -I$(BUILD)/native-src $(BUILD)/native-src/cellpreview.cpp $(BUILD)/native-src/qrc_cells.cpp -o $@ $(LDFLAGS) $(shell pkg-config --cflags --libs $(QT_MODULES) 2>/dev/null)

ifeq ($(HAVE_QSB),yes)
shaders: $(MORPH_QSB_BUILT)

$(MORPH_QSB_BUILT): $(SHADER_DIR)/morphcard.frag | $(BUILD)
	$(QT_LIBEXEC)/bin/qsb $(QSB_TARGETS) -o $@ $<
else
shaders:
	@echo "No Qt shader tools: installing the prebuilt $(MORPH_QSB_PREBUILT)" >&2
endif

install: install-core install-selector

install-core: $(LAYER) $(DISMISS) $(SVG) $(GL) web jsgl qml video vdirect wpe
	install -Dm755 bin/omarchy-ambient $(DESTDIR)$(PREFIX)/bin/omarchy-ambient
	install -Dm755 $(LAYER) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/omarchy-ambient-layer.so
	install -Dm755 $(DISMISS) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/omarchy-ambient-dismiss
	install -Dm755 $(SVG) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/svg/omarchy-ambient-svg
	install -Dm755 $(GL) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/gl/omarchy-ambient-gl
	if [ -x $(QML_BIN) ]; then \
		install -Dm755 $(QML_BIN) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/omarchy-ambient-qml; \
		mkdir -p $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/qml-modules/Omarchy/Ambient; \
		install -m644 qml/modules/Omarchy/Ambient/* $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/qml-modules/Omarchy/Ambient/; \
	fi
	if [ -x $(VIDEO) ]; then \
		install -Dm755 $(VIDEO) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/video/omarchy-ambient-video; \
	fi
	if [ -x $(VDIRECT) ]; then \
		install -Dm755 $(VDIRECT) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/video/omarchy-ambient-vdirect; \
	fi
	if [ -x $(WPE) ]; then \
		install -Dm755 $(WPE) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/omarchy-ambient-wpe; \
	fi
	if [ -x $(JSGL) ]; then \
		install -Dm755 $(JSGL) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/omarchy-ambient-jsgl; \
	fi
	if [ -x $(WEB) ]; then \
		install -Dm755 $(WEB) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/omarchy-ambient-web; \
	fi
	if [ -f $(GST_SHIM) ]; then \
		install -Dm755 $(GST_SHIM) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/gst/libgstambientautoaudio.so; \
	fi
	install -dm755 $(DESTDIR)$(PREFIX)/share/omarchy-ambient/sources
	@for d in sources/*/; do \
		[ -d "$$d" ] || continue; \
		name=$$(basename "$$d"); \
		install -dm755 "$(DESTDIR)$(PREFIX)/share/omarchy-ambient/sources/$$name" || exit 1; \
		for f in run pick prepare effects; do \
			if [ -f "$$d$$f" ]; then install -Dm755 "$$d$$f" "$(DESTDIR)$(PREFIX)/share/omarchy-ambient/sources/$$name/$$f" || exit 1; fi; \
		done; \
		for f in source.conf index.html scene.js scene.svg poster.jpg; do \
			if [ -f "$$d$$f" ]; then install -Dm644 "$$d$$f" "$(DESTDIR)$(PREFIX)/share/omarchy-ambient/sources/$$name/$$f" || exit 1; fi; \
		done; \
		for f in "$$d"*.qml "$$d"*.js "$$d"*.vert "$$d"*.frag "$$d"*.png; do \
			if [ -f "$$f" ]; then install -m644 "$$f" "$(DESTDIR)$(PREFIX)/share/omarchy-ambient/sources/$$name/" || exit 1; fi; \
		done; \
	done
	# The native HTML scene host, the runtime it puts in front of scenes,
	# and the Three.js they import (remove legacy Python host files if present).
	rm -rf $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/host.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/scene_host.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/web/__pycache__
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
install-selector: $(SELECTOR_BIN) native shaders | $(BUILD)
	rm -rf $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/background_selector.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/run-preview.py $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/__pycache__
	install -Dm755 $(SELECTOR_BIN) $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/omarchy-ambient-selector
	install -Dm644 $(SELECTOR)/catalog.json $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/catalog.json
	# The renderer runs the previews under this name.
	ln -sfn $(PREFIX)/bin/omarchy-ttfx-layer $(DESTDIR)$(PREFIX)/lib/omarchy-ambient/selector/ttfx-ambient-preview
	install -dm755 $(DESTDIR)$(PREFIX)/share/omarchy-ambient/posters
	install -m644 $(SELECTOR)/posters/* $(DESTDIR)$(PREFIX)/share/omarchy-ambient/posters/
	install -Dm644 $(SELECTOR)/ambient-background-selector.lua $(DESTDIR)$(PREFIX)/share/omarchy-ambient/hypr/ambient-background-selector.lua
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
		'exec $(PREFIX)/lib/omarchy-ambient/selector/omarchy-ambient-selector "$$@"' >$(BUILD)/omarchy-ambient-select
	install -Dm755 $(BUILD)/omarchy-ambient-select $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-select
	ln -sfn omarchy-ambient-select $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-background-select
	rm -rf $(PLUGIN_DIR) && install -dm755 $(PLUGIN_DIR)/v$(VERSION)/bin
	# Every QML file and script: Service, BackgroundSwitcher, MorphCard,
	# SelectorModel and PreviewGrid.
	install -m644 $(SELECTOR)/live-preview/*.qml $(SELECTOR)/live-preview/*.js $(PLUGIN_DIR)/v$(VERSION)/
	install -Dm644 $(MORPH_QSB) $(PLUGIN_DIR)/v$(VERSION)/shaders/morphcard.frag.qsb
	install -m755 $(SELECTOR)/live-preview/bin/list.sh $(PLUGIN_DIR)/v$(VERSION)/bin/list.sh
	printf '%s\n' '#!/bin/bash' 'exec $(PREFIX)/bin/omarchy-ambient-select "$$@"' >$(BUILD)/plugin-select
	install -Dm755 $(BUILD)/plugin-select $(PLUGIN_DIR)/v$(VERSION)/bin/select
	ln -sfn $(PREFIX)/lib/omarchy-ambient/selector/ttfx-ambient-preview $(PLUGIN_DIR)/v$(VERSION)/bin/preview-daemon
	if [ -f $(NATIVE) ]; then \
		install -Dm755 $(NATIVE) $(PLUGIN_DIR)/v$(VERSION)/native/AmbientCells/libambientcells.so; \
		install -m644 $(NATIVE_SRC)/qmldir $(PLUGIN_DIR)/v$(VERSION)/native/AmbientCells/qmldir; \
	fi
	jq --arg v $(VERSION) '.version = $$v | .entryPoints.service = "v\($$v)/Service.qml"' \
		$(SELECTOR)/live-preview/manifest.json >$(BUILD)/plugin-manifest.json
	install -Dm644 $(BUILD)/plugin-manifest.json $(PLUGIN_DIR)/manifest.json

uninstall:
	rm -rf $(DESTDIR)$(PREFIX)/bin/omarchy-ambient $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-select $(DESTDIR)$(PREFIX)/bin/omarchy-ambient-background-select $(DESTDIR)$(PREFIX)/lib/omarchy-ambient $(DESTDIR)$(PREFIX)/share/omarchy-ambient

test:
	@for test in test/*-test.sh; do bash "$$test" || exit 1; done

clean:
	rm -rf $(BUILD)

.PHONY: all web jsgl qml video vdirect wpe native shaders install install-core install-selector uninstall test clean
