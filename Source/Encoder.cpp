// Separate executable. The stream key and stereo samples arrive over the
// inherited socket, never through argv, environment variables or profile files.
#include "EncoderProtocol.h"
#include "ParticleField.h"
#include "OrbitImage.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/audio_fifo.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>

namespace
{
constexpr int hz = 44100, fps = 30;
void check (bool ok) { if (! ok) throw 1; }
void success (int n) { check (n >= 0); }

size_t readBytes (void* data, size_t count)
{
    size_t pos = 0;
    while (pos < count)
    {
        const auto n = ::read (0, (char*) data + pos, count - pos);
        if (n < 0 && errno == EINTR) continue;
        check (n >= 0);
        if (n == 0) break;
        pos += (size_t) n;
    }
    return pos;
}

struct Channel
{
    AVCodecContext* codec = nullptr;
    AVStream* stream = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
    ~Channel() { av_packet_free (&packet); av_frame_free (&frame); avcodec_free_context (&codec); }
    void create (AVFormatContext* out, const char* name)
    {
        const auto* encoder = avcodec_find_encoder_by_name (name);
        check (encoder && frame && packet);
        codec = avcodec_alloc_context3 (encoder);
        if (! stream) stream = avformat_new_stream (out, nullptr);
        check (codec && stream);
        if (out->oformat->flags & AVFMT_GLOBALHEADER) codec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }
    bool open (bool optional = false)
    {
        const int result = avcodec_open2 (codec, codec->codec, nullptr);
        if (result < 0 && optional) return false;
        success (result);
        stream->time_base = codec->time_base;
        success (avcodec_parameters_from_context (stream->codecpar, codec));
        success (av_frame_get_buffer (frame, 32));
        return true;
    }
    void encode (AVFormatContext* out, AVFrame* input)
    {
        success (avcodec_send_frame (codec, input));
        for (;;)
        {
            int r = avcodec_receive_packet (codec, packet);
            if (r == AVERROR (EAGAIN) || r == AVERROR_EOF) return;
            success (r);
            if (packet->duration <= 0 && codec->codec_type == AVMEDIA_TYPE_VIDEO) packet->duration = 1;
            av_packet_rescale_ts (packet, codec->time_base, stream->time_base);
            packet->stream_index = stream->index;
            success (av_interleaved_write_frame (out, packet));
            if (out->pb) success (out->pb->error);
        }
    }
};

struct ParticleError {};

// Use the original Ambient Metal renderer. The master audio is the clock,
// so the output has no dependency on a JUCE window, display rate or occlusion.
struct Veil
{
    particle::Field field { 320000, 1, true };
    particle::Listener listener;
    particle::Frame frame;
    double start = 0;
    explicit Veil (int w, int h)
    {
        if (! field.ready()) throw ParticleError {};
        check (readBytes (&start, sizeof (start)) == sizeof (start) && std::isfinite (start));
        listener.prepare (hz);
        frame.form = particle::Form::stream;
        frame.nativeVideo = true;
        frame.width = w;
        frame.height = h;
        frame.dt = 1.f / fps;
    }

    encoder::ParticleBlock control;
    size_t read (float* pcm)
    {
        const auto n = readBytes (&control, sizeof (control));
        if (! n) return 0;
        check (n == sizeof (control) && control.samples > 0 && control.samples <= encoder::blockFrames
               && control.colour >= 0 && control.colour < particle::numColours);
        const size_t bytes = control.samples * 2 * sizeof (float);
        check (readBytes (pcm, bytes) == bytes);
        return bytes;
    }

    void draw (std::vector<uint8_t>& pixels, int64_t index)
    {
        frame.seconds = start + index / (double) fps;
        frame.drive = listener.analyse (frame.dt);
        frame.colour = control.colour;
        frame.pointerX = control.x;
        frame.pointerY = control.y;
        frame.pointerPull = control.pull;
        frame.padKnown = control.padKnown != 0;
        frame.padX = control.padX;
        frame.padY = control.padY;
        frame.drive.event = control.event;
        frame.drive.heat = control.heat;
        int w = 0, h = 0;
        if (! field.renderNow (frame, index == 0 ? 45 : 0) || ! field.take (pixels, w, h)
            || w != frame.width || h != frame.height) throw ParticleError {};
    }
};

struct Scene : OrbitImage
{
    std::unique_ptr<Veil> veil;
    explicit Scene (const encoder::Header& header) : OrbitImage (header.height)
    {
        if (header.animate == encoder::particles)
            veil = std::make_unique<Veil> (w, h);
        else
        {
            check (header.animate == encoder::still || header.animate == encoder::orbit);
            photo.resize (w * h * 4);
            check (readBytes (photo.data(), photo.size()) == photo.size());
        }
    }

};

struct Encoder
{
    AVFormatContext* output = nullptr;
    SwrContext* resample = nullptr;
    SwsContext* conversion = nullptr;
    AVAudioFifo* fifo = nullptr;
    Channel audio, video;
    ~Encoder()
    {
        if (output) { avio_closep (&output->pb); avformat_free_context (output); }
        swr_free (&resample);
        sws_freeContext (conversion);
        if (fifo) av_audio_fifo_free (fifo);
    }

