#include "player.h"
#include "ndl_backend.h"
#include "subtitles.h"
#include "log.h"

#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/time.h>
#include <libswresample/swresample.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_LEAD_US       250000LL   /* 250ms hardware pipeline lead */
#define MAX_AUDIO_FRAME   (48000 * 2 * 2)

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    pthread_t thread;
    bool thread_running;

    bool quit_requested;
    bool stop_requested;
    bool open_requested;
    bool pause_toggle_requested;
    bool set_pause_value;
    bool set_pause_requested;
    bool seek_requested;
    double seek_target_sec;
    bool audio_switch_requested;
    int requested_audio_idx;
    bool sub_switch_requested;
    int requested_sub_idx;

    char pending_url[1024];
    char pending_title[256];

    player_status_t status;
} player_ctx_t;

static player_ctx_t g_player = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .cond = PTHREAD_COND_INITIALIZER
};

static bool is_network_url(const char *url) {
    return strncmp(url, "http://", 7) == 0 ||
           strncmp(url, "https://", 8) == 0 ||
           strncmp(url, "rtsp://", 7) == 0 ||
           strncmp(url, "rtmp://", 7) == 0;
}

static ndl_video_codec_t map_av_codec(enum AVCodecID id) {
    switch (id) {
        case AV_CODEC_ID_H264: return NDL_VCODEC_H264;
        case AV_CODEC_ID_HEVC: return NDL_VCODEC_HEVC;
        case AV_CODEC_ID_VP9:  return NDL_VCODEC_VP9;
        case AV_CODEC_ID_AV1:  return NDL_VCODEC_AV1;
        default:               return NDL_VCODEC_NONE;
    }
}

static const char *codec_short_name(enum AVCodecID id) {
    switch (id) {
        case AV_CODEC_ID_H264: return "H.264";
        case AV_CODEC_ID_HEVC: return "HEVC";
        case AV_CODEC_ID_VP9:  return "VP9";
        case AV_CODEC_ID_AV1:  return "AV1";
        default:               return avcodec_get_name(id);
    }
}

static void extract_filename(const char *url, char *out, size_t out_sz) {
    const char *slash = strrchr(url, '/');
    const char *base = slash ? slash + 1 : url;
    if (!base[0]) base = url;
    snprintf(out, out_sz, "%s", base);
}

static AVBSFContext *create_annexb_bsf(AVStream *st) {
    const char *bsf_name = NULL;
    if (st->codecpar->codec_id == AV_CODEC_ID_H264 &&
        st->codecpar->extradata_size > 0 && st->codecpar->extradata[0] == 1) {
        bsf_name = "h264_mp4toannexb";
    } else if (st->codecpar->codec_id == AV_CODEC_ID_HEVC &&
               st->codecpar->extradata_size > 0 && st->codecpar->extradata[0] == 1) {
        bsf_name = "hevc_mp4toannexb";
    }
    if (!bsf_name) return NULL;

    const AVBitStreamFilter *filter = av_bsf_get_by_name(bsf_name);
    if (!filter) {
        LOG_WARN("BSF %s not found", bsf_name);
        return NULL;
    }
    AVBSFContext *bsf = NULL;
    if (av_bsf_alloc(filter, &bsf) < 0) return NULL;
    if (avcodec_parameters_copy(bsf->par_in, st->codecpar) < 0) {
        av_bsf_free(&bsf);
        return NULL;
    }
    bsf->time_base_in = st->time_base;
    if (av_bsf_init(bsf) < 0) {
        av_bsf_free(&bsf);
        return NULL;
    }
    LOG_INFO("Enabled %s bitstream filter", bsf_name);
    return bsf;
}

static bool open_audio_decoder(AVFormatContext *fmt, int stream_idx,
                               AVCodecContext **out_ctx, SwrContext **out_swr) {
    *out_ctx = NULL;
    *out_swr = NULL;
    if (stream_idx < 0 || stream_idx >= (int)fmt->nb_streams) return false;

    AVStream *st = fmt->streams[stream_idx];
    const AVCodec *dec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!dec) {
        LOG_WARN("No audio decoder for codec %s", avcodec_get_name(st->codecpar->codec_id));
        return false;
    }

    AVCodecContext *ctx = avcodec_alloc_context3(dec);
    if (!ctx) return false;
    if (avcodec_parameters_to_context(ctx, st->codecpar) < 0 ||
        avcodec_open2(ctx, dec, NULL) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }

    AVChannelLayout out_layout = AV_CHANNEL_LAYOUT_STEREO;
    SwrContext *swr = NULL;
    if (swr_alloc_set_opts2(&swr,
                            &out_layout, AV_SAMPLE_FMT_S16, 48000,
                            &ctx->ch_layout, ctx->sample_fmt, ctx->sample_rate,
                            0, NULL) < 0 ||
        swr_init(swr) < 0) {
        swr_free(&swr);
        avcodec_free_context(&ctx);
        return false;
    }

    *out_ctx = ctx;
    *out_swr = swr;
    return true;
}

