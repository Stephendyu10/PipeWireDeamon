/* PipeWire */
/* SPDX-FileCopyrightText: Copyright © 2022 Wim Taymans */
/* SPDX-License-Identifier: MIT */

/*
 [title]
 Audio capture using \ref pw_stream "pw_stream", with keyboard-toggled
 recording to WAV files.
 [title]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <termios.h>

#include <spa/param/audio/format-utils.h>

#include <pipewire/pipewire.h>

#pragma pack(push, 1)
typedef struct {
        char     riff[4];
        uint32_t size;
        char     wave[4];

        char     fmt[4];
        uint32_t fmt_size;

        uint16_t format;
        uint16_t channels;
        uint32_t sample_rate;
        uint32_t byte_rate;
        uint16_t block_align;
        uint16_t bits;

        char     data[4];
        uint32_t data_size;
} wav_header;
#pragma pack(pop)

struct data {
        struct pw_main_loop *loop;
        struct pw_stream *stream;
        struct spa_source *stdin_source;

        struct spa_audio_info format;
        unsigned move:1;

        /* recording state */
        FILE *wav_file;
        bool recording;
        uint32_t samples_written; /* per-channel frames written */

        /* saved terminal settings so we can restore them on exit */
        struct termios orig_termios;
        bool have_orig_termios;
};

/* ---------------------------------------------------------------------- */
/* WAV recording helpers                                                  */
/* ---------------------------------------------------------------------- */

static void write_wav_header(FILE *f, uint32_t sample_rate, uint16_t channels,
                uint16_t bits, uint32_t data_size)
{
        wav_header hdr;

        memcpy(hdr.riff, "RIFF", 4);
        hdr.size = 36 + data_size;
        memcpy(hdr.wave, "WAVE", 4);

        memcpy(hdr.fmt, "fmt ", 4);
        hdr.fmt_size = 16;

        hdr.format = 1; /* PCM */
        hdr.channels = channels;
        hdr.sample_rate = sample_rate;
        hdr.bits = bits;
        hdr.block_align = channels * (bits / 8);
        hdr.byte_rate = sample_rate * hdr.block_align;

        memcpy(hdr.data, "data", 4);
        hdr.data_size = data_size;

        fseek(f, 0, SEEK_SET);
        fwrite(&hdr, sizeof(hdr), 1, f);
}

static void start_recording(struct data *data)
{
        char filename[128];
        time_t now = time(NULL);
        struct tm tm_info;

        if (data->recording)
                return;

        if (data->format.info.raw.channels == 0) {
                fprintf(stdout, "\nno stream format negotiated yet, can't record\n");
                return;
        }

        localtime_r(&now, &tm_info);
        strftime(filename, sizeof(filename), "recording_%Y%m%d_%H%M%S.wav", &tm_info);

        data->wav_file = fopen(filename, "wb");
        if (data->wav_file == NULL) {
                fprintf(stdout, "\nfailed to open %s: %m\n", filename);
                return;
        }

        /* write a placeholder header now; we'll patch the size fields
         * in once we know how much data we wrote. */
        write_wav_header(data->wav_file,
                        data->format.info.raw.rate,
                        data->format.info.raw.channels,
                        16, 0);

        data->samples_written = 0;
        data->recording = true;

        fprintf(stdout, "\nrecording started -> %s\n", filename);
}

static void stop_recording(struct data *data)
{
        uint32_t data_size;

        if (!data->recording)
                return;

        data->recording = false;

        data_size = data->samples_written * data->format.info.raw.channels * sizeof(int16_t);

        /* patch the header with the real sizes now that we know them */
        write_wav_header(data->wav_file,
                        data->format.info.raw.rate,
                        data->format.info.raw.channels,
                        16, data_size);

        fclose(data->wav_file);
        data->wav_file = NULL;

        fprintf(stdout, "\nrecording stopped (%u frames written)\n",
                        data->samples_written);
}

static void toggle_recording(struct data *data)
{
        if (data->recording)
                stop_recording(data);
        else
                start_recording(data);
}

/* ---------------------------------------------------------------------- */
/* keyboard input handling                                                */
/* ---------------------------------------------------------------------- */