    // Let the Apple media engine handle large frames when it supports
    // real-time CBR. Fall back before any connection or output header.
    bool openVideo (const Scene& scene, int kbps, bool hardware)
    {
        const auto* name = hardware ? "h264_videotoolbox" : "libx264";
        if (hardware && ! avcodec_find_encoder_by_name (name)) return false;
        video.create (output, name);
        auto* v = video.codec;
        v->width = scene.w;
        v->height = scene.h;
        v->time_base = { 1, fps };
        v->framerate = video.stream->avg_frame_rate = { fps, 1 };
        v->sample_aspect_ratio = { 1, 1 };
        v->pix_fmt = hardware ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
        v->color_range = AVCOL_RANGE_MPEG;
        v->color_primaries = AVCOL_PRI_BT709;
        v->colorspace = AVCOL_SPC_BT709;
        v->color_trc = AVCOL_TRC_BT709;
        v->bit_rate = kbps * 1000;
        v->gop_size = fps * 2;
        v->max_b_frames = 2;
        if (hardware)
        {
            // VideoToolbox regulates CBR directly. An additional maxrate
            // applies a separate data-rate limit and undershoots the target.
            if (av_opt_set (v->priv_data, "profile", "high", 0) < 0
                || av_opt_set (v->priv_data, "realtime", "1", 0) < 0
                || av_opt_set (v->priv_data, "constant_bit_rate", "1", 0) < 0) return false;
        }
        else
        {
            v->rc_min_rate = v->rc_max_rate = v->bit_rate;
            v->rc_buffer_size = kbps * 2000;
            v->thread_count = scene.h >= 1440 ? 6 : 4;
            success (av_opt_set (v->priv_data, "preset", scene.h == 2160 ? "superfast" : "veryfast", 0));
            success (av_opt_set (v->priv_data, "x264-params", "nal-hrd=cbr:force-cfr=1:scenecut=0:ref=1:rc-lookahead=8", 0));
        }
        auto* frame = video.frame;
        frame->width = v->width;
        frame->height = v->height;
        frame->format = v->pix_fmt;
        frame->colorspace = v->colorspace;
        frame->color_range = v->color_range;
        return video.open (hardware);
    }