static bool open_sub_decoder(AVFormatContext *fmt, int stream_idx, AVCodecContext **out_ctx) {
    *out_ctx = NULL;
    if (stream_idx < 0 || stream_idx >= (int)fmt->nb_streams) return false;

    AVStream *st = fmt->streams[stream_idx];
    const AVCodec *dec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!dec) {
        LOG_WARN("No subtitle decoder for codec %s", avcodec_get_name(st->codecpar->codec_id));
        return false;
    }

    AVCodecContext *ctx = avcodec_alloc_context3(dec);
    if (!ctx) return false;
    if (avcodec_parameters_to_context(ctx, st->codecpar) < 0 ||
        avcodec_open2(ctx, dec, NULL) < 0) {
        avcodec_free_context(&ctx);
        return false;
    }

    sub_reset_track();
    if (st->codecpar->extradata && st->codecpar->extradata_size > 0 &&
        (st->codecpar->codec_id == AV_CODEC_ID_ASS || st->codecpar->codec_id == AV_CODEC_ID_SSA)) {
        sub_load_ass_header(st->codecpar->extradata, st->codecpar->extradata_size);
    } else {
        sub_load_text_header();
    }

    *out_ctx = ctx;
    return true;
}

static int interrupt_cb(void *opaque) {
    (void)opaque;
    pthread_mutex_lock(&g_player.lock);
    bool abort_io = g_player.quit_requested || g_player.stop_requested || g_player.open_requested;
    pthread_mutex_unlock(&g_player.lock);
    return abort_io ? 1 : 0;
}