static void restore_terminal(struct data *data)
{
        if (data->have_orig_termios)
                tcsetattr(STDIN_FILENO, TCSANOW, &data->orig_termios);
}

static int enable_raw_terminal(struct data *data)
{
        struct termios raw;

        if (tcgetattr(STDIN_FILENO, &data->orig_termios) < 0)
                return -errno;
        data->have_orig_termios = true;

        raw = data->orig_termios;
        raw.c_lflag &= ~(ICANON | ECHO); /* no line buffering, no echo */
        raw.c_cc[VMIN] = 0;              /* non-blocking reads */
        raw.c_cc[VTIME] = 0;

        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0)
                return -errno;

        return 0;
}

static void on_input(void *userdata, int fd, uint32_t mask)
{
        struct data *data = userdata;
        char c;

        if (!(mask & SPA_IO_IN))
                return;

        /* drain everything currently available on stdin */
        while (read(fd, &c, 1) == 1) {
                switch (c) {
                case 'r':
                case 'R':
                        toggle_recording(data);
                        break;
                case 'q':
                case 'Q':
                        pw_main_loop_quit(data->loop);
                        break;
                default:
                        break;
                }
        }
}

/* ---------------------------------------------------------------------- */
/* stream callbacks                                                       */
/* ---------------------------------------------------------------------- */

/* our data processing function is in general:
 *
 *  struct pw_buffer *b;
 *  b = pw_stream_dequeue_buffer(stream);
 *
 *  .. consume stuff in the buffer ...
 *
 *  pw_stream_queue_buffer(stream, b);
 */
static void on_process(void *userdata)
{
        struct data *data = userdata;
        struct pw_buffer *b;
        struct spa_buffer *buf;
        float *samples, max;
        uint32_t c, n, n_channels, n_samples, peak;

        if ((b = pw_stream_dequeue_buffer(data->stream)) == NULL) {
                pw_log_warn("out of buffers: %m");
                return;
        }

        buf = b->buffer;
        if ((samples = buf->datas[0].data) == NULL)
                return;

        n_channels = data->format.info.raw.channels;
        n_samples = buf->datas[0].chunk->size / sizeof(float);

        /* move cursor up */
        if (data->move)
                fprintf(stdout, "%c[%dA", 0x1b, n_channels + 1);
        fprintf(stdout, "captured %d samples%s\n", n_samples / n_channels,
                        data->recording ? "  [REC]" : "");
        for (c = 0; c < data->format.info.raw.channels; c++) {
                max = 0.0f;
                for (n = c; n < n_samples; n += n_channels)
                        max = fmaxf(max, fabsf(samples[n]));

                peak = (uint32_t)SPA_CLAMPF(max * 30, 0.f, 39.f);

                fprintf(stdout, "channel %d: |%*s%*s| peak:%f\n",
                                c, peak+1, "*", 40 - peak, "", max);
        }
        data->move = true;
        fflush(stdout);

        /* write samples to the wav file if we're recording */
        if (data->recording && data->wav_file != NULL && n_channels > 0) {
                int16_t *pcm = alloca(n_samples * sizeof(int16_t));

                for (n = 0; n < n_samples; n++) {
                        float s = SPA_CLAMPF(samples[n], -1.0f, 1.0f);
                        pcm[n] = (int16_t)(s * 32767.0f);
                }

                fwrite(pcm, sizeof(int16_t), n_samples, data->wav_file);
                data->samples_written += n_samples / n_channels;
        }

        pw_stream_queue_buffer(data->stream, b);
}

/* Be notified when the stream param changes. We're only looking at the
 * format changes.
 */
static void
on_stream_param_changed(void *_data, uint32_t id, const struct spa_pod *param)
{
        struct data *data = _data;

        /* NULL means to clear the format */
        if (param == NULL || id != SPA_PARAM_Format)
                return;

        if (spa_format_parse(param, &data->format.media_type, &data->format.media_subtype) < 0)
                return;

        /* only accept raw audio */
        if (data->format.media_type != SPA_MEDIA_TYPE_audio ||
            data->format.media_subtype != SPA_MEDIA_SUBTYPE_raw)
                return;

        /* call a helper function to parse the format for us. */
        spa_format_audio_raw_parse(param, &data->format.info.raw);

        fprintf(stdout, "capturing rate:%d channels:%d\n",
                        data->format.info.raw.rate, data->format.info.raw.channels);
        fprintf(stdout, "press 'r' to start/stop recording, 'q' to quit\n");
}

