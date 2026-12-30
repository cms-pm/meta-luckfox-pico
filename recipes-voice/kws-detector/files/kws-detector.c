// kws-detector: live keyword spotting for the Luckfox Pico Pro Max's header microphone. SPDX-License-Identifier: MIT
//
// Audio in: the capture device itself (--alsa DEVICE, built with ALSA=1: S32_LE stereo at 16 kHz, the I2S mic on
// channel 0, 24 bits left-aligned; overruns are counted and logged), raw S32_LE stereo at 16 kHz on stdin (arecord
// -t raw), or a WAV file (--wav, S16/S32, mono/stereo, 16 kHz). Channel 0 -> 80 Hz 2nd-order Butterworth high-pass -> a 1 s window
// every --hop ms, rounded to 16 bits as the model's training clips were -> log-mel 49 x 40 (window.f32, melfb.f32: the
// training front end's own tables) -> the model (backend "rknn": the NPU via librknnmrt; backend "ref": the same
// network in float C, for machines without the NPU) -> softmax, mean over the last --smooth windows -> an event when
// a keyword's smoothed probability reaches --p-on, then held off for --hold ms and until it falls below p_on / 2.
// Events: one line on stdout (the journal under systemd) and one JSON line to every client of --socket (and --events
// file, for tests). The rule and its defaults were chosen by simulating it on a recorded scripted reading.
//
// Usage: kws-detector --frontend DIR --backend rknn|ref --model FILE [--alsa DEV | --wav FILE | (stdin)] [--socket PATH]
//                     [--events FILE] [--hop MS] [--smooth N] [--p-on P] [--hold MS] [--stats]
#define _GNU_SOURCE   // accept4
#ifdef HAVE_ALSA
#include <alsa/asoundlib.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#ifdef HAVE_RKNN
#include <rknn/rknn_api.h>
#endif

#define SR 16000
#define NS 16000
#define WIN 480
#define FHOP 320
#define NFFT 512
#define NBIN (NFFT / 2 + 1)
#define FRAMES 49
#define MELS 40
#define NCLS 12
#define MAXSMOOTH 32
#define MAXCLIENTS 8

static const char *LABELS[NCLS] = {"_silence_", "_unknown_", "yes", "no", "up", "down", "left", "right", "on", "off", "stop", "go"};
static volatile sig_atomic_t stop_flag;

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void *slurp(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *b = malloc(n ? n : 1);
    if (b && fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (size) *size = n;
    return b;
}

// ---------------------------------------------------------------- front end (as kws_common.py)
static float tw_re[NFFT / 2], tw_im[NFFT / 2], window_tab[WIN], *melfb;

static void fft(float *re, float *im)
{
    for (int i = 1, j = 0; i < NFFT; i++) {
        int bit = NFFT >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= NFFT; len <<= 1) {
        int step = NFFT / len;
        for (int i = 0; i < NFFT; i += len)
            for (int k = 0; k < len / 2; k++) {
                float wr = tw_re[k * step], wi = tw_im[k * step];
                float *ar = &re[i + k], *ai = &im[i + k], *br = &re[i + k + len / 2], *bi = &im[i + k + len / 2];
                float xr = *br * wr - *bi * wi, xi = *br * wi + *bi * wr;
                *br = *ar - xr; *bi = *ai - xi;
                *ar += xr; *ai += xi;
            }
    }
}

static void logmel(const float *audio, float *feat)
{
    float re[NFFT], im[NFFT], pw[NBIN];
    for (int f = 0; f < FRAMES; f++) {
        for (int i = 0; i < NFFT; i++) {
            re[i] = i < WIN ? audio[f * FHOP + i] * window_tab[i] : 0.0f;
            im[i] = 0.0f;
        }
        fft(re, im);
        for (int k = 0; k < NBIN; k++) pw[k] = re[k] * re[k] + im[k] * im[k];
        for (int m = 0; m < MELS; m++) {
            float s = 0.0f;
            const float *row = melfb + m * NBIN;
            for (int k = 0; k < NBIN; k++) s += row[k] * pw[k];
            feat[f * MELS + m] = logf(s + 1e-6f);
        }
    }
}

typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } biquad;

static void hp_init(biquad *h, double fc)
{
    double w0 = 2 * M_PI * fc / SR, al = sin(w0) / (2 * M_SQRT1_2), c = cos(w0), a0 = 1 + al;
    memset(h, 0, sizeof *h);
    h->b0 = (1 + c) / 2 / a0; h->b1 = -(1 + c) / a0; h->b2 = (1 + c) / 2 / a0;
    h->a1 = -2 * c / a0; h->a2 = (1 - al) / a0;
}