static void run_playback_session(const char *url, const char *title) {
    AVFormatContext *fmt = avformat_alloc_context();
    if (!fmt) return;
    fmt->interrupt_callback.callback = interrupt_cb;
    fmt->probesize = 2 * 1024 * 1024;
    fmt->max_analyze_duration = 3 * AV_TIME_BASE;

    AVDictionary *opts = NULL;
    if (is_network_url(url)) {
        av_dict_set(&opts, "reconnect", "1", 0);
        av_dict_set(&opts, "reconnect_streamed", "1", 0);
        av_dict_set(&opts, "reconnect_delay_max", "5", 0);
        av_dict_set(&opts, "rw_timeout", "10000000", 0);
        av_dict_set(&opts, "user_agent", "MPV-WebOS/0.1", 0);
    }

    LOG_INFO("Opening media: %s", url);
    int ret = avformat_open_input(&fmt, url, NULL, &opts);
    av_dict_free(&opts);
    if (ret < 0) {
        char errbuf[128];
        av_strerror(ret, errbuf, sizeof(errbuf));
        LOG_ERR("avformat_open_input failed: %s", errbuf);
        pthread_mutex_lock(&g_player.lock);
        g_player.status.state = PLAYER_ERROR;
        snprintf(g_player.status.error_msg, sizeof(g_player.status.error_msg),
                 "Open failed: %s", errbuf);
        pthread_mutex_unlock(&g_player.lock);
        avformat_free_context(fmt);
        return;
    }

    if (avformat_find_stream_info(fmt, NULL) < 0) {
        LOG_ERR("avformat_find_stream_info failed");
        pthread_mutex_lock(&g_player.lock);
        g_player.status.state = PLAYER_ERROR;
        snprintf(g_player.status.error_msg, sizeof(g_player.status.error_msg),
                 "Could not inspect stream info");
        pthread_mutex_unlock(&g_player.lock);
        avformat_close_input(&fmt);
        return;
    }

    int video_idx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (video_idx < 0) {
        LOG_ERR("No video stream found");
        pthread_mutex_lock(&g_player.lock);
        g_player.status.state = PLAYER_ERROR;
        snprintf(g_player.status.error_msg, sizeof(g_player.status.error_msg),
                 "No video stream in media");
        pthread_mutex_unlock(&g_player.lock);
        avformat_close_input(&fmt);
        return;
    }

    AVStream *vst = fmt->streams[video_idx];
    ndl_video_codec_t ndl_codec = map_av_codec(vst->codecpar->codec_id);
    if (ndl_codec == NDL_VCODEC_NONE) {
        LOG_WARN("Video codec %s not supported by NDL hardware decoder",
                 avcodec_get_name(vst->codecpar->codec_id));
        pthread_mutex_lock(&g_player.lock);
        g_player.status.state = PLAYER_ERROR;
        snprintf(g_player.status.error_msg, sizeof(g_player.status.error_msg),
                 "Unsupported HW codec: %s", avcodec_get_name(vst->codecpar->codec_id));
        pthread_mutex_unlock(&g_player.lock);
        avformat_close_input(&fmt);
        return;
    }

    int width = vst->codecpar->width > 0 ? vst->codecpar->width : 1920;
    int height = vst->codecpar->height > 0 ? vst->codecpar->height : 1080;
    int fps = 30;
    if (vst->avg_frame_rate.num > 0 && vst->avg_frame_rate.den > 0) {
        fps = (int)(av_q2d(vst->avg_frame_rate) + 0.5);
        if (fps <= 0 || fps > 120) fps = 30;
    }

    /* Enumerate audio and subtitle tracks */
    pthread_mutex_lock(&g_player.lock);
    g_player.status.audio_track_count = 0;
    g_player.status.sub_track_count = 0;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        AVStream *st = fmt->streams[i];
        const AVDictionaryEntry *lang = av_dict_get(st->metadata, "language", NULL, 0);
        const AVDictionaryEntry *st_title = av_dict_get(st->metadata, "title", NULL, 0);
        if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO &&
            g_player.status.audio_track_count < PLAYER_MAX_TRACKS) {
            int idx = g_player.status.audio_track_count++;
            g_player.status.audio_tracks[idx].stream_index = (int)i;
            snprintf(g_player.status.audio_tracks[idx].label, 96, "%s (%s)%s%s",
                     lang ? lang->value : "und",
                     avcodec_get_name(st->codecpar->codec_id),
                     st_title ? " - " : "",
                     st_title ? st_title->value : "");
        } else if (st->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE &&
                   g_player.status.sub_track_count < PLAYER_MAX_TRACKS) {
            int idx = g_player.status.sub_track_count++;
            g_player.status.sub_tracks[idx].stream_index = (int)i;
            snprintf(g_player.status.sub_tracks[idx].label, 96, "%s (%s)%s%s",
                     lang ? lang->value : "und",
                     avcodec_get_name(st->codecpar->codec_id),
                     st_title ? " - " : "",
                     st_title ? st_title->value : "");
        }
    }

    int best_audio_stream = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, video_idx, NULL, 0);
    int active_audio_idx = -1;
    for (int i = 0; i < g_player.status.audio_track_count; ++i) {
        if (g_player.status.audio_tracks[i].stream_index == best_audio_stream) {
            active_audio_idx = i;
            break;
        }
    }
    if (active_audio_idx < 0 && g_player.status.audio_track_count > 0) {
        active_audio_idx = 0;
        best_audio_stream = g_player.status.audio_tracks[0].stream_index;
    }

    bool sidecar_loaded = false;
    if (!is_network_url(url)) {
        sidecar_loaded = sub_load_sidecar_file(url);
    }

    int active_sub_idx = -1;
    int active_sub_stream = -1;
    if (!sidecar_loaded && g_player.status.sub_track_count > 0) {
        active_sub_idx = 0;
        active_sub_stream = g_player.status.sub_tracks[0].stream_index;
    }

    g_player.status.active_audio_idx = active_audio_idx;
    g_player.status.active_sub_idx = active_sub_idx;
    g_player.status.has_sidecar_sub = sidecar_loaded;
    g_player.status.duration_sec = (fmt->duration > 0) ? ((double)fmt->duration / AV_TIME_BASE) : 0.0;
    g_player.status.position_sec = 0.0;
    snprintf(g_player.status.video_info, sizeof(g_player.status.video_info),
             "%s %dx%d @%dfps", codec_short_name(vst->codecpar->codec_id), width, height, fps);
    if (title && title[0]) {
        snprintf(g_player.status.title, sizeof(g_player.status.title), "%s", title);
    } else {
        extract_filename(url, g_player.status.title, sizeof(g_player.status.title));
    }
    pthread_mutex_unlock(&g_player.lock);

    /* Open audio & subtitle decoders + NDL HW pipeline */
    AVCodecContext *adec = NULL;
    SwrContext *swr = NULL;
    if (best_audio_stream >= 0) {
        open_audio_decoder(fmt, best_audio_stream, &adec, &swr);
    }

    AVCodecContext *sdec = NULL;
    if (active_sub_stream >= 0) {
        open_sub_decoder(fmt, active_sub_stream, &sdec);
    } else if (!sidecar_loaded) {
        sub_reset_track();
    }

    if (!ndl_load(ndl_codec, width, height, fps, adec ? 48000 : 0, adec ? 2 : 0)) {
        LOG_ERR("ndl_load failed");
        pthread_mutex_lock(&g_player.lock);
        g_player.status.state = PLAYER_ERROR;
        snprintf(g_player.status.error_msg, sizeof(g_player.status.error_msg),
                 "NDL hardware decoder load failed");
        pthread_mutex_unlock(&g_player.lock);
        if (sdec) avcodec_free_context(&sdec);
        if (swr) swr_free(&swr);
        if (adec) avcodec_free_context(&adec);
        avformat_close_input(&fmt);
        return;
    }

    AVBSFContext *bsf = create_annexb_bsf(vst);
    AVPacket *pkt = av_packet_alloc();
    AVPacket *bsf_pkt = av_packet_alloc();
    AVFrame *aframe = av_frame_alloc();
    uint8_t *pcm_buf = (uint8_t *)av_malloc(MAX_AUDIO_FRAME);

    pthread_mutex_lock(&g_player.lock);
    g_player.status.state = PLAYER_PLAYING;
    g_player.status.error_msg[0] = '\0';
    pthread_mutex_unlock(&g_player.lock);

    bool paused = false;
    bool clock_started = false;
    int64_t wall_origin_us = av_gettime_relative();
    int64_t pts_origin_us = 0;
    double last_pos_sec = 0.0;

    while (1) {
        pthread_mutex_lock(&g_player.lock);
        bool should_exit = g_player.quit_requested || g_player.stop_requested || g_player.open_requested;
        bool do_toggle_pause = g_player.pause_toggle_requested;
        bool do_set_pause = g_player.set_pause_requested;
        bool set_pause_val = g_player.set_pause_value;
        bool do_seek = g_player.seek_requested;
        double seek_sec = g_player.seek_target_sec;
        bool do_audio_sw = g_player.audio_switch_requested;
        int req_audio_idx = g_player.requested_audio_idx;
        bool do_sub_sw = g_player.sub_switch_requested;
        int req_sub_idx = g_player.requested_sub_idx;

        g_player.pause_toggle_requested = false;
        g_player.set_pause_requested = false;
        g_player.seek_requested = false;
        g_player.audio_switch_requested = false;
        g_player.sub_switch_requested = false;
        pthread_mutex_unlock(&g_player.lock);

        if (should_exit) break;

        if (do_toggle_pause || do_set_pause) {
            bool new_paused = do_set_pause ? set_pause_val : !paused;
            if (new_paused != paused) {
                paused = new_paused;
                ndl_pause(paused);
                if (!paused) {
                    wall_origin_us = av_gettime_relative();
                    pts_origin_us = (int64_t)(last_pos_sec * 1000000.0);
                    clock_started = true;
                }
                pthread_mutex_lock(&g_player.lock);
                g_player.status.state = paused ? PLAYER_PAUSED : PLAYER_PLAYING;
                pthread_mutex_unlock(&g_player.lock);
            }
        }

        if (do_seek) {
            if (seek_sec < 0.0) seek_sec = 0.0;
            int64_t ts = (int64_t)(seek_sec * AV_TIME_BASE);
            if (av_seek_frame(fmt, -1, ts, AVSEEK_FLAG_BACKWARD) >= 0) {
                if (adec) avcodec_flush_buffers(adec);
                if (sdec) avcodec_flush_buffers(sdec);
                if (bsf) av_bsf_flush(bsf);
                ndl_flush();
                clock_started = false;
                last_pos_sec = seek_sec;
                pthread_mutex_lock(&g_player.lock);
                g_player.status.position_sec = seek_sec;
                pthread_mutex_unlock(&g_player.lock);
                LOG_INFO("Seeked to %.2fs", seek_sec);
            }
        }

        if (do_audio_sw) {
            pthread_mutex_lock(&g_player.lock);
            int target_stream = -1;
            if (req_audio_idx >= 0 && req_audio_idx < g_player.status.audio_track_count) {
                target_stream = g_player.status.audio_tracks[req_audio_idx].stream_index;
                g_player.status.active_audio_idx = req_audio_idx;
            }
            pthread_mutex_unlock(&g_player.lock);
            if (target_stream >= 0) {
                if (swr) swr_free(&swr);
                if (adec) avcodec_free_context(&adec);
                best_audio_stream = target_stream;
                open_audio_decoder(fmt, best_audio_stream, &adec, &swr);
            }
        }

        if (do_sub_sw) {
            pthread_mutex_lock(&g_player.lock);
            int target_stream = -1;
            if (req_sub_idx >= 0 && req_sub_idx < g_player.status.sub_track_count) {
                target_stream = g_player.status.sub_tracks[req_sub_idx].stream_index;
            }
            g_player.status.active_sub_idx = req_sub_idx;
            pthread_mutex_unlock(&g_player.lock);

            if (sdec) avcodec_free_context(&sdec);
            active_sub_stream = target_stream;
            if (active_sub_stream >= 0) {
                open_sub_decoder(fmt, active_sub_stream, &sdec);
                sub_set_enabled(true);
            } else {
                sub_reset_track();
                if (!is_network_url(url) && req_sub_idx == -1) {
                    sub_load_sidecar_file(url);
                }
            }
        }

        if (paused) {
            av_usleep(20000);
            continue;
        }

        int rd = av_read_frame(fmt, pkt);
        if (rd < 0) {
            if (rd == AVERROR_EOF) {
                LOG_INFO("Reached EOF");
                pthread_mutex_lock(&g_player.lock);
                g_player.status.state = PLAYER_EOF;
                pthread_mutex_unlock(&g_player.lock);
                /* Wait briefly in case user seeks back or closes */
                for (int w = 0; w < 50; ++w) {
                    pthread_mutex_lock(&g_player.lock);
                    bool done = g_player.quit_requested || g_player.stop_requested ||
                                g_player.open_requested || g_player.seek_requested;
                    pthread_mutex_unlock(&g_player.lock);
                    if (done) break;
                    av_usleep(50000);
                }
                pthread_mutex_lock(&g_player.lock);
                bool seek_after_eof = g_player.seek_requested;
                pthread_mutex_unlock(&g_player.lock);
                if (seek_after_eof) continue;
            } else {
                char errbuf[128];
                av_strerror(rd, errbuf, sizeof(errbuf));
                LOG_ERR("av_read_frame error: %s", errbuf);
                pthread_mutex_lock(&g_player.lock);
                g_player.status.state = PLAYER_ERROR;
                snprintf(g_player.status.error_msg, sizeof(g_player.status.error_msg),
                         "Read error: %s", errbuf);
                pthread_mutex_unlock(&g_player.lock);
            }
            break;
        }

        if (pkt->stream_index == video_idx) {
            int64_t pts_raw = (pkt->pts != AV_NOPTS_VALUE) ? pkt->pts : pkt->dts;
            int64_t pts_us = (pts_raw != AV_NOPTS_VALUE)
                                 ? av_rescale_q(pts_raw, vst->time_base, AV_TIME_BASE_Q)
                                 : (int64_t)(last_pos_sec * 1000000.0);

            if (!clock_started) {
                wall_origin_us = av_gettime_relative();
                pts_origin_us = pts_us;
                clock_started = true;
            }

            /* Pace submission to avoid overflowing NDL hardware decode queue */
            while (1) {
                int64_t elapsed_wall = av_gettime_relative() - wall_origin_us;
                int64_t clock_pts_us = pts_origin_us + elapsed_wall;
                if (pts_us <= clock_pts_us + MAX_LEAD_US) break;

                pthread_mutex_lock(&g_player.lock);
                bool interrupt = g_player.quit_requested || g_player.stop_requested ||
                                 g_player.open_requested || g_player.seek_requested ||
                                 g_player.pause_toggle_requested || g_player.set_pause_requested;
                pthread_mutex_unlock(&g_player.lock);
                if (interrupt) break;
                av_usleep(10000);
            }

            last_pos_sec = (double)pts_us / 1000000.0;
            if (last_pos_sec >= 0.0) {
                pthread_mutex_lock(&g_player.lock);
                g_player.status.position_sec = last_pos_sec;
                pthread_mutex_unlock(&g_player.lock);
            }

            if (bsf) {
                if (av_bsf_send_packet(bsf, pkt) == 0) {
                    while (av_bsf_receive_packet(bsf, bsf_pkt) == 0) {
                        ndl_play_video(bsf_pkt->data, (unsigned int)bsf_pkt->size,
                                       (long long)pts_us * 1000LL);
                        av_packet_unref(bsf_pkt);
                    }
                }
            } else {
                ndl_play_video(pkt->data, (unsigned int)pkt->size,
                               (long long)pts_us * 1000LL);
            }
        } else if (adec && pkt->stream_index == best_audio_stream) {
            if (avcodec_send_packet(adec, pkt) == 0) {
                while (avcodec_receive_frame(adec, aframe) == 0) {
                    int out_samples = swr_get_out_samples(swr, aframe->nb_samples);
                    if (out_samples > 0 && out_samples * 4 <= MAX_AUDIO_FRAME) {
                        uint8_t *out_ptr[1] = { pcm_buf };
                        int converted = swr_convert(swr, out_ptr, out_samples,
                                                    (const uint8_t **)aframe->extended_data,
                                                    aframe->nb_samples);
                        if (converted > 0) {
                            int64_t apts_us = (aframe->pts != AV_NOPTS_VALUE)
                                ? av_rescale_q(aframe->pts, fmt->streams[best_audio_stream]->time_base, AV_TIME_BASE_Q)
                                : (int64_t)(last_pos_sec * 1000000.0);
                            ndl_play_audio(pcm_buf, (unsigned int)(converted * 4),
                                           (long long)apts_us * 1000LL);
                        }
                    }
                    av_frame_unref(aframe);
                }
            }
        } else if (sdec && pkt->stream_index == active_sub_stream) {
            AVSubtitle sub;
            int got_sub = 0;
            if (avcodec_decode_subtitle2(sdec, &sub, &got_sub, pkt) >= 0 && got_sub) {
                double start_sec = (pkt->pts != AV_NOPTS_VALUE)
                    ? pkt->pts * av_q2d(fmt->streams[active_sub_stream]->time_base)
                    : last_pos_sec;
                start_sec += (double)sub.start_display_time / 1000.0;
                double dur_sec = (sub.end_display_time > sub.start_display_time)
                    ? (double)(sub.end_display_time - sub.start_display_time) / 1000.0
                    : 3.0;

                for (unsigned i = 0; i < sub.num_rects; ++i) {
                    AVSubtitleRect *rect = sub.rects[i];
                    if (rect->ass && rect->ass[0]) {
                        sub_push_ass_chunk(rect->ass, (int)strlen(rect->ass), start_sec, dur_sec);
                    } else if (rect->text && rect->text[0]) {
                        sub_push_text_event(rect->text, start_sec, dur_sec);
                    }
                }
                avsubtitle_free(&sub);
            }
        }

        av_packet_unref(pkt);
    }

    av_free(pcm_buf);
    av_frame_free(&aframe);
    av_packet_free(&bsf_pkt);
    av_packet_free(&pkt);
    if (bsf) av_bsf_free(&bsf);
    ndl_unload();
    if (sdec) avcodec_free_context(&sdec);
    if (swr) swr_free(&swr);
    if (adec) avcodec_free_context(&adec);
    avformat_close_input(&fmt);

    pthread_mutex_lock(&g_player.lock);
    if (g_player.status.state != PLAYER_ERROR && g_player.status.state != PLAYER_EOF) {
        g_player.status.state = PLAYER_IDLE;
    }
    pthread_mutex_unlock(&g_player.lock);
}

