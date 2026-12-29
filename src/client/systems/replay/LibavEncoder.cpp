#include "client/systems/replay/LibavEncoder.hpp"

#include "util/Log.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef PERLIN_HAVE_LIBAV
extern "C" {
#include <libavcodec/avcodec.h>
#if defined(__ANDROID__)
#include <libavcodec/jni.h>
#endif
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavutil/rational.h>
#include <libswscale/swscale.h>
}
#endif
#if defined(PERLIN_HAVE_LIBAV) && defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif

namespace perlin::replay::ffmpeg {
#ifndef PERLIN_HAVE_LIBAV
    bool LibavCompiledIn() {
        return false;
    }
    Catalog QueryLibav() {
        return Catalog{};
    }
    struct LibavEncoder::Impl {};
    LibavEncoder::LibavEncoder() = default;
    LibavEncoder::~LibavEncoder() = default;
    bool LibavEncoder::Start(const Settings&, const Catalog&, std::string& error) {
        error = "this build of Perlin does not include the video encoder libraries";
        return false;
    }
    bool LibavEncoder::WriteFrame(const uint8_t*, size_t) {
        return false;
    }
    bool LibavEncoder::WritesSound() const {
        return false;
    }
    bool LibavEncoder::WriteSound(const float*, size_t) {
        return false;
    }
    bool LibavEncoder::Finish(std::string&) {
        return false;
    }
    void LibavEncoder::Abort() {}
#else
    namespace {
        std::string Err(int code) {
            char buf[AV_ERROR_MAX_STRING_SIZE] = {};
            av_strerror(code, buf, sizeof buf);
            return buf;
        }
    }

    bool LibavCompiledIn() {
        return true;
    }

    Catalog QueryLibav() {
        Catalog cat;
        cat.available = true;
        cat.builtin = true;
        cat.path = "built into Perlin";
        cat.version = std::string("FFmpeg ") + av_version_info();
        void* it = nullptr;
        while (const AVCodec* c = av_codec_iterate(&it))
            if (av_codec_is_encoder(c) && c->type == AVMEDIA_TYPE_VIDEO)
                cat.encoders.push_back(c->name);
        it = nullptr;
        while (const AVOutputFormat* f = av_muxer_iterate(&it))
            cat.muxers.push_back(f->name);
        std::ranges::sort(cat.encoders);
        cat.encoders.erase(std::unique(cat.encoders.begin(), cat.encoders.end()), cat.encoders.end());
        std::ranges::sort(cat.muxers);
        return cat;
    }

    struct LibavEncoder::Impl {
        AVFormatContext* fmt = nullptr;
        AVCodecContext* ctx = nullptr;
        AVStream* stream = nullptr;
        SwsContext* sws = nullptr;
        AVFrame* frame = nullptr;
        AVPacket* packet = nullptr;
        int inW = 0, inH = 0;
        int64_t pts = 0;
        bool headerWritten = false, ioOpen = false;

        struct Sound {
            AVCodecContext* ctx = nullptr;
            AVStream* stream = nullptr;
            AVFrame* frame = nullptr;
            std::vector<float> waiting; // stereo samples short of a whole frame
            int64_t pts = 0;
        } sound;

        bool WriteHeader(const std::string& path, std::string& error);
        bool PrepareFrames(const Settings& s, const EncodePlan& plan, AVPixelFormat pix, bool yuv,
                           bool fullRange, std::string& error);

        bool OpenSound(const Settings& s, std::string& error);
        bool EncodeSound(size_t samples);

        void Free() {
            if (sound.frame)
                av_frame_free(&sound.frame);
            if (sound.ctx)
                avcodec_free_context(&sound.ctx);
            sound = {};
            if (sws)
                sws_freeContext(sws);
            sws = nullptr;
            if (frame)
                av_frame_free(&frame);
            if (packet)
                av_packet_free(&packet);
            if (ctx)
                avcodec_free_context(&ctx);
            if (fmt) {
                if (ioOpen && fmt->pb)
                    avio_closep(&fmt->pb);
                avformat_free_context(fmt);
                fmt = nullptr;
            }
            ioOpen = false;
            headerWritten = false;
        }

        int Drain(AVCodecContext* from, AVStream* to, std::string& error) {
            for (;;) {
                const int r = avcodec_receive_packet(from, packet);
                if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
                    return 0;
                if (r < 0) {
                    error = "encoder error: " + Err(r);
                    return r;
                }
                av_packet_rescale_ts(packet, from->time_base, to->time_base);
                packet->stream_index = to->index;
                const int w = av_interleaved_write_frame(fmt, packet);
                av_packet_unref(packet);
                if (w < 0) {
                    error = "write error: " + Err(w);
                    return w;
                }
            }
        }
    };