static const struct pw_stream_events stream_events = {
        PW_VERSION_STREAM_EVENTS,
        .param_changed = on_stream_param_changed,
        .process = on_process,
};

static void do_quit(void *userdata, int signal_number)
{
        struct data *data = userdata;
        pw_main_loop_quit(data->loop);
}

int main(int argc, char *argv[])
{
        struct data data = { 0, };
        const struct spa_pod *params[1];
        uint32_t n_params = 0;
        uint8_t buffer[1024];
        struct pw_properties *props;
        struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));
        int res;

        pw_init(&argc, &argv);

        /* make a main loop. If you already have another main loop, you can add
         * the fd of this pipewire mainloop to it. */
        data.loop = pw_main_loop_new(NULL);

        pw_loop_add_signal(pw_main_loop_get_loop(data.loop), SIGINT, do_quit, &data);
        pw_loop_add_signal(pw_main_loop_get_loop(data.loop), SIGTERM, do_quit, &data);

        /* put the terminal into raw mode so we can read single key presses
         * without waiting for Enter, and register stdin with the loop. */
        if ((res = enable_raw_terminal(&data)) < 0) {
                fprintf(stderr, "warning: couldn't set raw terminal mode: %s\n",
                                spa_strerror(res));
        } else {
                data.stdin_source = pw_loop_add_io(pw_main_loop_get_loop(data.loop),
                                STDIN_FILENO, SPA_IO_IN, false, on_input, &data);
        }

        /* Create a simple stream, the simple stream manages the core and remote
         * objects for you if you don't need to deal with them.
         *
         * If you plan to autoconnect your stream, you need to provide at least
         * media, category and role properties.
         *
         * Pass your events and a user_data pointer as the last arguments. This
         * will inform you about the stream state. The most important event
         * you need to listen to is the process event where you need to produce
         * the data.
         */
        props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio",
                        PW_KEY_MEDIA_CATEGORY, "Capture",
                        PW_KEY_MEDIA_ROLE, "Music",
                        NULL);
        if (argc > 1)
                /* Set stream target if given on command line */
                pw_properties_set(props, PW_KEY_TARGET_OBJECT, argv[1]);

        /* uncomment if you want to capture from the sink monitor ports */
        /* pw_properties_set(props, PW_KEY_STREAM_CAPTURE_SINK, "true"); */

        data.stream = pw_stream_new_simple(
                        pw_main_loop_get_loop(data.loop),
                        "audio-capture",
                        props,
                        &stream_events,
                        &data);

        /* Make one parameter with the supported formats. The SPA_PARAM_EnumFormat
         * id means that this is a format enumeration (of 1 value).
         * We leave the channels and rate empty to accept the native graph
         * rate and channels. */
        params[n_params++] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat,
                        &SPA_AUDIO_INFO_RAW_INIT(
                                .format = SPA_AUDIO_FORMAT_F32));

        /* Now connect this stream. We ask that our process function is
         * called in a realtime thread. */
        pw_stream_connect(data.stream,
                          PW_DIRECTION_INPUT,
                          PW_ID_ANY,
                          PW_STREAM_FLAG_AUTOCONNECT |
                          PW_STREAM_FLAG_MAP_BUFFERS |
                          PW_STREAM_FLAG_RT_PROCESS,
                          params, n_params);

        /* and wait while we let things run */
        pw_main_loop_run(data.loop);

        /* make sure we don't leave a half-written wav file behind */
        if (data.recording)
                stop_recording(&data);

        if (data.stdin_source)
                pw_loop_destroy_source(pw_main_loop_get_loop(data.loop), data.stdin_source);
        restore_terminal(&data);

        pw_stream_destroy(data.stream);
        pw_main_loop_destroy(data.loop);
        pw_deinit();

        return 0;
}
