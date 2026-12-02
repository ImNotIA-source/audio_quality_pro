/*
 * audio_decode.c — Décodage audio multi-formats via FFmpeg
 * Supporte : MP3, WAV, FLAC, M4A, OGG, OPUS, AIFF, WMA, WV
 * Identique à _read_audio_file() et _read_audio_stereo() du Python
 */

#include "audio_decode.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
#include <string.h>
#include <stdio.h>

/* ─── Détection extension lossy ───────────────────────────────────── */
static bool ext_is_lossy(const char *ext)
{
    return is_lossy_extension(ext);
}

/* ─── Extraction extension ────────────────────────────────────────── */
static void get_extension(const char *path, char *ext, size_t ext_size)
{
    const char *dot = strrchr(path, '.');
    if (dot && ext_size > 0) {
        size_t len = strlen(dot);
        if (len >= ext_size) len = ext_size - 1;
        memcpy(ext, dot, len);
        ext[len] = '\0';
    } else {
        ext[0] = '\0';
    }
}

/* ─── Décodage principal ──────────────────────────────────────────── */
AudioData audio_decode(const char *filepath)
{
    AudioData ad;
    memset(&ad, 0, sizeof(ad));
    strcpy(ad.error, "");

    if (!filepath) {
        strcpy(ad.error, "Chemin vide");
        return ad;
    }

    /* Ouvrir le fichier */
    AVFormatContext *fmt_ctx = NULL;
    if (avformat_open_input(&fmt_ctx, filepath, NULL, NULL) < 0) {
        snprintf(ad.error, sizeof(ad.error), "Impossible d'ouvrir '%s'", filepath);
        return ad;
    }

    /* Charger les métadonnées */
    if (avformat_find_stream_info(fmt_ctx, NULL) < 0) {
        snprintf(ad.error, sizeof(ad.error), "Impossible de lire les infos de '%s'", filepath);
        avformat_close_input(&fmt_ctx);
        return ad;
    }

    /* Trouver le premier flux audio */
    int audio_stream_idx = -1;
    AVCodecParameters *codec_params = NULL;
    for (unsigned int i = 0; i < fmt_ctx->nb_streams; i++) {
        if (fmt_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            audio_stream_idx = (int)i;
            codec_params = fmt_ctx->streams[i]->codecpar;
            break;
        }
    }

    if (audio_stream_idx < 0) {
        snprintf(ad.error, sizeof(ad.error), "Aucun flux audio dans '%s'", filepath);
        avformat_close_input(&fmt_ctx);
        return ad;
    }

    /* Extraire les métadonnées de base depuis codec_params */
    ad.sr = codec_params->sample_rate;
    ad.channels = codec_params->ch_layout.nb_channels;
    if (ad.channels == 0) ad.channels = 2;  /* fallback */
    ad.bit_depth = codec_params->bits_per_raw_sample > 0
                   ? codec_params->bits_per_raw_sample : 16;
    log_msg("[decode] codec_params: sr=%d, ch=%d, bit_depth=%d\n",
            ad.sr, ad.channels, ad.bit_depth);

    /* Extension et type lossy */
    get_extension(filepath, ad.extension, sizeof(ad.extension));
    ad.is_lossy = ext_is_lossy(ad.extension);

    /* Trouver et ouvrir le décodeur */
    AVCodec *codec = avcodec_find_decoder(codec_params->codec_id);
    if (!codec) {
        snprintf(ad.error, sizeof(ad.error), "Décodeur non trouvé pour '%s'", filepath);
        avformat_close_input(&fmt_ctx);
        return ad;
    }

    AVCodecContext *codec_ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(codec_ctx, codec_params);
    if (avcodec_open2(codec_ctx, codec, NULL) < 0) {
        snprintf(ad.error, sizeof(ad.error), "Erreur ouverture décodeur pour '%s'", filepath);
        avcodec_free_context(&codec_ctx);
        avformat_close_input(&fmt_ctx);
        return ad;
    }

    /*
     * FFmpeg 9.0 : apres avcodec_open2, codec_ctx est la source fiable.
     * codec_params->sample_rate peut etre incorrect pour certains fichiers MP3.
     */
    log_msg("[decode] codec_ctx (post-open): sr=%d, ch=%d, fmt=%d\n",
            codec_ctx->sample_rate, codec_ctx->ch_layout.nb_channels, codec_ctx->sample_fmt);

    /* Utiliser codec_ctx->sample_rate comme source fiable */
    if (codec_ctx->sample_rate > 0 && codec_ctx->sample_rate < 192000) {
        ad.sr = codec_ctx->sample_rate;
    }
    if (ad.sr <= 0 || ad.sr >= 192000) {
        log_msg("[decode] WARNING: sample rate invalide (%d), fallback 44100\n", ad.sr);
        ad.sr = 44100;
    }

    /* Sauvegarder le channel layout pour le resampler */
    AVChannelLayout saved_in_layout = codec_ctx->ch_layout;
    if (saved_in_layout.nb_channels <= 0) {
        saved_in_layout = codec_params->ch_layout;
    }

    /* Bitrate */
    if (codec_params->bit_rate > 0) {
        ad.bitrate_kbps = (int)(codec_params->bit_rate / 1000);
    } else if (fmt_ctx->bit_rate > 0) {
        ad.bitrate_kbps = (int)(fmt_ctx->bit_rate / 1000);
    } else {
        /* Estimation depuis la taille du fichier */
        int64_t duration_us = fmt_ctx->duration;
        if (duration_us > 0) {
            double duration_s = duration_us / 1000000.0;
            double file_size = avio_size(fmt_ctx->pb);
            if (file_size > 0 && duration_s > 0) {
                ad.bitrate_kbps = (int)((file_size * 8.0) / (duration_s * 1000.0));
            }
        }
    }

    /* VBR detection pour MP3 */
    ad.vbr = false;

    /*
     * Configurer le resampler pour float32 stéréo.
     * FFmpeg 9.0 : utiliser swr_alloc_set_opts2() avec AVChannelLayout.
     */
    /* Construire le layout d'entree */
    AVChannelLayout in_layout = {0};
    if (saved_in_layout.nb_channels > 0) {
        av_channel_layout_copy(&in_layout, &saved_in_layout);
    } else {
        log_msg("[decode] WARNING: channel layout vide, fallback stereo\n");
        in_layout = (AVChannelLayout)AV_CHANNEL_LAYOUT_STEREO;
    }

    AVChannelLayout out_layout = (AVChannelLayout)AV_CHANNEL_LAYOUT_STEREO;

    enum AVSampleFormat in_fmt = codec_ctx->sample_fmt;
    if (in_fmt == AV_SAMPLE_FMT_NONE) {
        log_msg("[decode] WARNING: sample_fmt inconnu, fallback FLT\n");
        in_fmt = AV_SAMPLE_FMT_FLT;
    }

    char in_desc[128] = {0};
    char out_desc[128] = {0};
    av_channel_layout_describe(&in_layout, in_desc, sizeof(in_desc));
    av_channel_layout_describe(&out_layout, out_desc, sizeof(out_desc));
    log_msg("[decode] swr config: in=%s fmt=%d sr=%d, out=%s fmt=FLT sr=%d\n",
            in_desc, in_fmt, ad.sr, out_desc, ad.sr);

    /* swr_alloc_set_opts2 : API FFmpeg 9.0 avec AVChannelLayout */
    SwrContext *swr = NULL;
    {
        int ret = swr_alloc_set_opts2(&swr,
            &out_layout, AV_SAMPLE_FMT_FLT, ad.sr,
            &in_layout, in_fmt, ad.sr,
            0, NULL);
        log_msg("[decode] swr_alloc_set_opts2 ret=%d\n", ret);
    }

    if (!swr) {
        snprintf(ad.error, sizeof(ad.error), "swr_alloc_set_opts2 echoue pour '%s'", filepath);
        avcodec_free_context(&codec_ctx);
        avformat_close_input(&fmt_ctx);
        return ad;
    }

    if (swr_init(swr) < 0) {
        log_msg("[decode] ERREUR swr_init pour '%s'\n", filepath);
        snprintf(ad.error, sizeof(ad.error), "swr_init echoue pour '%s'", filepath);
        swr_free(&swr);
        avcodec_free_context(&codec_ctx);
        avformat_close_input(&fmt_ctx);
        return ad;
    }
    log_msg("[decode] swr_init OK\n");

    /* Compter les échantillons */
    int total_samples = 0;
    int max_alloc = 0;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();

    /* Premier pass: compter les échantillons */
    while (av_read_frame(fmt_ctx, pkt) >= 0) {
        if (pkt->stream_index == audio_stream_idx) {
            if (avcodec_send_packet(codec_ctx, pkt) >= 0) {
                while (avcodec_receive_frame(codec_ctx, frame) >= 0) {
                    int out_samples = av_rescale_rnd(
                        swr_get_delay(swr, ad.sr) + frame->nb_samples,
                        ad.sr, ad.sr,
                        AV_ROUND_UP);
                    max_alloc += out_samples;
                }
            }
        }
        av_packet_unref(pkt);
    }

    /* Drain du décodeur: consommer les frames résiduelles */
    avcodec_send_packet(codec_ctx, NULL);
    while (avcodec_receive_frame(codec_ctx, frame) >= 0) {
        int out_samples = av_rescale_rnd(
            swr_get_delay(swr, ad.sr) + frame->nb_samples,
            ad.sr, ad.sr,
            AV_ROUND_UP);
        max_alloc += out_samples;
    }

    /* Flush du décodeur et du resampler pour repartir propre */
    avcodec_flush_buffers(codec_ctx);
    av_seek_frame(fmt_ctx, audio_stream_idx, 0, AVSEEK_FLAG_BACKWARD);

    /* Allouer buffers */
    float *mono_buf = (float *)calloc(max_alloc * 2, sizeof(float));
    float *left_buf = (float *)calloc(max_alloc, sizeof(float));
    float *right_buf = (float *)calloc(max_alloc, sizeof(float));

    if (!mono_buf || !left_buf || !right_buf) {
        snprintf(ad.error, sizeof(ad.error), "Mémoire insuffisante pour '%s'", filepath);
        free(mono_buf); free(left_buf); free(right_buf);
        av_frame_free(&frame);
        av_packet_free(&pkt);
        swr_free(&swr);
        avcodec_free_context(&codec_ctx);
        avformat_close_input(&fmt_ctx);
        return ad;
    }

    /* Deuxième pass: décoder et convertir */
    int mono_offset = 0;
    int stereo_offset = 0;

    /*
     * Buffer de sortie pré-alloué pour swr_convert.
     * Taille max = nb_samples_max * nb_canal * taille_float.
     * On utilise un buffer unique réutilisé à chaque frame pour éviter
     * les problèmes de réallocation par swr_convert (corruption de heap).
     */
    int max_frame_samples = 48000;  /* taille max typique d'une frame audio */
    uint8_t *swr_out_data = (uint8_t *)malloc(max_frame_samples * 2 * sizeof(float));

    while (av_read_frame(fmt_ctx, pkt) >= 0) {
        if (pkt->stream_index == audio_stream_idx) {
            int ret = avcodec_send_packet(codec_ctx, pkt);
            if (ret >= 0) {
                while (avcodec_receive_frame(codec_ctx, frame) >= 0) {
                    uint8_t *out_planes[1] = { swr_out_data };
                    int out_nb = swr_convert(swr, out_planes,
                                             frame->nb_samples,
                                             (const uint8_t **)frame->data,
                                             frame->nb_samples);

                    if (out_nb <= 0) continue;

                    float *out_buf = (float *)swr_out_data;
                    int nb_ch = 2;
                    int samples = out_nb;

                    /* Limiter pour éviter tout débordement */
                    if (mono_offset + samples > max_alloc)
                        samples = max_alloc - mono_offset;
                    if (stereo_offset + samples > max_alloc)
                        samples = max_alloc - stereo_offset;
                    if (samples <= 0) break;

                    /* Interlacer → mono + stéréo */
                    for (int i = 0; i < samples; i++) {
                        float l = out_buf[i * nb_ch + 0];
                        float r = (nb_ch > 1) ? out_buf[i * nb_ch + 1] : l;
                        mono_buf[mono_offset++] = (l + r) * 0.5f;
                        left_buf[stereo_offset] = l;
                        right_buf[stereo_offset] = r;
                        stereo_offset++;
                    }
                }
            }
        }
        av_packet_unref(pkt);
    }

    /* Drain du décodeur: consommer les frames résiduelles du buffer */
    avcodec_send_packet(codec_ctx, NULL);
    while (avcodec_receive_frame(codec_ctx, frame) >= 0) {
        uint8_t *out_planes[1] = { swr_out_data };
        int out_nb = swr_convert(swr, out_planes,
                                 frame->nb_samples,
                                 (const uint8_t **)frame->data,
                                 frame->nb_samples);

        if (out_nb <= 0) continue;

        float *out_buf = (float *)swr_out_data;
        int samples = out_nb;
        if (mono_offset + samples > max_alloc)
            samples = max_alloc - mono_offset;
        if (stereo_offset + samples > max_alloc)
            samples = max_alloc - stereo_offset;
        if (samples <= 0) break;

        for (int i = 0; i < samples; i++) {
            float l = out_buf[i * 2 + 0];
            float r = out_buf[i * 2 + 1];
            mono_buf[mono_offset++] = (l + r) * 0.5f;
            left_buf[stereo_offset] = l;
            right_buf[stereo_offset] = r;
            stereo_offset++;
        }
    }

    free(swr_out_data);

    ad.num_samples = mono_offset;
    ad.mono = mono_buf;
    ad.stereo[0] = left_buf;
    ad.stereo[1] = right_buf;

    /* Nettoyage */
    av_frame_free(&frame);
    av_packet_free(&pkt);
    swr_free(&swr);
    avcodec_free_context(&codec_ctx);
    avformat_close_input(&fmt_ctx);

    return ad;
}

/* ─── Libération ──────────────────────────────────────────────────── */
void audio_free(AudioData *ad)
{
    if (!ad) return;
    free(ad->mono);
    free(ad->stereo[0]);
    free(ad->stereo[1]);
    ad->mono = NULL;
    ad->stereo[0] = NULL;
    ad->stereo[1] = NULL;
    ad->num_samples = 0;
}