static void *player_thread_main(void *arg) {
    (void)arg;
    while (1) {
        pthread_mutex_lock(&g_player.lock);
        while (!g_player.quit_requested && !g_player.open_requested) {
            pthread_cond_wait(&g_player.cond, &g_player.lock);
        }
        if (g_player.quit_requested) {
            pthread_mutex_unlock(&g_player.lock);
            break;
        }

        char url[1024];
        char title[256];
        snprintf(url, sizeof(url), "%s", g_player.pending_url);
        snprintf(title, sizeof(title), "%s", g_player.pending_title);
        g_player.open_requested = false;
        g_player.stop_requested = false;
        g_player.status.state = PLAYER_LOADING;
        snprintf(g_player.status.url, sizeof(g_player.status.url), "%s", url);
        g_player.status.error_msg[0] = '\0';
        pthread_mutex_unlock(&g_player.lock);

        run_playback_session(url, title);
    }
    return NULL;
}

bool player_init(void) {
    avformat_network_init();
    pthread_mutex_lock(&g_player.lock);
    memset(&g_player.status, 0, sizeof(g_player.status));
    g_player.status.active_audio_idx = -1;
    g_player.status.active_sub_idx = -1;
    g_player.quit_requested = false;
    g_player.thread_running = (pthread_create(&g_player.thread, NULL, player_thread_main, NULL) == 0);
    bool ok = g_player.thread_running;
    pthread_mutex_unlock(&g_player.lock);
    return ok;
}