static float hp_step(biquad *h, float x)
{
    double y = h->b0 * x + h->b1 * h->x1 + h->b2 * h->x2 - h->a1 * h->y1 - h->a2 * h->y2;
    h->x2 = h->x1; h->x1 = x; h->y2 = h->y1; h->y1 = y;
    return (float)y;
}

// ---------------------------------------------------------------- backend "ref": the DS-CNN in float (BN folded)
typedef struct { float mu, sigma, *w0, *b0, *dw[4], *dwb[4], *pw[4], *pwb[4], *fcw, *fcb; float *blob; } ref_net;
#define C 64
#define H1 25   // (49 + 2*5 - 10) / 2 + 1
#define W1 20   // (40 + 2*1 - 4) / 2 + 1

static int ref_load(ref_net *n, const char *path)
{
    long size;
    uint8_t *b = slurp(path, &size);
    if (!b || size < 12 || memcmp(b, "KWSREF1", 8)) { free(b); return -1; }
    uint32_t nf = b[8] | b[9] << 8 | b[10] << 16 | (uint32_t)b[11] << 24;
    const long want = 2 + C * 40 + C + 4 * (C * 9 + C + C * C + C) + NCLS * C + NCLS;
    if (nf != want || size != 12 + 4 * (long)nf) { free(b); return -1; }
    float *f = malloc(4 * (size_t)nf);
    memcpy(f, b + 12, 4 * (size_t)nf);   // little-endian host (ARM, x86)
    free(b);
    n->blob = f;
    n->mu = *f++; n->sigma = *f++;
    n->w0 = f; f += C * 40; n->b0 = f; f += C;
    for (int k = 0; k < 4; k++) { n->dw[k] = f; f += C * 9; n->dwb[k] = f; f += C; n->pw[k] = f; f += C * C; n->pwb[k] = f; f += C; }
    n->fcw = f; f += NCLS * C; n->fcb = f;
    return 0;
}

static void ref_run(const ref_net *n, const float *feat, float *logits)
{
    static float a[C][H1][W1], t[C][H1][W1];
    for (int o = 0; o < C; o++)                                  // conv 10x4, stride 2, pad (5, 1), ReLU
        for (int y = 0; y < H1; y++)
            for (int x = 0; x < W1; x++) {
                float s = n->b0[o];
                for (int i = 0; i < 10; i++) {
                    int r = 2 * y - 5 + i;
                    if (r < 0 || r >= FRAMES) continue;
                    for (int j = 0; j < 4; j++) {
                        int c = 2 * x - 1 + j;
                        if (c < 0 || c >= MELS) continue;
                        s += n->w0[(o * 10 + i) * 4 + j] * ((feat[r * MELS + c] - n->mu) / n->sigma);
                    }
                }
                a[o][y][x] = s > 0 ? s : 0;
            }
    for (int k = 0; k < 4; k++) {
        for (int o = 0; o < C; o++)                              // depthwise 3x3, pad 1, ReLU
            for (int y = 0; y < H1; y++)
                for (int x = 0; x < W1; x++) {
                    float s = n->dwb[k][o];
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 3; j++) {
                            int r = y - 1 + i, c = x - 1 + j;
                            if (r >= 0 && r < H1 && c >= 0 && c < W1) s += n->dw[k][o * 9 + i * 3 + j] * a[o][r][c];
                        }
                    t[o][y][x] = s > 0 ? s : 0;
                }
        for (int o = 0; o < C; o++)                              // pointwise 1x1, ReLU
            for (int y = 0; y < H1; y++)
                for (int x = 0; x < W1; x++) {
                    float s = n->pwb[k][o];
                    for (int c = 0; c < C; c++) s += n->pw[k][o * C + c] * t[c][y][x];
                    a[o][y][x] = s > 0 ? s : 0;
                }
    }
    float pool[C];
    for (int c = 0; c < C; c++) {
        double s = 0;
        for (int y = 0; y < H1; y++) for (int x = 0; x < W1; x++) s += a[c][y][x];
        pool[c] = (float)(s / (H1 * W1));
    }
    for (int k = 0; k < NCLS; k++) {
        float s = n->fcb[k];
        for (int c = 0; c < C; c++) s += n->fcw[k * C + c] * pool[c];
        logits[k] = s;
    }
}