    bool LibavEncoder::Impl::WriteHeader(const std::string& path, std::string& error) {
        if (!(fmt->oformat->flags & AVFMT_NOFILE)) {
            const int r = avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE);
            if (r < 0) {
                error = "cannot create " + path + ": " + Err(r);
                return false;
            }
            ioOpen = true;
        }
        const int r = avformat_write_header(fmt, nullptr);
        if (r < 0) {
            error = "cannot write the file header: " + Err(r);
            return false;
        }
        headerWritten = true;
        return true;
    }

    bool LibavEncoder::Impl::PrepareFrames(const Settings& s, const EncodePlan& plan, AVPixelFormat pix,
                                           bool yuv, bool fullRange, std::string& error) {
        sws = sws_getContext(inW, inH, AV_PIX_FMT_BGRA, s.width, s.height, pix, SWS_AREA, nullptr, nullptr,
                             nullptr);
        if (!sws) {
            error = "cannot convert frames to " + plan.pixFmt;
            return false;
        }
        if (yuv) {
            const int* coeffs = sws_getCoefficients(SWS_CS_ITU709);
            constexpr int unityFixed16 = 1 << 16;
            sws_setColorspaceDetails(sws, coeffs, 1, coeffs, fullRange ? 1 : 0, 0, unityFixed16,
                                     unityFixed16);
        }
        frame = av_frame_alloc();
        packet = av_packet_alloc();
        if (!frame || !packet) {
            error = "out of memory";
            return false;
        }
        frame->format = pix;
        frame->width = s.width;
        frame->height = s.height;
        const int r = av_frame_get_buffer(frame, 0);
        if (r < 0) {
            error = "cannot allocate a frame: " + Err(r);
            return false;
        }
        return true;
    }

    bool LibavEncoder::Impl::OpenSound(const Settings& s, std::string& error) {
        const std::string name = SoundEncoder(s.container, s.muxerOverride);
        const AVCodec* codec = name.empty() ? nullptr : avcodec_find_encoder_by_name(name.c_str());
        if (!codec) {
            Log("export", "no sound: {} has no usable encoder", s.container);
            return true;
        }
        sound.stream = avformat_new_stream(fmt, nullptr);
        sound.ctx = avcodec_alloc_context3(codec);
        sound.frame = av_frame_alloc();
        if (!sound.stream || !sound.ctx || !sound.frame) {
            error = "out of memory";
            return false;
        }
        const bool pcm = codec->id == AV_CODEC_ID_PCM_S16LE;
        sound.ctx->sample_fmt = pcm ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_FLTP;
        sound.ctx->sample_rate = s.soundRate;
        sound.ctx->time_base = AVRational{1, s.soundRate};
        av_channel_layout_default(&sound.ctx->ch_layout, 2);
        if (!pcm)
            sound.ctx->bit_rate = 192'000;
        // The Opus encoder of FFmpeg itself is still marked as an experiment.
        sound.ctx->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
        if (fmt->oformat->flags & AVFMT_GLOBALHEADER)
            sound.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        int r = avcodec_open2(sound.ctx, codec, nullptr);
        if (r >= 0)
            r = avcodec_parameters_from_context(sound.stream->codecpar, sound.ctx);
        if (r >= 0) {
            constexpr int pcmFrame = 1024;
            sound.stream->time_base = sound.ctx->time_base;
            sound.frame->format = sound.ctx->sample_fmt;
            sound.frame->sample_rate = s.soundRate;
            sound.frame->nb_samples = sound.ctx->frame_size > 0 ? sound.ctx->frame_size : pcmFrame;
            r = av_channel_layout_copy(&sound.frame->ch_layout, &sound.ctx->ch_layout);
        }
        if (r >= 0)
            r = av_frame_get_buffer(sound.frame, 0);
        if (r < 0)
            error = "cannot open the sound encoder " + name + ": " + Err(r);
        return r >= 0;
    }

    // Sends the first samples that wait. Only the last frame of a file may be a short one.
    bool LibavEncoder::Impl::EncodeSound(size_t samples) {
        AVFrame& f = *sound.frame;
        if (av_frame_make_writable(&f) < 0)
            return false;
        const float* in = sound.waiting.data();
        if (sound.ctx->sample_fmt == AV_SAMPLE_FMT_FLTP) {
            auto* left = reinterpret_cast<float*>(f.data[0]);
            auto* right = reinterpret_cast<float*>(f.data[1]);
            for (size_t i = 0; i < samples; ++i) {
                left[i] = in[i * 2];
                right[i] = in[i * 2 + 1];
            }
        } else {
            auto* out = reinterpret_cast<int16_t*>(f.data[0]);
            for (size_t i = 0; i < samples * 2; ++i)
                out[i] = static_cast<int16_t>(std::lround(std::clamp(in[i], -1.0f, 1.0f) * 32767.0f));
        }
        f.nb_samples = static_cast<int>(samples);
        f.pts = sound.pts;
        sound.pts += f.nb_samples;
        std::string ignored;
        return avcodec_send_frame(sound.ctx, &f) >= 0 && Drain(sound.ctx, sound.stream, ignored) >= 0;
    }

    LibavEncoder::LibavEncoder() : impl(std::make_unique<Impl>()) {}
    LibavEncoder::~LibavEncoder() {
        Abort();
    }

    void LibavEncoder::Abort() {
        if (impl)
            impl->Free();
    }

    bool LibavEncoder::Start(const Settings& s, const Catalog& cat, std::string& error) {
        Impl& m = *impl;
        m.Free();
        static const bool logSet = [] {
            av_log_set_level(AV_LOG_WARNING);
            return true;
        }();
        (void)logSet;
        EncodePlan plan;
        if (!PlanEncode(s, cat, plan, error))
            return false;
#ifdef __ANDROID__
        if (plan.encoder.contains("mediacodec")) {
            auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
            JavaVM* vm = nullptr;
            if (env && env->GetJavaVM(&vm) == JNI_OK && vm)
                av_jni_set_java_vm(vm, nullptr);
        }
#endif
        const AVCodec* codec = avcodec_find_encoder_by_name(plan.encoder.c_str());
        if (!codec) {
            error = "this build has no encoder \"" + plan.encoder + "\"";
            return false;
        }
        int r = avformat_alloc_output_context2(
            &m.fmt, nullptr, plan.muxer.empty() ? nullptr : plan.muxer.c_str(), s.outputPath.c_str());
        if (r < 0 || !m.fmt) {
            error = "cannot choose an output format: " + Err(r);
            m.Free();
            return false;
        }
        m.stream = avformat_new_stream(m.fmt, nullptr);
        m.ctx = avcodec_alloc_context3(codec);
        if (!m.stream || !m.ctx) {
            error = "out of memory";
            m.Free();
            return false;
        }
        const AVPixelFormat pix = av_get_pix_fmt(plan.pixFmt.c_str());
        if (pix == AV_PIX_FMT_NONE) {
            error = "unknown pixel format \"" + plan.pixFmt + "\"";
            m.Free();
            return false;
        }
        m.inW = s.inputWidth > 0 ? s.inputWidth : s.width;
        m.inH = s.inputHeight > 0 ? s.inputHeight : s.height;
        constexpr int maxRationalComponent = 1'001'000;
        constexpr double keyframeIntervalSeconds = 2.0;
        const AVRational framerate = av_d2q(s.fps, maxRationalComponent);
        m.ctx->width = s.width;
        m.ctx->height = s.height;
        m.ctx->pix_fmt = pix;
        m.ctx->time_base = av_inv_q(framerate);
        m.ctx->framerate = framerate;
        m.ctx->sample_aspect_ratio = AVRational{1, 1};
        m.ctx->thread_count = 0;
        m.ctx->gop_size = std::max(1, static_cast<int>(s.fps * keyframeIntervalSeconds));
        if (plan.qscale >= 0) {
            m.ctx->flags |= AV_CODEC_FLAG_QSCALE;
            m.ctx->global_quality = FF_QP2LAMBDA * plan.qscale;
        }
        if (plan.codecTag.size() == 4)
            m.ctx->codec_tag = MKTAG(plan.codecTag[0], plan.codecTag[1], plan.codecTag[2], plan.codecTag[3]);
        if (m.fmt->oformat->flags & AVFMT_GLOBALHEADER)
            m.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        AVDictionary* opts = nullptr;
        for (const auto& kv : plan.options)
            av_dict_set(&opts, kv.first.c_str(), kv.second.c_str(), 0);
        if (plan.encoder.ends_with("_mf") && s.automaticHardware &&
            !av_dict_get(opts, "hw_encoding", nullptr, 0))
            av_dict_set(&opts, "hw_encoding", "1", 0);
        const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(pix);
        const bool yuv = desc && !(desc->flags & AV_PIX_FMT_FLAG_RGB) && desc->nb_components >= 3 &&
                         !(desc->flags & AV_PIX_FMT_FLAG_PAL);
        const bool fullRange = plan.pixFmt.starts_with("yuvj");
        if (plan.tagColors) {
            m.ctx->colorspace = AVCOL_SPC_BT709;
            m.ctx->color_primaries = AVCOL_PRI_BT709;
            m.ctx->color_trc = AVCOL_TRC_BT709;
            m.ctx->color_range = AVCOL_RANGE_MPEG;
        }
        r = avcodec_open2(m.ctx, codec, &opts);
        av_dict_free(&opts);
        if (r < 0) {
            error = "cannot open encoder " + plan.encoder + ": " + Err(r);
            m.Free();
            return false;
        }
        avcodec_parameters_from_context(m.stream->codecpar, m.ctx);
        m.stream->time_base = m.ctx->time_base;
        m.stream->avg_frame_rate = framerate;
        if ((s.soundRate > 0 && !m.OpenSound(s, error)) || !m.WriteHeader(s.outputPath, error) ||
            !m.PrepareFrames(s, plan, pix, yuv, fullRange, error)) {
            m.Free();
            return false;
        }
        m.pts = 0;
        return true;
    }

    bool LibavEncoder::WriteFrame(const uint8_t* bgra, size_t bytes) {
        Impl& m = *impl;
        if (!m.ctx || bytes != static_cast<size_t>(m.inW) * static_cast<size_t>(m.inH) * 4)
            return false;
        if (av_frame_make_writable(m.frame) < 0)
            return false;
        const uint8_t* src[1] = {bgra};
        const int stride[1] = {m.inW * 4};
        if (m.inW == m.ctx->width && m.inH == m.ctx->height &&
            (m.ctx->pix_fmt == AV_PIX_FMT_BGRA || m.ctx->pix_fmt == AV_PIX_FMT_BGR0)) {
            for (int y = 0; y < m.inH; ++y)
                std::memcpy(m.frame->data[0] + size_t(y) * m.frame->linesize[0], bgra + size_t(y) * stride[0],
                            size_t(stride[0]));
        } else if (sws_scale(m.sws, src, stride, 0, m.inH, m.frame->data, m.frame->linesize) !=
                   m.ctx->height) {
            return false;
        }
        m.frame->colorspace = m.ctx->colorspace;
        m.frame->color_primaries = m.ctx->color_primaries;
        m.frame->color_trc = m.ctx->color_trc;
        m.frame->color_range = m.ctx->color_range;
        m.frame->quality = m.ctx->global_quality;
        m.frame->pts = m.pts++;
        int r = avcodec_send_frame(m.ctx, m.frame);
        if (r < 0)
            return false;
        std::string err;
        return m.Drain(m.ctx, m.stream, err) >= 0;
    }

    bool LibavEncoder::WritesSound() const {
        return impl->sound.ctx != nullptr;
    }

    bool LibavEncoder::WriteSound(const float* stereo, size_t frames) {
        Impl& m = *impl;
        if (!m.sound.ctx)
            return false;
        auto& waiting = m.sound.waiting;
        waiting.insert(waiting.end(), stereo, stereo + frames * 2);
        const size_t whole = static_cast<size_t>(m.sound.frame->nb_samples);
        while (waiting.size() >= whole * 2) {
            if (!m.EncodeSound(whole))
                return false;
            waiting.erase(waiting.begin(), waiting.begin() + static_cast<std::ptrdiff_t>(whole * 2));
        }
        return true;
    }

    bool LibavEncoder::Finish(std::string& error) {
        Impl& m = *impl;
        if (!m.ctx) {
            error = "not started";
            return false;
        }
        bool ok = true;
        int r = avcodec_send_frame(m.ctx, nullptr);
        if (r >= 0)
            ok = m.Drain(m.ctx, m.stream, error) >= 0;
        else {
            error = "cannot flush encoder: " + Err(r);
            ok = false;
        }
        if (ok && m.sound.ctx) {
            if (!m.sound.waiting.empty())
                ok = m.EncodeSound(m.sound.waiting.size() / 2);
            ok = ok && avcodec_send_frame(m.sound.ctx, nullptr) >= 0 &&
                 m.Drain(m.sound.ctx, m.sound.stream, error) >= 0;
            if (!ok && error.empty())
                error = "cannot finish the sound";
        }
        if (ok && m.headerWritten) {
            r = av_write_trailer(m.fmt);
            if (r < 0) {
                error = "cannot finish the file: " + Err(r);
                ok = false;
            }
        }
        m.Free();
        return ok;
    }
#endif
}
