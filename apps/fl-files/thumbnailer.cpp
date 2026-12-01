// fl-thumbnailer: a picture from a video file, for the thumbnail cache
// (freedesktop.org thumbnailer: fl-thumbnailer -s SIZE INPUT OUTPUT.png).
// GStreamer decodes the video; the frame is taken a little way in (10% of
// the length, at most 30 s; exactly there, not at the keyframe before it), a
// later one when that frame is nearly black.
#include <FL/Fl_Image.H>
#include <FL/Fl_PNG_Image.H>
#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

struct Frame {
  int w = 0, h = 0;
  std::vector<unsigned char> rgba;
};

// the average brightness, 0..255
double brightness(const Frame &f) {
  if (f.rgba.empty()) return 0;
  double sum = 0;
  size_t n = 0;
  for (size_t i = 0; i + 3 < f.rgba.size(); i += 4 * 7, n++)
    sum += 0.299 * f.rgba[i] + 0.587 * f.rgba[i + 1] + 0.114 * f.rgba[i + 2];
  return n ? sum / (double)n : 0;
}

bool wait_paused(GstElement *pipe) {
  GstState st;
  return gst_element_get_state(pipe, &st, nullptr, 8 * GST_SECOND) == GST_STATE_CHANGE_SUCCESS &&
         st == GST_STATE_PAUSED;
}

bool grab(GstElement *pipe, GstElement *sink, gint64 at, Frame &f) {
  if (at > 0) {
    if (!gst_element_seek_simple(pipe, GST_FORMAT_TIME, (GstSeekFlags)(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                 at))
      return false;
    if (!wait_paused(pipe)) return false;
  }
  GstSample *s = gst_app_sink_try_pull_preroll(GST_APP_SINK(sink), 8 * GST_SECOND);
  if (!s) return false;
  GstVideoInfo vi;
  bool ok = false;
  if (gst_video_info_from_caps(&vi, gst_sample_get_caps(s))) {
    GstVideoFrame vf;
    if (gst_video_frame_map(&vf, &vi, gst_sample_get_buffer(s), GST_MAP_READ)) {
      f.w = GST_VIDEO_FRAME_WIDTH(&vf);
      f.h = GST_VIDEO_FRAME_HEIGHT(&vf);
      int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&vf, 0);
      const unsigned char *px = (const unsigned char *)GST_VIDEO_FRAME_PLANE_DATA(&vf, 0);
      f.rgba.resize((size_t)f.w * f.h * 4);
      for (int y = 0; y < f.h; y++) memcpy(&f.rgba[(size_t)y * f.w * 4], px + (size_t)y * stride, (size_t)f.w * 4);
      gst_video_frame_unmap(&vf);
      ok = f.w > 0 && f.h > 0;
    }
  }
  gst_sample_unref(s);
  return ok;
}

int usage() {
  fprintf(stderr, "Usage: fl-thumbnailer [-s SIZE] INPUT OUTPUT.png\n");
  return 2;
}

} // namespace

int main(int argc, char **argv) {
  int size = 256;
  std::vector<std::string> files;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-s" && i + 1 < argc) size = atoi(argv[++i]);
    else if (a == "-h" || a == "--help") return usage(), 0;
    else files.push_back(a);
  }
  if (files.size() != 2 || size < 16 || size > 2048) return usage();
  const std::string &in = files[0], &out = files[1];

  gst_init(&argc, &argv);
  // input: a path or a URI (%i or %u)
  GError *err = nullptr;
  gchar *uri = gst_uri_is_valid(in.c_str()) ? g_strdup(in.c_str()) : gst_filename_to_uri(in.c_str(), &err);
  if (!uri) {
    fprintf(stderr, "fl-thumbnailer: %s\n", err ? err->message : "bad file name");
    return 1;
  }
  // playbin with only the video: converted to RGBA with square pixels
  GstElement *pipe = gst_element_factory_make("playbin", nullptr);
  GstElement *conv = gst_element_factory_make("videoconvert", nullptr);
  GstElement *scale = gst_element_factory_make("videoscale", nullptr);
  GstElement *sink = gst_element_factory_make("appsink", nullptr);
  GstElement *asink = gst_element_factory_make("fakesink", nullptr);
  if (!pipe || !conv || !scale || !sink || !asink) {
    fprintf(stderr, "fl-thumbnailer: GStreamer's base plugins are missing\n");
    return 1;
  }
  GstCaps *caps = gst_caps_from_string("video/x-raw,format=RGBA,pixel-aspect-ratio=1/1");
  g_object_set(sink, "caps", caps, "sync", FALSE, nullptr);
  gst_caps_unref(caps);
  GstElement *bin = gst_bin_new(nullptr);
  gst_bin_add_many(GST_BIN(bin), conv, scale, sink, nullptr);
  gst_element_link_many(conv, scale, sink, nullptr);
  GstPad *pad = gst_element_get_static_pad(conv, "sink");
  gst_element_add_pad(bin, gst_ghost_pad_new("sink", pad));
  gst_object_unref(pad);
  // flags: video only (no audio, no subtitles)
  g_object_set(pipe, "uri", uri, "video-sink", bin, "audio-sink", asink, "flags", 0x1, nullptr);
  g_free(uri);

  int rc = 1;
  Frame f;
  gst_element_set_state(pipe, GST_STATE_PAUSED);
  if (wait_paused(pipe)) {
    gint64 dur = 0;
    if (!gst_element_query_duration(pipe, GST_FORMAT_TIME, &dur)) dur = 0;
    gint64 at = dur > 0 ? std::min<gint64>(dur / 10, 30 * GST_SECOND) : 0;
    if (grab(pipe, sink, at, f) && brightness(f) < 16 && dur > 0) {
      Frame later; // a fade-in or a title card: a third of the way
      if (grab(pipe, sink, dur / 3, later) && brightness(later) > brightness(f)) f = std::move(later);
    }
  }
  gst_element_set_state(pipe, GST_STATE_NULL);
  gst_object_unref(pipe);

  if (f.w > 0) {
    double s = std::min(1.0, std::min((double)size / f.w, (double)size / f.h));
    int tw = std::max(1, (int)(f.w * s + 0.5)), th = std::max(1, (int)(f.h * s + 0.5));
    Fl_RGB_Image::RGB_scaling(FL_RGB_SCALING_BILINEAR);
    Fl_RGB_Image full(f.rgba.data(), f.w, f.h, 4);
    std::unique_ptr<Fl_Image> small(full.copy(tw, th));
    Fl_RGB_Image *rgb = dynamic_cast<Fl_RGB_Image *>(small.get());
    if (rgb && rgb->data()[0]) {
      // fully opaque: the alpha videoconvert gives is 255 everywhere
      rc = fl_write_png(out.c_str(), (const unsigned char *)rgb->data()[0], rgb->data_w(), rgb->data_h(), 4) == 0
               ? 0
               : 1;
    }
  } else fprintf(stderr, "fl-thumbnailer: no picture in %s\n", in.c_str());
  return rc;
}