// ---------------------------------------------------------------- backend "rknn": the NPU
#ifdef HAVE_RKNN
typedef struct { rknn_context ctx; rknn_tensor_attr in, out; rknn_tensor_mem *in_mem, *out_mem; } npu;

static int npu_load(npu *p, const char *path)
{
    long size;
    void *m = slurp(path, &size);
    memset(p, 0, sizeof *p);
    if (!m || rknn_init(&p->ctx, m, size, 0, NULL) < 0) { free(m); return -1; }
    free(m);
    rknn_sdk_version ver;
    rknn_query(p->ctx, RKNN_QUERY_SDK_VERSION, &ver, sizeof ver);
    fprintf(stderr, "kws-detector: rknn api %s, driver %s\n", ver.api_version, ver.drv_version);
    p->in.index = 0; p->out.index = 0;
    rknn_query(p->ctx, RKNN_QUERY_NATIVE_INPUT_ATTR, &p->in, sizeof p->in);
    rknn_query(p->ctx, RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR, &p->out, sizeof p->out);
    if (p->in.type != RKNN_TENSOR_INT8 || p->in.n_elems != FRAMES * MELS || p->in.size_with_stride != FRAMES * MELS ||
        p->out.type != RKNN_TENSOR_INT8 || p->out.n_elems < NCLS) return -1;
    p->in_mem = rknn_create_mem(p->ctx, p->in.size_with_stride);
    p->out_mem = rknn_create_mem(p->ctx, p->out.size_with_stride);
    if (!p->in_mem || !p->out_mem || rknn_set_io_mem(p->ctx, p->in_mem, &p->in) < 0 ||
        rknn_set_io_mem(p->ctx, p->out_mem, &p->out) < 0) return -1;
    return 0;
}

// Release what npu_load took. A process that exits without this leaves the driver to clean up as the fds close,
// which oopses an unpatched rknpu (dma_buf_release BUG; this layer's rknpu patch 0002); do it on every exit.
static void npu_free(npu *p)
{
    if (p->in_mem) rknn_destroy_mem(p->ctx, p->in_mem);
    if (p->out_mem) rknn_destroy_mem(p->ctx, p->out_mem);
    if (p->ctx) rknn_destroy(p->ctx);
    memset(p, 0, sizeof *p);
}

static int npu_run(npu *p, const float *feat, float *logits)
{
    int8_t *q = p->in_mem->virt_addr;
    for (int i = 0; i < FRAMES * MELS; i++) {
        long v = lroundf(feat[i] / p->in.scale) + p->in.zp;
        q[i] = v < -128 ? -128 : v > 127 ? 127 : (int8_t)v;
    }
    if (rknn_run(p->ctx, NULL) < 0) return -1;
    const int8_t *o = p->out_mem->virt_addr;
    for (int k = 0; k < NCLS; k++) logits[k] = (o[k] - p->out.zp) * p->out.scale;
    return 0;
}
#endif

// ---------------------------------------------------------------- audio sources
typedef struct {
    FILE *f;
    int ch, bits;
    long left;      // frames left in a WAV data chunk, -1 = stream
#ifdef HAVE_ALSA
    snd_pcm_t *pcm; // the capture device (--alsa), or NULL
    long xruns;     // capture overruns: audio the detector didn't read in time
#endif
} source;

#ifdef HAVE_ALSA
// The capture device, as arecord opened it before (S32_LE, 2 channels, 16 kHz) with a 100 ms buffer: one process (the
// detector, memory locked), no pipe between capture and detection.
static int alsa_open(source *s, const char *dev)
{
    int e = snd_pcm_open(&s->pcm, dev, SND_PCM_STREAM_CAPTURE, 0);
    if (e < 0 || (e = snd_pcm_set_params(s->pcm, SND_PCM_FORMAT_S32_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, SR, 0,
                                         100000)) < 0) {
        fprintf(stderr, "kws-detector: %s: %s\n", dev, snd_strerror(e));
        return -1;
    }
    s->ch = 2; s->bits = 32; s->left = -1;
    return 0;
}