void player_shutdown(void) {
    pthread_mutex_lock(&g_player.lock);
    g_player.quit_requested = true;
    g_player.stop_requested = true;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);

    if (g_player.thread_running) {
        pthread_join(g_player.thread, NULL);
        g_player.thread_running = false;
    }
    avformat_network_deinit();
}

bool player_open(const char *url, const char *title) {
    if (!url || !url[0]) return false;
    pthread_mutex_lock(&g_player.lock);
    snprintf(g_player.pending_url, sizeof(g_player.pending_url), "%s", url);
    snprintf(g_player.pending_title, sizeof(g_player.pending_title), "%s", title ? title : "");
    g_player.stop_requested = true;
    g_player.open_requested = true;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);
    return true;
}

void player_stop(void) {
    pthread_mutex_lock(&g_player.lock);
    g_player.stop_requested = true;
    g_player.open_requested = false;
    g_player.status.state = PLAYER_IDLE;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);
}

void player_toggle_pause(void) {
    pthread_mutex_lock(&g_player.lock);
    g_player.pause_toggle_requested = true;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);
}

void player_set_paused(bool paused) {
    pthread_mutex_lock(&g_player.lock);
    g_player.set_pause_requested = true;
    g_player.set_pause_value = paused;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);
}

void player_seek_rel(double delta_sec) {
    pthread_mutex_lock(&g_player.lock);
    double target = g_player.status.position_sec + delta_sec;
    if (target < 0.0) target = 0.0;
    if (g_player.status.duration_sec > 0.0 && target > g_player.status.duration_sec - 1.0) {
        target = g_player.status.duration_sec - 1.0;
    }
    g_player.seek_target_sec = target;
    g_player.seek_requested = true;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);
}

