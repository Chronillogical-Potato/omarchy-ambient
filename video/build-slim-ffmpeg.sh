#!/bin/bash
# Builds the slim static FFmpeg that omarchy-ambient-vdirect can link instead
# of the system's shared libav*: the file protocol, the MP4/Matroska/image
# demuxers, H.264/HEVC/VP9/AV1 with their VAAPI hwaccels (H.264, HEVC and VP9
# also decode in software for the wl_shm path), GIF natively (no H.264
# transcode), the still-image decoders of the crossfades, swscale, and the
# built-in audio decoders plus swresample for a clip played with sound (no
# external codec library: AAC, Opus, Vorbis, MP3, FLAC, PCM, AC-3/E-AC-3).
# Nothing else: no programs, no network, no filters, no devices, no
# autodetected libraries (X11, GL, PipeWire, PulseAudio and the rest).
#
#   video/build-slim-ffmpeg.sh --src ffmpeg-7.1.1.tar.xz      # a tarball or a source tree
#   video/build-slim-ffmpeg.sh --fetch [version]              # downloads it (only when asked)
#   make SLIM_FFMPEG_DIR=build/slim-ffmpeg                    # then links it statically
#
# Plain `make` never runs this and never downloads anything.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=${here%/video}
prefix=$root/build/slim-ffmpeg
src=
fetch=
version=7.1.1
jobs=$(nproc 2>/dev/null || echo 4)

usage() {
  sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
  cat <<EOF

Options:
  --src <tarball|dir>   FFmpeg source to build from
  --fetch [version]     Download ffmpeg-<version>.tar.xz from ffmpeg.org (default $version)
  --prefix <dir>        Where to install the static libraries (default build/slim-ffmpeg)
  --jobs <n>            Parallel make jobs (default $jobs)
  --print-configure     Print the configure flags and exit
EOF
}

# What omarchy-ambient-vdirect decodes, by FFmpeg's component names. The
# image pipes are the png_pipe/jpeg_pipe/webp_pipe/ppm_pipe demuxers of the
# still crossfades; gif is the animated-GIF wallpaper, played by Path D. The
# audio decoders are FFmpeg's own (no libopus, libvorbis or libmp3lame):
# libswresample turns their output into the 48 kHz stereo float that
# vdirect_audio.h streams to PipeWire (dlopened, never linked).
configure_flags=(
  --disable-everything
  --disable-autodetect
  --disable-programs --disable-doc --disable-network --disable-debug
  --disable-avdevice --disable-avfilter
  --disable-shared --enable-static --enable-pic
  --enable-protocol=file
  --enable-demuxer=mov,matroska,gif,apng,image2,image_png_pipe,image_jpeg_pipe,image_webp_pipe,image_ppm_pipe
  --enable-parser=h264,hevc,vp9,vp8,av1,png,mjpeg,gif
  --enable-parser=aac,opus,vorbis,mpegaudio,flac,ac3
  --enable-decoder=h264,hevc,vp9,vp8,av1,png,mjpeg,webp,ppm,gif,apng
  --enable-decoder=aac,opus,vorbis,mp3float,flac,pcm_s16le,pcm_s24le,pcm_f32le,ac3,eac3
  --enable-hwaccel=h264_vaapi,hevc_vaapi,vp9_vaapi,av1_vaapi
  --enable-vaapi
  --enable-zlib
  --enable-swscale
  --enable-swresample
  --enable-small
  "--extra-cflags=-Os -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables"
)
if pkg-config --exists dav1d 2>/dev/null; then
  configure_flags+=(--enable-libdav1d --enable-decoder=libdav1d)
fi

while (($#)); do
  case $1 in
    --src) src=${2:?--src needs a path}; shift 2 ;;
    --fetch)
      fetch=1
      if [[ ${2:-} =~ ^[0-9][0-9.]*$ ]]; then version=$2; shift; fi
      shift
      ;;
    --prefix) prefix=${2:?--prefix needs a directory}; shift 2 ;;
    --jobs) jobs=${2:?--jobs needs a number}; shift 2 ;;
    --print-configure) printf '%s\n' "${configure_flags[@]}"; exit 0 ;;
    -h | --help) usage; exit 0 ;;
    *) echo "build-slim-ffmpeg: unknown option $1" >&2; usage >&2; exit 2 ;;
  esac
