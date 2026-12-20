/*
 * gst-autoaudiosink-pipewire.c — Minimal GStreamer 1.0 `autoaudiosink` shim
 * backed by PipeWire (`pipewiresink`) for Omarchy systems without
 * `gst-plugins-good`.
 *
 * WebKitGTK's WebKitAudioSinkGStreamer hardcodes `autoaudiosink`, which ships
 * in `gst-plugins-good`, while stock Omarchy ships `gst-plugin-pipewire`
 * (`pipewiresink`). Loaded via GST_PLUGIN_PATH only when system
 * `libgstautodetect.so` is absent, this plugin registers `autoaudiosink` as a
 * thin GstBin wrapping `pipewiresink` (falling back to pulsesink/alsasink/
 * fakesink), giving native PipeWire Web Audio with zero extra packages.
 */

#include <gst/gst.h>

#define AMBIENT_TYPE_AUTO_AUDIO_SINK (ambient_auto_audio_sink_get_type())

typedef struct {
    GstBin parent;
    GstElement *child;
    GstCaps *filter_caps;
} AmbientAutoAudioSink;

typedef struct {
    GstBinClass parent_class;
} AmbientAutoAudioSinkClass;

G_DEFINE_TYPE(AmbientAutoAudioSink, ambient_auto_audio_sink, GST_TYPE_BIN)

enum {
    PROP_0,
    PROP_FILTER_CAPS,
    PROP_TS_OFFSET,
};

static GstStaticPadTemplate sink_tmpl =
    GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS_ANY);

static void ambient_auto_audio_sink_set_property(GObject *obj, guint prop_id, const GValue *val, GParamSpec *pspec) {
    AmbientAutoAudioSink *self = (AmbientAutoAudioSink *)obj;
    switch (prop_id) {
        case PROP_FILTER_CAPS:
            gst_caps_replace(&self->filter_caps, (GstCaps *)gst_value_get_caps(val));
            break;
        case PROP_TS_OFFSET:
            if (self->child && g_object_class_find_property(G_OBJECT_GET_CLASS(self->child), "ts-offset"))
                g_object_set(self->child, "ts-offset", g_value_get_int64(val), NULL);
            break;
        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
            break;
    }
}

static void ambient_auto_audio_sink_get_property(GObject *obj, guint prop_id, GValue *val, GParamSpec *pspec) {
    AmbientAutoAudioSink *self = (AmbientAutoAudioSink *)obj;
    switch (prop_id) {
        case PROP_FILTER_CAPS:
            gst_value_set_caps(val, self->filter_caps);
            break;
        case PROP_TS_OFFSET: {
            gint64 off = 0;
            if (self->child && g_object_class_find_property(G_OBJECT_GET_CLASS(self->child), "ts-offset"))
                g_object_get(self->child, "ts-offset", &off, NULL);
            g_value_set_int64(val, off);
            break;
        }
        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
            break;
    }
}

static void ambient_auto_audio_sink_finalize(GObject *obj) {
    AmbientAutoAudioSink *self = (AmbientAutoAudioSink *)obj;
    gst_clear_caps(&self->filter_caps);
    G_OBJECT_CLASS(ambient_auto_audio_sink_parent_class)->finalize(obj);
}

static void ambient_auto_audio_sink_class_init(AmbientAutoAudioSinkClass *klass) {
    GObjectClass *gobj = G_OBJECT_CLASS(klass);
    GstElementClass *elem = GST_ELEMENT_CLASS(klass);

    gobj->set_property = ambient_auto_audio_sink_set_property;
    gobj->get_property = ambient_auto_audio_sink_get_property;
    gobj->finalize = ambient_auto_audio_sink_finalize;

    g_object_class_install_property(
        gobj, PROP_FILTER_CAPS,
        g_param_spec_boxed("filter-caps", "Filter caps", "Filter sink candidates using these caps",
                           GST_TYPE_CAPS, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));
    g_object_class_install_property(
        gobj, PROP_TS_OFFSET,
        g_param_spec_int64("ts-offset", "TS Offset", "Timestamp offset in nanoseconds",
                           G_MININT64, G_MAXINT64, 0, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

    gst_element_class_add_static_pad_template(elem, &sink_tmpl);
    gst_element_class_set_static_metadata(
        elem, "Ambient Auto Audio Sink (PipeWire)", "Sink/Audio",
        "PipeWire-backed autoaudiosink fallback for omarchy-ambient", "omarchy-ambient");
}

static void ambient_auto_audio_sink_init(AmbientAutoAudioSink *self) {
    static const char *const sinks[] = {"pipewiresink", "pulsesink", "alsasink", "fakesink"};
    GST_OBJECT_FLAG_SET(self, GST_ELEMENT_FLAG_SINK);
    self->child = NULL;
    for (size_t i = 0; i < G_N_ELEMENTS(sinks); i++) {
        self->child = gst_element_factory_make(sinks[i], "ambient-actual-audio-sink");
        if (self->child)
            break;
    }
    if (!self->child)
        return;
    gst_bin_add(GST_BIN(self), self->child);
    GstPad *target = gst_element_get_static_pad(self->child, "sink");
    if (target) {
        GstPad *ghost = gst_ghost_pad_new("sink", target);
        gst_object_unref(target);
        if (ghost)
            gst_element_add_pad(GST_ELEMENT(self), ghost);
    }
}

static gboolean plugin_init(GstPlugin *plugin) {
    /* Never shadow a real gst-plugins-good autoaudiosink if another plugin
     * already provides it; still re-register our own cached factory GType. */
    GstPluginFeature *existing = gst_registry_find_feature(
        gst_registry_get(), "autoaudiosink", GST_TYPE_ELEMENT_FACTORY);
    if (existing) {
        gboolean foreign = g_strcmp0(gst_plugin_feature_get_plugin_name(existing), "ambientautoaudio") != 0;
        gst_object_unref(existing);
        if (foreign)
            return TRUE;
    }
    return gst_element_register(plugin, "autoaudiosink", GST_RANK_NONE, AMBIENT_TYPE_AUTO_AUDIO_SINK);
}

#ifndef PACKAGE
#define PACKAGE "omarchy-ambient"
#endif

GST_PLUGIN_DEFINE(
    GST_VERSION_MAJOR,
    GST_VERSION_MINOR,
    ambientautoaudio,
    "PipeWire-backed autoaudiosink shim for omarchy-ambient",
    plugin_init,
    "1.0",
    "MIT/X11",
    "omarchy-ambient",
    "https://github.com/avillagran/omarchy-ambient")