void player_seek_abs(double target_sec) {
    pthread_mutex_lock(&g_player.lock);
    if (target_sec < 0.0) target_sec = 0.0;
    g_player.seek_target_sec = target_sec;
    g_player.seek_requested = true;
    pthread_cond_broadcast(&g_player.cond);
    pthread_mutex_unlock(&g_player.lock);
}

void player_cycle_audio(void) {
    pthread_mutex_lock(&g_player.lock);
    if (g_player.status.audio_track_count > 1) {
        g_player.requested_audio_idx =
            (g_player.status.active_audio_idx + 1) % g_player.status.audio_track_count;
        g_player.audio_switch_requested = true;
    }
    pthread_mutex_unlock(&g_player.lock);
}

void player_cycle_subtitle(void) {
    pthread_mutex_lock(&g_player.lock);
    if (g_player.status.sub_track_count > 0) {
        int next = g_player.status.active_sub_idx + 1;
        if (next >= g_player.status.sub_track_count) next = -1;
        g_player.requested_sub_idx = next;
        g_player.sub_switch_requested = true;
    } else {
        sub_set_enabled(!sub_is_enabled());
    }
    pthread_mutex_unlock(&g_player.lock);
}

void player_get_status(player_status_t *out_status) {
    if (!out_status) return;
    pthread_mutex_lock(&g_player.lock);
    *out_status = g_player.status;
    pthread_mutex_unlock(&g_player.lock);
}