done

[[ -n $src || -n $fetch ]] || { echo "build-slim-ffmpeg: give --src <tarball|dir> or --fetch" >&2; exit 2; }
pkg-config --exists libva libva-drm || { echo "build-slim-ffmpeg: libva development files are required" >&2; exit 1; }

work=$root/build/slim-ffmpeg-work
mkdir -p "$work" "$prefix"
prefix=$(cd "$prefix" && pwd)

if [[ -n $fetch ]]; then
  tarball=$work/ffmpeg-$version.tar.xz
  if [[ ! -s $tarball ]]; then
    command -v curl >/dev/null || { echo "build-slim-ffmpeg: curl is required for --fetch" >&2; exit 1; }
    curl -fL --proto '=https' -o "$tarball.part" "https://ffmpeg.org/releases/ffmpeg-$version.tar.xz"
    mv "$tarball.part" "$tarball"
  fi
  src=$tarball
fi

if [[ -d $src ]]; then
  # A copy of its own: the h264dec.c patch below never touches the tree given.
  tree=$work/src-$(basename "$(cd "$src" && pwd)")
  if [[ ! -x $tree/configure ]]; then
    rm -rf "$tree.new"
    cp -a "$src/." "$tree.new"
    mv "$tree.new" "$tree"
  fi
else
  [[ -r $src ]] || { echo "build-slim-ffmpeg: cannot read $src" >&2; exit 1; }
  # A fresh directory of its own for the untrusted archive.
  tree=$work/src-$(basename "$src" | sed 's/\.tar\..*$//; s/\.tgz$//')
  if [[ ! -x $tree/configure ]]; then
    mkdir -p "$tree.new"
    tar -xf "$src" -C "$tree.new" --strip-components=1
    mv "$tree.new" "$tree"
  fi
fi
[[ -x $tree/configure ]] || { echo "build-slim-ffmpeg: $tree has no FFmpeg configure script" >&2; exit 1; }

# H.264 with a VAAPI device: the slices go to the driver as they are, so the
# packet splitter needs no MAX_MBPAIR_SIZE (256 KiB) of RBSP padding nor the
# copy into it. HEVC and FFmpeg's own parser pass H2645_FLAG_SMALL_PADDING
# already. Applied once; a tree that has it is left alone.
patch_h264_small_padding() {
  local f=$1/libavcodec/h264dec.c
  [[ -f $f ]] || { echo "build-slim-ffmpeg: $f not found" >&2; return 1; }
  grep -q 'omarchy-ambient: small padding' "$f" && return 0
  grep -q 'avctx->codec_id, !!h->is_avc \* H2645_FLAG_IS_NALFF);' "$f" ||
    { echo "build-slim-ffmpeg: h264dec.c does not match the small-padding patch" >&2; return 1; }
  sed -i 's|avctx->codec_id, !!h->is_avc \* H2645_FLAG_IS_NALFF);|avctx->codec_id, (!!h->is_avc * H2645_FLAG_IS_NALFF) \| /* omarchy-ambient: small padding */ ((avctx->hw_device_ctx \|\| avctx->hwaccel) ? H2645_FLAG_SMALL_PADDING : 0));|' "$f"
  grep -q 'omarchy-ambient: small padding' "$f"
}
patch_h264_small_padding "$tree"