// Up to want frames into buf; 0 when a stop signal interrupts the read or the device is gone.
static long alsa_read(source *s, uint8_t *buf, long want)
{
    for (;;) {
        snd_pcm_sframes_t r = snd_pcm_readi(s->pcm, buf, want);
        if (r > 0) return r;
        if (r == -EINTR || stop_flag) return 0;
        if (r == -EPIPE) {   // overrun: count it, say so (the first, then every 100th), carry on
            if (s->xruns++ % 100 == 0) fprintf(stderr, "kws-detector: capture overrun (%ld so far)\n", s->xruns);
        }
        if (snd_pcm_recover(s->pcm, (int)r, 1) < 0) {
            fprintf(stderr, "kws-detector: capture failed: %s\n", snd_strerror((int)r));
            return 0;
        }
    }
}
#endif

static int wav_open(source *s, const char *path)
{
    uint8_t h[12], c[8];
    s->f = fopen(path, "rb");
    if (!s->f || fread(h, 1, 12, s->f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return -1;
    while (fread(c, 1, 8, s->f) == 8) {
        uint32_t len = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
        if (!memcmp(c, "fmt ", 4)) {
            uint8_t fm[16];
            if (len < 16 || fread(fm, 1, 16, s->f) != 16) return -1;
            s->ch = fm[2] | fm[3] << 8;
            s->bits = fm[14] | fm[15] << 8;
            uint32_t rate = fm[4] | fm[5] << 8 | fm[6] << 16 | (uint32_t)fm[7] << 24;
            if (rate != SR || (s->bits != 16 && s->bits != 32) || s->ch < 1) return -1;
            fseek(s->f, len - 16 + (len & 1), SEEK_CUR);
        } else if (!memcmp(c, "data", 4)) {
            s->left = len / (s->bits / 8 * s->ch);
            return 0;
        } else fseek(s->f, len + (len & 1), SEEK_CUR);
    }
    return -1;
}

// Reads up to n frames of channel 0 as float in -1..1; returns frames read (0 at the end).
static long src_read(source *s, float *out, long n)
{
    int bps = s->bits / 8, fb = bps * s->ch;
    uint8_t buf[4096 * 8];
    long got = 0;
    while (got < n) {
        long want = n - got;
        if (want > (long)(sizeof buf / fb)) want = sizeof buf / fb;
        if (s->left >= 0 && want > s->left) want = s->left;
        if (want <= 0) break;
        size_t r;
#ifdef HAVE_ALSA
        if (s->pcm) {
            long a = alsa_read(s, buf, want);
            if (a <= 0) break;
            r = (size_t)a;
        } else
#endif
        {
            r = fread(buf, fb, want, s->f);
            if (r == 0) { clearerr(s->f); break; }   // EOF, or a stop signal interrupted the read
        }
        for (size_t i = 0; i < r; i++) {
            const uint8_t *p = buf + i * fb;
            out[got + i] = s->bits == 32 ? (float)((int32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24) >> 8) / 8388608.0f
                                         : (float)(int16_t)(p[0] | p[1] << 8) / 32768.0f;
        }
        got += r;
        if (s->left >= 0) s->left -= r;
    }
    return got;
}

// ---------------------------------------------------------------- event outputs
static int listen_fd = -1, clients[MAXCLIENTS], nclients;

static int sock_open(const char *path)
{
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof a.sun_path) return -1;
    strcpy(a.sun_path, path);
    unlink(path);
    listen_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listen_fd < 0 || bind(listen_fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(listen_fd, 4) < 0) return -1;
    chmod(path, 0660);   // the detector's group: add a client's user to it
    return 0;
}

static void sock_accept(void)
{
    int c;
    while (listen_fd >= 0 && (c = accept4(listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC)) >= 0) {
        if (nclients < MAXCLIENTS) clients[nclients++] = c;
        else close(c);
    }
}

static void sock_send(const char *line)
{
    for (int i = 0; i < nclients;) {
        size_t len = strlen(line);
        ssize_t n = send(clients[i], line, len, MSG_NOSIGNAL);
        // A client that can't take the whole line now (n short, or EAGAIN) would see a broken JSON line next time:
        // drop it, like one that has gone away.
        if (n != (ssize_t)len) {
            close(clients[i]);
            clients[i] = clients[--nclients];
        } else i++;
    }
}

// ---------------------------------------------------------------- main loop
static void on_signal(int s) { (void)s; stop_flag = 1; }

int main(int argc, char **argv)
{
    const char *frontend = NULL, *backend = "ref", *model = NULL, *wav = NULL, *sockp = NULL, *evp = NULL, *alsa = NULL;
    int hop_ms = 125, smooth = 6, stats = 0;
    double p_on = 0.5, hold_ms = 1000;
    static const struct option opts[] = {
        {"frontend", 1, 0, 'f'}, {"backend", 1, 0, 'b'}, {"model", 1, 0, 'm'}, {"wav", 1, 0, 'w'}, {"socket", 1, 0, 's'},
        {"events", 1, 0, 'e'}, {"hop", 1, 0, 'H'}, {"smooth", 1, 0, 'M'}, {"p-on", 1, 0, 'p'}, {"hold", 1, 0, 'h'},
        {"stats", 0, 0, 'S'}, {"alsa", 1, 0, 'a'}, {0, 0, 0, 0}};
    for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
        switch (o) {
        case 'f': frontend = optarg; break;
        case 'b': backend = optarg; break;
        case 'm': model = optarg; break;
        case 'w': wav = optarg; break;
        case 's': sockp = optarg; break;
        case 'e': evp = optarg; break;
        case 'H': hop_ms = atoi(optarg); break;
        case 'M': smooth = atoi(optarg); break;
        case 'p': p_on = atof(optarg); break;
        case 'h': hold_ms = atof(optarg); break;
        case 'S': stats = 1; break;
        case 'a': alsa = optarg; break;
        default: return 2;
        }
    }
    if (!frontend || !model || hop_ms < 10 || hop_ms > 1000 || smooth < 1 || smooth > MAXSMOOTH) {
        fprintf(stderr, "usage: kws-detector --frontend DIR --backend rknn|ref --model FILE [--wav FILE] [--socket PATH] "
                        "[--events FILE] [--hop MS] [--smooth N] [--p-on P] [--hold MS] [--stats] [--alsa DEV]\n");
        return 2;
    }
    char path[512];
    long ws, fs;
    snprintf(path, sizeof path, "%s/window.f32", frontend);
    float *w = slurp(path, &ws);
    snprintf(path, sizeof path, "%s/melfb.f32", frontend);
    melfb = slurp(path, &fs);
    if (!w || ws != WIN * 4 || !melfb || fs != MELS * NBIN * 4) { fprintf(stderr, "kws-detector: bad front-end tables in %s\n", frontend); return 1; }
    memcpy(window_tab, w, sizeof window_tab);
    free(w);
    for (int k = 0; k < NFFT / 2; k++) { tw_re[k] = cosf(-2 * M_PI * k / NFFT); tw_im[k] = sinf(-2 * M_PI * k / NFFT); }

    ref_net ref = {0};
#ifdef HAVE_RKNN
    npu np;
#endif
    int use_npu = !strcmp(backend, "rknn");
    if (use_npu) {
#ifdef HAVE_RKNN
        if (npu_load(&np, model) < 0) { fprintf(stderr, "kws-detector: cannot load %s on the NPU\n", model); return 1; }
#else
        fprintf(stderr, "kws-detector: built without the rknn backend\n");
        return 1;
#endif
    } else if (strcmp(backend, "ref") || ref_load(&ref, model) < 0) {
        fprintf(stderr, "kws-detector: cannot load reference model %s\n", model);
        return 1;
    }

    source src = {.f = stdin, .ch = 2, .bits = 32, .left = -1};
    if (wav && wav_open(&src, wav) < 0) { fprintf(stderr, "kws-detector: cannot read %s (16 kHz, 16/32-bit WAV)\n", wav); return 1; }
    if (alsa) {
#ifdef HAVE_ALSA
        if (wav || alsa_open(&src, alsa) < 0) return 1;
#else
        fprintf(stderr, "kws-detector: built without ALSA (--alsa)\n");
        return 1;
#endif
    }
    if (sockp && sock_open(sockp) < 0) { fprintf(stderr, "kws-detector: cannot listen on %s: %s\n", sockp, strerror(errno)); return 1; }
    FILE *evf = evp ? fopen(evp, "w") : NULL;
    // No SA_RESTART: a stop signal must interrupt the blocking read on the capture pipe, or the loop never sees
    // stop_flag and systemd has to SIGKILL it mid-NPU-run (the stop times out).
    struct sigaction sa = {.sa_handler = on_signal};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);
    // Lock the detector's memory (the model, the tables, the static buffers and the stack) so that a page fault, or
    // the kernel moving one of its pages, never stalls a window. Best effort: without CAP_IPC_LOCK or a large enough
    // RLIMIT_MEMLOCK it still runs, and says so.
    if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
        fprintf(stderr, "kws-detector: mlockall: %s (running unlocked)\n", strerror(errno));
    fprintf(stderr, "kws-detector: backend %s, hop %d ms, smooth %d, p_on %.2f, hold %.0f ms\n", backend, hop_ms, smooth, p_on, hold_ms);

    const int hop = hop_ms * SR / 1000;
    static float ring[NS], clip[NS], feat[FRAMES * MELS], probs[MAXSMOOTH][NCLS];
    float chunk[SR];
    biquad hp;
    hp_init(&hp, 80.0);
    long filled = 0, total = 0, windows = 0, events = 0;
    int armed[NCLS], np_idx = 0, have = 0;
    double last[NCLS], t_feat = 0, t_model = 0;
    for (int k = 0; k < NCLS; k++) { armed[k] = 1; last[k] = -1e9; }
    while (!stop_flag) {
        long need = filled < NS ? NS - filled : hop;
        long got = src_read(&src, chunk, need);
        if (got <= 0) break;
        for (long i = 0; i < got; i++) chunk[i] = hp_step(&hp, chunk[i]);
        if (filled + got <= NS) { memcpy(ring + filled, chunk, got * sizeof *chunk); filled += got; }
        else { memmove(ring, ring + got, (NS - got) * sizeof *ring); memcpy(ring + NS - got, chunk, got * sizeof *chunk); }
        total += got;
        if (filled < NS || got < need) continue;
        for (int i = 0; i < NS; i++) {
            long v = lroundf(ring[i] * 32767.0f);
            clip[i] = (v < -32768 ? -32768 : v > 32767 ? 32767 : v) / 32768.0f;
        }
        double a = now_ms();
        logmel(clip, feat);
        double b = now_ms();
        float lg[NCLS];
        int rc = 0;
#ifdef HAVE_RKNN
        if (use_npu) rc = npu_run(&np, feat, lg);
        else
#endif
            ref_run(&ref, feat, lg);
        if (rc < 0) { fprintf(stderr, "kws-detector: NPU run failed\n"); break; }
        t_feat += b - a;
        t_model += now_ms() - b;
        windows++;
        float mx = lg[0], sum = 0;
        for (int k = 1; k < NCLS; k++) if (lg[k] > mx) mx = lg[k];
        for (int k = 0; k < NCLS; k++) sum += (probs[np_idx][k] = expf(lg[k] - mx));
        for (int k = 0; k < NCLS; k++) probs[np_idx][k] /= sum;
        np_idx = (np_idx + 1) % smooth;
        if (have < smooth) have++;
        float sm[NCLS] = {0};
        for (int j = 0; j < have; j++) for (int k = 0; k < NCLS; k++) sm[k] += probs[j][k] / have;
        int c = 0;
        for (int k = 1; k < NCLS; k++) if (sm[k] > sm[c]) c = k;
        for (int k = 2; k < NCLS; k++) if (sm[k] < p_on / 2) armed[k] = 1;
        double t = (double)(total - NS / 2) / SR;          // centre of this window, s from the start of the audio
        if (c >= 2 && sm[c] >= p_on && armed[c] && t - last[c] >= hold_ms / 1000) {
            double t0 = t - (have - 1) * (double)hop / SR;  // centre of the oldest window in the mean
            char line[256];
            snprintf(line, sizeof line, "{\"word\":\"%s\",\"p\":%.3f,\"t\":%.3f,\"unix\":%ld}\n", LABELS[c], sm[c], t0, (long)time(NULL));
            printf("kws: %s p=%.3f t=%.3f\n", LABELS[c], sm[c], t0);
            sock_accept();
            sock_send(line);
            if (evf) { fputs(line, evf); fflush(evf); }
            armed[c] = 0;
            last[c] = t;
            events++;
        } else if (windows % 8 == 0) sock_accept();
    }
    if (evf) fclose(evf);
    if (stats || wav || stop_flag)
        fprintf(stderr, "kws-detector: %.1f s of audio, %ld windows, %ld events; mean features %.3f ms, mean model %.3f ms\n",
                (double)total / SR, windows, events, windows ? t_feat / windows : 0, windows ? t_model / windows : 0);
#ifdef HAVE_ALSA
    if (src.pcm) {
        fprintf(stderr, "kws-detector: %ld capture overruns\n", src.xruns);
        snd_pcm_close(src.pcm);
    }
#endif
    if (sockp) unlink(sockp);
#ifdef HAVE_RKNN
    if (use_npu) npu_free(&np);
#endif
    // A live source that ended without a stop signal is a fault (the device went away): say so in the exit status.
    return (alsa && !stop_flag) ? 1 : 0;
}