    void run()
    {
        encoder::Header h;
        check (readBytes (&h, sizeof (h)) == sizeof (h) && h.magic == 0x464c5331 && ! h.destination[4095]
               && encoder::validVideo (h.height, h.kbps) && h.rate >= 22050 && h.rate <= 192000);
        Scene scene (h);
        std::string url;
        if (h.youtube)
        {
           #if defined (FILTERLABOR_LOOPBACK_TEST)
            const auto port = std::stoi (h.destination);
            check (port > 1024 && port < 65536);
            url = "rtmp://127.0.0.1:" + std::to_string (port) + "/live2/test";
           #else
            url = std::string ("rtmps://a.rtmps.youtube.com:443/live2/") + h.destination;
           #endif
        }
        else
        {
            check (h.destination[0] == '/');
            int fd = ::open (h.destination, O_WRONLY | O_EXCL | O_CREAT, 0600);
            check (fd >= 0);
            ::close (fd);
            url = std::string ("file:") + h.destination;
        }
        success (avformat_alloc_output_context2 (&output, nullptr, h.youtube ? "flv" : "mp4", nullptr));
        check (output);
        if (scene.h < 1440 || ! openVideo (scene, h.kbps, true))
        {
            avcodec_free_context (&video.codec);
            openVideo (scene, h.kbps, false);
        }
        auto* v = video.codec;
       #if defined (FILTERLABOR_LOOPBACK_TEST)
        std::fprintf (stderr, "%dx%d %s\n", scene.w, scene.h, v->codec->name);
       #endif
        auto* frame = video.frame;
        conversion = sws_getContext (scene.w, scene.h, AV_PIX_FMT_BGRA, scene.w, scene.h, v->pix_fmt, SWS_BILINEAR, nullptr, nullptr, nullptr);
        check (conversion);
        auto* matrix = sws_getCoefficients (SWS_CS_ITU709);
        success (sws_setColorspaceDetails (conversion, matrix, 1, matrix, 0, 0, 1 << 16, 1 << 16));

        audio.create (output, "aac");
        auto* a = audio.codec;
        a->time_base = { 1, hz };
        a->sample_rate = hz;
        a->bit_rate = 128000;
        a->sample_fmt = AV_SAMPLE_FMT_FLTP;
        av_channel_layout_default (&a->ch_layout, 2);
        auto* af = audio.frame;
        af->sample_rate = hz;
        af->nb_samples = 1024;
        af->format = a->sample_fmt;
        success (av_channel_layout_copy (&af->ch_layout, &a->ch_layout));
        audio.open();
        check (a->frame_size == af->nb_samples);
        success (swr_alloc_set_opts2 (&resample, &a->ch_layout, a->sample_fmt, hz,
                                      &a->ch_layout, AV_SAMPLE_FMT_FLT, h.rate, 0, nullptr));
        success (swr_init (resample));
        fifo = av_audio_fifo_alloc (a->sample_fmt, 2, 8192);
        check (fifo);
        AVDictionary* options = nullptr;
        av_dict_set (&options, "rw_timeout", "10000000", 0);
        int rc = avio_open2 (&output->pb, url.c_str(), AVIO_FLAG_WRITE, nullptr, &options);
        av_dict_free (&options);
        success (rc);
        if (h.youtube) av_dict_set (&options, "flvflags", "no_duration_filesize", 0);
        success (avformat_write_header (output, &options));
        av_dict_free (&options);
        check (::write (1, ".", 1) == 1);

        int64_t samples = 0, picture = 0, seconds = 0;
        std::array<float, encoder::blockFrames * 2> incoming;
        float converted[2][8192];
        uint8_t* channels[] = { (uint8_t*) converted[0], (uint8_t*) converted[1] };
        for (;;)
        {
            const auto bytes = scene.veil ? scene.veil->read (incoming.data()) : readBytes (incoming.data(), sizeof (incoming));
            check (bytes % (2 * sizeof (float)) == 0);
            const uint8_t* in = (const uint8_t*) incoming.data();
            int got = swr_convert (resample, channels, 8192, bytes ? &in : nullptr, (int) (bytes / (2 * sizeof (float))));
            success (got);
            if (got) check (av_audio_fifo_write (fifo, (void**) channels, got) == got);
            const bool final = ! bytes && ! got;
            while (av_audio_fifo_size (fifo) >= 1024 || (final && av_audio_fifo_size (fifo)))
            {
                success (av_frame_make_writable (af));
                const int n = std::min (1024, av_audio_fifo_size (fifo));
                if (n < 1024) success (av_samples_set_silence (af->data, n, 1024 - n, 2, a->sample_fmt));
                check (av_audio_fifo_read (fifo, (void**) af->data, n) == n);
                if (scene.veil)
                    scene.veil->listener.push ((const float*) af->data[0], (const float*) af->data[1], n);
                else for (int c = 0; c < 2; ++c)
                {
                    auto* values = (float*) af->data[c];
                    double sum = 0;
                    for (int j = 0; j < n; ++j) sum += values[j] * values[j];
                    auto& level = c ? scene.right : scene.left;
                    level += .12 * (std::sqrt (sum / n) - level);
                }
                af->pts = samples;
                audio.encode (output, af);
                samples += n;
                while (picture * hz < samples * fps)
                {
                    success (av_frame_make_writable (frame));
                    if (scene.veil) scene.veil->draw (scene.pixels, picture);
                    else if (h.animate == encoder::orbit) scene.draw (picture / (double) fps);
                    const uint8_t* src[] = { h.animate ? scene.pixels.data() : scene.photo.data() };
                    const int stride[] = { scene.w * 4 };
                    check (sws_scale (conversion, src, stride, 0, scene.h, frame->data, frame->linesize) == scene.h);
                    frame->pts = picture++;
                    video.encode (output, frame);
                }
                if (samples / hz > seconds) { ++seconds; check (::write (1, "+", 1) == 1); }
            }
            if (final) break;
        }
        check (samples > 0);
        audio.encode (output, nullptr);
        video.encode (output, nullptr);
        success (av_write_trailer (output));
        success (avio_closep (&output->pb));
    }
};
}

int main()
{
    av_log_set_level (AV_LOG_QUIET);
    try { Encoder e; e.run(); return 0; }
    catch (const ParticleError&) { return encoder::particleError; }
    catch (...) { return 1; }
}