# With a hardware decoder, the per-picture side tables of the software
# decoders (H.264's qscale/mb_type/motion_val/ref_index, HEVC's tab_mvf and
# rpl_tab) are never read: no slice is decoded in software, error
# concealment is off, and nothing exports MVs or encoder parameters. Their
# pools still zero every entry on its first use, which faults in ~1 MiB per
# 1080p H.264 picture (motion_val alone is ~0.5 MiB x 2). NO_ZEROING leaves
# those mmapped pages untouched. Software decoding keeps zeroing.
#   H.264: init_table_pools() runs from alloc_picture(), after get_format(),
#          so h->avctx->hwaccel is set by then.
#   HEVC:  pic_arrays_init() runs from set_sps() before get_format(): the
#          hardware device the caller attached (hw_device_ctx) decides.
#          rpl_tab is rewritten for every CTB of every frame anyway.
patch_no_zeroing() {
  local h264=$1/libavcodec/h264_slice.c hevc=$1/libavcodec/hevc/hevcdec.c
  [[ -f $h264 && -f $hevc ]] || { echo "build-slim-ffmpeg: h264_slice.c or hevc/hevcdec.c not found" >&2; return 1; }
  if ! grep -q 'omarchy-ambient: no zeroing' "$h264"; then
    local n
    n=$(sed -n '/^static int init_table_pools(H264Context \*h)$/,/^}$/p' "$h264" | grep -c ', 0);$' || true)
    grep -q '^    const int b4_array_size = b4_stride \* h->mb_height \* 4;$' "$h264" && [[ $n == 4 ]] ||
      { echo "build-slim-ffmpeg: h264_slice.c does not match the no-zeroing patch" >&2; return 1; }
    sed -i '/^static int init_table_pools(H264Context \*h)$/,/^}$/{
s|^    const int b4_array_size = b4_stride \* h->mb_height \* 4;$|&\
    /* omarchy-ambient: no zeroing */\
    const unsigned pool_flags = h->avctx->hwaccel ? FF_REFSTRUCT_POOL_FLAG_NO_ZEROING : 0;|
s|, 0);$|, pool_flags);|
}' "$h264"
    [[ $(sed -n '/^static int init_table_pools(H264Context \*h)$/,/^}$/p' "$h264" | grep -c 'pool_flags);$') == 4 ]] ||
      { echo "build-slim-ffmpeg: the h264_slice.c no-zeroing patch did not apply" >&2; return 1; }
  fi
  if ! grep -q 'omarchy-ambient: no zeroing' "$hevc"; then
    grep -q '^static int pic_arrays_init(HEVCLayerContext \*l, const HEVCSPS \*sps)$' "$hevc" &&
      [[ $(grep -c '^    ret = pic_arrays_init(l, sps);$' "$hevc") == 1 ]] &&
      grep -q '^    l->tab_mvf_pool = ff_refstruct_pool_alloc(min_pu_size \* sizeof(MvField), 0);$' "$hevc" &&
      grep -q '^    l->rpl_tab_pool = ff_refstruct_pool_alloc(ctb_count   \* sizeof(RefPicListTab), 0);$' "$hevc" ||
      { echo "build-slim-ffmpeg: hevc/hevcdec.c does not match the no-zeroing patch" >&2; return 1; }
    sed -i \
      -e 's|^static int pic_arrays_init(HEVCLayerContext \*l, const HEVCSPS \*sps)$|static int pic_arrays_init(HEVCLayerContext *l, const HEVCSPS *sps, unsigned pool_flags /* omarchy-ambient: no zeroing */)|' \
      -e 's|^    ret = pic_arrays_init(l, sps);$|    ret = pic_arrays_init(l, sps, (s->avctx->hw_device_ctx \|\| s->avctx->hwaccel) ? FF_REFSTRUCT_POOL_FLAG_NO_ZEROING : 0);|' \
      -e 's|^    l->tab_mvf_pool = ff_refstruct_pool_alloc(min_pu_size \* sizeof(MvField), 0);$|    l->tab_mvf_pool = ff_refstruct_pool_alloc(min_pu_size * sizeof(MvField), pool_flags);|' \
      -e 's|^    l->rpl_tab_pool = ff_refstruct_pool_alloc(ctb_count   \* sizeof(RefPicListTab), 0);$|    l->rpl_tab_pool = ff_refstruct_pool_alloc(ctb_count   * sizeof(RefPicListTab), pool_flags);|' \
      "$hevc"
    [[ $(grep -c 'pool_flags);$\|unsigned pool_flags /\* omarchy-ambient\|? FF_REFSTRUCT_POOL_FLAG_NO_ZEROING : 0);$' "$hevc") == 4 ]] ||
      { echo "build-slim-ffmpeg: the hevc/hevcdec.c no-zeroing patch did not apply" >&2; return 1; }
  fi
}
patch_no_zeroing "$tree"

# Out of tree, so the unpacked sources stay as they are apart from the patches.
objdir=$work/obj
mkdir -p "$objdir"
cd "$objdir"
"$tree/configure" --prefix="$prefix" "${configure_flags[@]}"
make -j"$jobs"
make install

echo "Slim FFmpeg installed in $prefix:"
ls -la "$prefix/lib"/*.a
echo "Link omarchy-ambient-vdirect with it: make SLIM_FFMPEG_DIR=$prefix"
