/* SPDX-License-Identifier: MPL-2.0 */
/* The looper (src/looper.c) natively, its engine's thread here and its file thread its own: a recording block-exact at
 * the bar (its first frame the bar line's, its length whole bars of beats, its WAV the same frames), the loop playing
 * at once from the bar it ended on, a launch at the bar (and Instant, in phase), a stop, the tempo repitching it, the
 * mix path (the loop's level, pan, mute and sends, the lane's level, the Loops strip, the volume knob's master), a copy
 * and an emptied slot brought back from memory (Undo), Open and back-to-back recordings, the transport stopped during
 * one (whole bars kept), a cancel, the memory's cap, Warp Off, the clean-up, and no allocation on the engine's thread.
 * Ends with ALL LOOPER TESTS PASSED.
 *   tests/looper_test.sh */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "../src/looper.h"
#include "../src/wav.h"

pthread_t la_engine;
int la_engine_set;
long la_engine_allocs;

static int checks, fails;
#define CHECK(c)                                                                                                    \
    do {                                                                                                            \
        checks++;                                                                                                   \
        if (!(c)) {                                                                                                 \
            fails++;                                                                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);                                  \
        }                                                                                                           \
    } while (0)
#define CHECKF(c, ...)                                                                                              \
    do {                                                                                                            \
        CHECK(c);                                                                                                   \
        if (!(c))                                                                                                   \
            fprintf(stderr, "  " __VA_ARGS__), fputc('\n', stderr);                                                   \
    } while (0)

#define FS 44100
#define N 128
static char PROJ[512];
static looper_t *L;
static uint64_t gf;                                     /* the song's frame (0 at Play) */
static int playing;
static double bpm = 120.0;
static float acc[2 * N], sbus[3][2 * N];
static int16_t own[2 * N], s1[2 * N];
static looper_ans_t ANS[64];
static int nans;

static int src_const;                                   /* (t_mix: a steady source) */
static int no_poll;                                     /* (t_proj: the answers left in the queue) */
static const int16_t *mon_buf;                          /* (round 2: the monitored input, each block) */
static int16_t pat(uint64_t f) { return (int16_t)((int)(f % 16000u) + 100); }   /* (the source: a frame's own value) */
static double bpf(void) { return bpm / 60.0 / FS; }
static void blk(void)                                   /* one engine block */
{
    looper_clock_t c;
    looper_src_t src;
    looper_ans_t a;
    int i;
    c.playing = playing, c.bpf = bpf(), c.beat0 = playing ? (double)gf * bpf() : 0.0;
    for (i = 0; i < N; i++)
        s1[2 * i] = src_const ? 8000 : pat(gf + (uint64_t)i), s1[2 * i + 1] = (int16_t)(src_const ? -8000 : -pat(gf + (uint64_t)i));
    memset(acc, 0, sizeof acc), memset(sbus, 0, sizeof sbus);
    memset(&src, 0, sizeof src);
    src.slot[0] = s1;
    {
        float *sends[3] = { sbus[0], sbus[1], sbus[2] };
        if (mon_buf)
            looper_monitor(L, mon_buf);
        looper_render_bus(L, &c, acc, sends, own, N);
    }
    looper_record(L, &src, own, N);
    while (!no_poll && looper_poll(L, &a))
        if (nans < 64)
            ANS[nans++] = a;
    if (playing)
        gf += N;
}
/* a block's own output at its frame i: L */
static void run_blocks(int n)
{
    while (n-- > 0)
        blk();
}
static const looper_ans_t *wait_ans(int kind, int slot)  /* (the file thread's answer: blocks run meanwhile) */
{
    int t, i;
    for (t = 0; t < 4000; t++) {
        for (i = 0; i < nans; i++)
            if (ANS[i].kind == kind && ANS[i].slot == slot)
                return &ANS[i];
        blk();
        if (t % 50 == 49)
            usleep(1000);
    }
    return NULL;
}
static void ans_clear(void) { nans = 0; }
static void play_from_start(void) { gf = 0, playing = 1; }
static uint64_t bar_frame(int beat) { return (uint64_t)ceil(beat / bpf() - 1e-6); }   /* (the line's frame) */

/* ---- 1. a recording block-exact at the bar, its file, the loop at once from the bar it ended on */
static void t_record(void)
{
    const looper_ans_t *a;
    looper_status_t st;
    char path[1024];
    uint32_t frames = 0, i, bad = 0;
    const char *why;
    int16_t *w;
    play_from_start();
    run_blocks(100);                                    /* (inside the first bar) */
    looper_rec(L, 0, 1, LOOPER_SRC_TRACK1, 0, 10);
    blk();
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 0 && st.rec[0].state == LOOPER_RS_ARMED);
    while (gf < bar_frame(4) + N)
        blk();
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 0 && st.rec[0].state == LOOPER_RS_RECORDING && st.rec[0].bar == 1 && st.rec[0].bars == 1);
    while (gf < bar_frame(8))
        blk();
    blk();                                              /* (the block with the line at beat 8) */
    looper_status(L, &st);
    CHECK(st.rec[0].slot == -1 && st.lane[0].play == 0);   /* (it plays at once) */
    {                                                   /* the loop from the bar it ended on: the recording's frames */
        uint64_t f;
        int diff = 0, n = 0;
        while (gf < bar_frame(8) + 2000) {
            const uint64_t f0 = gf;
            blk();
            for (i = 0; i < N; i++) {
                f = f0 + i;
                if (f >= bar_frame(8) + 200 && f < bar_frame(8) + 1800) {
                    const int want = pat(bar_frame(4) + (f - bar_frame(8)));
                    const int d = abs(own[2 * i] - want);
                    diff = d > diff ? d : diff, n++;
                }
            }
        }
        CHECKF(n > 1000 && diff <= 2, "n %d diff %d", n, diff);
    }
    a = wait_ans(LOOPER_A_RECORDED, 0);
    CHECKF(a && a->status == LOOPER_OK && a->bars == 1 && a->frames == (uint32_t)(bar_frame(8) - bar_frame(4)) &&
           !strcmp(a->path, "@/Loops/1-1 120bpm 1b.wav") && a->bpm10 == 1200 && a->npk == LOOPER_PEAKS,
           "status %d bars %d frames %u path %s bpm10 %d", a ? a->status : -1, a ? a->bars : -1, a ? a->frames : 0,
           a ? a->path : "", a ? a->bpm10 : 0);
    looper_resolve(L, "@/Loops/1-1 120bpm 1b.wav", path, sizeof path);
    w = wav_read(path, &frames, &why);
    CHECK(w && frames == (uint32_t)(bar_frame(8) - bar_frame(4)));
    for (i = 0; w && i < frames; i++)                   /* (frame for frame the source from the bar line) */
        bad += w[2 * i] != pat(bar_frame(4) + i) || w[2 * i + 1] != -pat(bar_frame(4) + i);
    CHECKF(w && !bad, "%u frames differ", bad);
    free(w);
}

/* ---- 2. a launch at the bar, Instant in phase, a stop at the bar, the tempo */
static void t_launch(void)
{
    looper_status_t st;
    const looper_ans_t *a;
    uint64_t f, first = 0;
    int i;
    ans_clear();
    looper_stop(L, 0, LOOPER_Q_INSTANT, 0);
    run_blocks(10);
    looper_copy(L, 9, 0);                               /* (lane 2: the same audio, no file read) */
    a = wait_ans(LOOPER_A_LOADED, 9);
    CHECK(a && a->status == LOOPER_OK && a->frames == (uint32_t)(bar_frame(4)));
    while ((gf * bpf()) - 4.0 * floor(gf * bpf() / 4.0) < 1.0)
        blk();                                          /* (past a bar's first beat) */
    looper_launch(L, 9, LOOPER_Q_BAR, 64);
    blk();
    looper_status(L, &st);
    CHECK(st.lane[1].next == 1 && st.lane[1].play == -1);
    {
        const double nb = 4.0 * ceil(gf * bpf() / 4.0);
        const uint64_t line = (uint64_t)ceil(nb / bpf() - 1e-6);
        while (gf < line + 4 * N) {
            const uint64_t f0 = gf;
            blk();
            for (i = 0; i < N; i++)
                if (!first && own[2 * i])
                    first = f0 + i;
        }
        CHECKF(first >= line && first <= line + 2, "first sound %llu, the bar line %llu", (unsigned long long)first,
               (unsigned long long)line);                /* (its first frame faded in from 0) */
    }
    looper_status(L, &st);
    CHECK(st.lane[1].play == 1 && st.lane[1].next == -1);
    /* the tempo doubled: its place moves twice as fast (Repitch), still on the bar */
    {
        uint16_t p0, p1;
        double d1, d2;
        run_blocks(20);
        looper_status(L, &st), p0 = st.lane[1].pos;
        run_blocks(40);
        looper_status(L, &st), p1 = st.lane[1].pos;
        d1 = (double)(uint16_t)(p1 - p0);
        {   /* (the song's position continues at the new tempo: gf rescaled so the beat stays) */
            const double beat = gf * bpf();
            bpm = 240.0;
            gf = (uint64_t)llround(beat / bpf());
        }
        run_blocks(20);
        looper_status(L, &st), p0 = st.lane[1].pos;
        run_blocks(40);
        looper_status(L, &st), p1 = st.lane[1].pos;
        d2 = (double)(uint16_t)(p1 - p0);
        CHECKF(fabs(d2 / d1 - 2.0) < 0.05, "pos moved %.0f then %.0f", d1, d2);
        {                                               /* (the cycle still starts on the bar line) */
            const double b = gf * bpf();
            const double q = fmod(b, 4.0) / 4.0;
            looper_status(L, &st);
            CHECKF(fabs(st.lane[1].pos / 65535.0 - q) < 0.05 || fabs(st.lane[1].pos / 65535.0 - q) > 0.95,
                   "pos %u, the bar's %.3f", st.lane[1].pos, q);
        }
        bpm = 120.0;
        gf = (uint64_t)llround((double)gf * 2.0);
    }
    /* a stop at the bar */
    looper_stop(L, 1, LOOPER_Q_BAR, 0);
    blk();
    looper_status(L, &st);
    CHECK(st.lane[1].next == LOOPER_SCENES);
    run_blocks((int)(bar_frame(4) / N) + 2);
    looper_status(L, &st);
    CHECK(st.lane[1].play == -1);
    run_blocks(10);
    for (i = 0, f = 0; i < 2 * N; i++)
        f += own[i] != 0;
    CHECK(f == 0);
    /* Instant: now, in phase with the bar (its place the bar's) */
    looper_launch(L, 9, LOOPER_Q_INSTANT, 0);
    blk(), blk();
    looper_status(L, &st);
    {
        const double q = fmod(gf * bpf(), 4.0) / 4.0;
        CHECKF(st.lane[1].play == 1 && fabs(st.lane[1].pos / 65535.0 - q) < 0.02, "pos %u q %.3f", st.lane[1].pos, q);
    }
}

/* ---- 3. the mix path: the loop's level, pan, mute and sends, the lane's level, the strip, the master */
static double rms(void)
{
    double s = 0;
    int i;
    for (i = 0; i < 2 * N; i++)
        s += (double)own[i] * own[i];
    return sqrt(s / (2 * N));
}
static double avg_rms(int n)
{
    double s = 0;
    int k;
    for (k = 0; k < n; k++)
        blk(), s += rms();
    return s / n;
}
static void t_mix(void)
{
    double r0, r;
    float sb = 0;
    int i;
    const int sends0[3] = { 0, 0, 0 };
    const looper_ans_t *a;
    ans_clear();
    src_const = 1;                                      /* (a steady loop in lane 2: its level is the measure) */
    looper_rec(L, 10, 1, LOOPER_SRC_TRACK1, 0, 0);
    a = wait_ans(LOOPER_A_RECORDED, 10);
    CHECK(a && a->status == LOOPER_OK);
    src_const = 0;
    run_blocks(10);
    r0 = avg_rms(30);
    CHECK(r0 > 1000);
    looper_mix(L, 50, 64, sends0);                      /* (the strip at 50: -6 dB, half) */
    r = avg_rms(30);
    CHECKF(fabs(r / r0 - 0.5) < 0.03, "strip 50: %.3f", r / r0);
    looper_mix(L, 100, 64, sends0);
    looper_master(L, 0);                                /* (the volume knob down: silent) */
    r = avg_rms(5);
    CHECK(r == 0);
    looper_master(L, 1023);
    looper_lane(L, 1, LOOPER_L_LEVEL, 50);
    r = avg_rms(30);
    CHECKF(fabs(r / r0 - 0.5) < 0.03, "lane 50: %.3f", r / r0);
    looper_lane(L, 1, LOOPER_L_LEVEL, 100);
    looper_set(L, 10, LOOPER_P_LEVEL, 50);
    r = avg_rms(30);
    CHECKF(fabs(r / r0 - 0.5) < 0.03, "loop 50: %.3f", r / r0);
    looper_set(L, 10, LOOPER_P_LEVEL, 100);
    looper_set(L, 10, LOOPER_P_MUTE, 1);
    CHECK(avg_rms(5) == 0);
    looper_set(L, 10, LOOPER_P_MUTE, 0);
    looper_set(L, 10, LOOPER_P_PAN, 0);                 /* (hard left: the right side silent) */
    blk();
    for (i = 0; i < N; i++)
        CHECK(own[2 * i + 1] == 0);
    looper_set(L, 10, LOOPER_P_PAN, 64);
    looper_set(L, 10, LOOPER_P_SEND2, 127);             /* (its own send) */
    blk();
    for (i = 0; i < 2 * N; i++)
        sb += fabsf(sbus[1][i]);
    CHECK(sb > 1000);
    for (sb = 0, i = 0; i < 2 * N; i++)
        sb += fabsf(sbus[0][i]) + fabsf(sbus[2][i]);
    CHECK(sb == 0);
    looper_set(L, 10, LOOPER_P_SEND2, 0);
    {                                                   /* (the strip's send: the whole bus) */
        const int s3[3] = { 0, 0, 127 };
        looper_mix(L, 100, 64, s3);
        blk();
        for (sb = 0, i = 0; i < 2 * N; i++)
            sb += fabsf(sbus[2][i]);
        CHECK(sb > 1000);
        looper_mix(L, 100, 64, sends0);
    }
}

/* ---- 4. an emptied slot brought back from memory (Undo), Warp Off, Open and back-to-back recordings, a cancel, the
 * transport stopped during one */
static void t_more(void)
{
    const looper_ans_t *a, *b;
    looper_status_t st;
    ans_clear();
    looper_stop(L, 1, LOOPER_Q_INSTANT, 0);
    looper_launch(L, 9, LOOPER_Q_INSTANT, 0);
    run_blocks(4);
    looper_status(L, &st);
    CHECK(st.lane[1].play == 1);
    looper_load(L, 9, NULL, 0, 0);                      /* (emptied: its voice stops at once) */
    run_blocks(4);
    looper_status(L, &st);
    CHECK(st.lane[1].play == -1);
    looper_load(L, 9, "@/Loops/1-1 120bpm 1b.wav", 1, 1200);
    a = wait_ans(LOOPER_A_LOADED, 9);
    CHECK(a && a->status == LOOPER_OK && a->bars == 1);
    /* Warp Off: its own rate (the song's tempo does not move it) */
    looper_set(L, 9, LOOPER_P_WARP, LOOPER_W_OFF);
    looper_launch(L, 9, LOOPER_Q_INSTANT, 0);
    run_blocks(3);
    looper_status(L, &st);
    CHECK(st.lane[1].play == 1);
    {
        uint16_t p0, p1;
        looper_status(L, &st), p0 = st.lane[1].pos;
        bpm = 60.0;
        run_blocks(50);
        looper_status(L, &st), p1 = st.lane[1].pos;
        CHECKF(fabs((double)(uint16_t)(p1 - p0) - 50.0 * N * 65536.0 / 88200.0) < 200, "Warp Off moved %u",
               (unsigned)(uint16_t)(p1 - p0));
        bpm = 120.0;
    }
    looper_stop(L, 1, LOOPER_Q_INSTANT, 0);
    looper_set(L, 9, LOOPER_P_WARP, LOOPER_W_REPITCH);
    /* Open, then another in lane 4 while it runs: the first ends at the bar, the second starts on that line */
    ans_clear();
    looper_rec(L, 16, 0, LOOPER_SRC_TRACK1, 0, 0);     /* (lane 3, Open) */
    run_blocks((int)(bar_frame(8) / N) + 4);
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 16 && st.rec[0].state == LOOPER_RS_RECORDING);
    looper_rec(L, 24, 1, LOOPER_SRC_TRACK1, 0, 0);     /* (lane 4, 1 bar) */
    blk();
    looper_status(L, &st);
    CHECK(st.rec[0].state == LOOPER_RS_ENDING && st.rec[1].slot == 24);
    a = wait_ans(LOOPER_A_RECORDED, 16);
    b = wait_ans(LOOPER_A_RECORDED, 24);
    CHECKF(a && a->status == LOOPER_OK && a->bars >= 2 && a->frames == (uint32_t)(a->bars * bar_frame(4)),
           "open: status %d bars %d frames %u", a ? a->status : -1, a ? a->bars : 0, a ? a->frames : 0);
    CHECKF(b && b->status == LOOPER_OK && b->bars == 1 && b->frames == (uint32_t)bar_frame(4), "next: %d %u",
           b ? b->status : -1, b ? b->frames : 0);
    if (a && b) {                                       /* (the second's first frame follows the first's last) */
        char p1[1024], p2[1024];
        uint32_t n1 = 0, n2 = 0;
        const char *why;
        int16_t *w1, *w2;
        looper_resolve(L, a->path, p1, sizeof p1), looper_resolve(L, b->path, p2, sizeof p2);
        w1 = wav_read(p1, &n1, &why), w2 = wav_read(p2, &n2, &why);
        CHECK(w1 && w2 && n1 && n2 && (uint16_t)(w2[0] - w1[2 * (n1 - 1)]) == 1);
        free(w1), free(w2);
    }
    /* a cancel: armed, nothing kept */
    ans_clear();
    looper_rec(L, 3, 0, LOOPER_SRC_TRACK1, 0, 0);
    blk();
    looper_rec_cancel(L, 3);
    run_blocks((int)(bar_frame(4) / N) + 4);
    looper_status(L, &st);
    CHECK(st.rec[0].slot == -1 && !wait_ans(LOOPER_A_RECORDED, 3));
    /* the transport stopped during one: its whole bars kept; armed while stopped, it starts with Play */
    ans_clear();
    looper_rec(L, 4, 0, LOOPER_SRC_TRACK1, 0, 0);
    run_blocks((int)(bar_frame(12) / N));
    playing = 0;
    blk();
    a = wait_ans(LOOPER_A_RECORDED, 4);
    CHECKF(a && a->status == LOOPER_OK && a->bars >= 1 && a->frames == (uint32_t)(a->bars * bar_frame(4)),
           "stopped: %d bars %d", a ? a->status : -1, a ? a->bars : 0);
    ans_clear();
    looper_rec(L, 5, 1, LOOPER_SRC_TRACK1, 0, 0);
    run_blocks(20);
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 5 && st.rec[0].state == LOOPER_RS_ARMED);
    play_from_start();
    blk();
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 5 && st.rec[0].state == LOOPER_RS_RECORDING);
    a = wait_ans(LOOPER_A_RECORDED, 5);
    CHECK(a && a->status == LOOPER_OK && a->bars == 1);
    if (a) {
        char p[1024];
        uint32_t n = 0, i, bad = 0;
        const char *why;
        int16_t *w;
        looper_resolve(L, a->path, p, sizeof p);
        w = wav_read(p, &n, &why);
        for (i = 0; w && i < n; i++)                    /* (from Play's first frame) */
            bad += w[2 * i] != pat(i);
        CHECK(w && !bad);
        free(w);
    }
}

/* ---- 5. the cap, the clean-up */
static void t_cap_clean(void)
{
    looper_cfg_t c;
    looper_t *k;
    const looper_ans_t *a;
    looper_t *was = L;
    char p[1024], q[1024];
    const char *refs[1];
    struct utimbuf old;
    struct stat st;
    memset(&c, 0, sizeof c);
    c.fs = FS, c.max_bytes = 100000, c.rec_s = 8;
    la_engine_set = 0;
    k = looper_new(&c);
    la_engine_set = 1;
    CHECK(k != NULL);
    L = k;
    looper_project(L, PROJ);
    ans_clear();
    play_from_start();
    looper_rec(L, 1, 1, LOOPER_SRC_TRACK1, 0, 0);
    a = wait_ans(LOOPER_A_RECORDED, 1);
    CHECK(a && a->status == LOOPER_TOO_LONG);
    /* the clean-up: a file nothing refers to (and old) goes, the referred one stays, a new one stays */
    looper_resolve(L, "@/Loops/1-1 120bpm 1b.wav", p, sizeof p);
    looper_resolve(L, "@/Loops/4-1 120bpm 1b.wav", q, sizeof q);
    old.actime = old.modtime = time(NULL) - 3600;
    CHECK(utime(p, &old) == 0 && utime(q, &old) == 0);
    refs[0] = "@/Loops/1-1 120bpm 1b.wav";
    looper_clean(L, refs, 1);
    {
        int t;
        for (t = 0; t < 2000 && !looper_idle(L); t++)
            usleep(1000);
    }
    CHECK(stat(p, &st) == 0 && stat(q, &st) != 0);
    la_engine_set = 0;
    looper_free(k);
    la_engine_set = 1;
    L = was;
}

/* ---- 6. (round 2) a Files row's sound (its copy in Loops/, its bars at the tempo), the markers and Steps, Warp's
 * engines (Repitch: the pitch follows; Grains, Beats: kept), the close-up's peaks, an overdub (its layer, its file,
 * Undo), the monitor, the input armed */
#define SINE_P 100                                      /* (441 Hz at 44.1 kHz) */
static int16_t sine_at(uint32_t i) { return (int16_t)lrint(4000.0 * sin(2.0 * 3.14159265358979 * (i % SINE_P) / SINE_P)); }
static int reads;
static int16_t *fake_read(void *ctx, int place, uint32_t id, uint32_t fs, uint64_t max, uint32_t *frames, char *name,
                          int ncap, int *status)
{
    const uint32_t n = id == 3 ? (uint32_t)(88200 * 3.7) : id == 11 ? 70u * 44100u : 88200;   /* (11: 70 s, past the
                                                         * 64 s spare: batch 2) */
    int16_t *p;
    uint32_t i;
    (void)ctx, (void)fs, (void)max;
    reads++;
    if (place != 2 || (id != 1 && id != 3 && id != 11)) {
        *status = LOOPER_MISSING;
        return NULL;
    }
    if (!(p = malloc((size_t)n * 4u))) {
        *status = LOOPER_FAILED;
        return NULL;
    }
    for (i = 0; i < n; i++)
        p[2 * i] = p[2 * i + 1] = sine_at(i);
    *frames = n, *status = LOOPER_OK;
    snprintf(name, (size_t)ncap, "%s", id == 3 ? "Long/Sine" : "Sine");
    return p;
}
static double crossings_hz(int blocks)                  /* the looper's own output's rising zero crossings a second */
{
    int b, i, n = 0, prev = 0;
    for (b = 0; b < blocks; b++) {
        blk();
        for (i = 0; i < N; i++) {
            const int v = own[2 * i], sg = v < -300 ? -1 : v > 300 ? 1 : 0;   /* (a hysteresis: no jitter counted) */
            if (sg && sg != prev) {
                n += prev < 0 && sg > 0;
                prev = sg;
            }
        }
    }
    return n / ((double)blocks * N / FS);
}
static void t_round2(void)
{
    const looper_ans_t *a;
    looper_status_t st;
    char p[1024];
    uint32_t n = 0, i;
    const char *why;
    int16_t *w;
    double hz;
    ans_clear();
    for (i = 0; i < LOOPER_LANES; i++)
        looper_stop(L, (int)i, LOOPER_Q_INSTANT, 0);
    play_from_start();
    run_blocks(4);
    /* item 1: a file into slot 20: its copy, 1 bar at 120; one 3.7 bars long: 4; one missing */
    looper_file(L, 20, 2, 1, 1200);
    a = wait_ans(LOOPER_A_RECORDED, 20);
    CHECKF(a && a->status == LOOPER_OK && a->bars == 1 && a->frames == 88200 && !strcmp(a->path, "@/Loops/Sine.wav"),
           "%d %d %u %s", a ? a->status : -1, a ? a->bars : 0, a ? a->frames : 0, a ? a->path : "");
    looper_resolve(L, "@/Loops/Sine.wav", p, sizeof p);
    w = wav_read(p, &n, &why);
    CHECK(w && n == 88200 && w[2 * 7] == sine_at(7));
    free(w);
    ans_clear();
    looper_file(L, 21, 2, 3, 1200);
    a = wait_ans(LOOPER_A_RECORDED, 21);
    CHECKF(a && a->status == LOOPER_OK && a->bars == 4 && !strcmp(a->path, "@/Loops/Long_Sine.wav"), "%d %d %s",
           a ? a->status : -1, a ? a->bars : 0, a ? a->path : "");
    ans_clear();
    looper_file(L, 22, 2, 9, 1200);
    a = wait_ans(LOOPER_A_RECORDED, 22);
    CHECK(a && a->status == LOOPER_MISSING);
    /* items 7, 8: Repitch: 441 Hz at its own length; Steps doubled: an octave down; Grains / Beats: the pitch kept */
    looper_launch(L, 20, LOOPER_Q_INSTANT, 0);
    run_blocks(8);
    hz = crossings_hz(200);
    CHECKF(fabs(hz - 441) < 15, "repitch %.1f Hz", hz);
    looper_set(L, 20, LOOPER_P_LENGTH, 32);
    run_blocks(4);
    hz = crossings_hz(200);
    CHECKF(fabs(hz - 220.5) < 12, "repitch, 2 bars: %.1f Hz", hz);
    looper_set(L, 20, LOOPER_P_WARP, LOOPER_W_GRAINS);
    run_blocks(4);
    hz = crossings_hz(300);
    CHECKF(fabs(hz - 441) < 30, "grains, 2 bars: %.1f Hz", hz);
    looper_status(L, &st);
    {                                                   /* (its place still the song's: half a cycle a bar) */
        const double q = fmod(gf * bpf(), 8.0) / 8.0;
        CHECKF(fabs(st.lane[2].pos / 65535.0 - q) < 0.03 || fabs(st.lane[2].pos / 65535.0 - q) > 0.97, "pos %u q %.3f",
               st.lane[2].pos, q);
    }
    looper_set(L, 20, LOOPER_P_WARP, LOOPER_W_BEATS);
    run_blocks(4);
    hz = crossings_hz(300);
    CHECKF(fabs(hz - 441) < 30, "beats, 2 bars: %.1f Hz", hz);
    /* the markers: its first half over a bar (Repitch): an octave down */
    looper_set(L, 20, LOOPER_P_WARP, LOOPER_W_REPITCH);
    looper_set(L, 20, LOOPER_P_LENGTH, 16);
    looper_set(L, 20, LOOPER_P_MEND, LOOPER_MK_ONE / 2);
    run_blocks(4);
    hz = crossings_hz(200);
    CHECKF(fabs(hz - 220.5) < 12, "first half over a bar: %.1f Hz", hz);
    looper_set(L, 20, LOOPER_P_MEND, LOOPER_MK_ONE);
    /* the close-up's peaks */
    ans_clear();
    looper_peaks(L, 20, 1000, 2000, 10);
    a = wait_ans(LOOPER_A_PEAKS, 20);
    CHECK(a && a->from == 1000 && a->count == 2000 && a->npk == 10 && a->pk[3] >= 30 && a->pk[3] <= 32);
    /* item 9: an overdub: Track 1's steady 8000 layered from its next cycle; ended: a new file of the loop + its layer,
     * the loop's sound swapped in seamlessly; Undo: the loop before it, from memory */
    ans_clear();
    src_const = 1;
    looper_dub(L, 20, 1, LOOPER_SRC_TRACK1, 0);
    run_blocks((int)(bar_frame(4) * 3 / 2 / N) + 2);   /* (a cycle to wait at most, then half of one) */
    looper_dub(L, 20, 0, 0, 0);
    src_const = 0;
    a = wait_ans(LOOPER_A_RECORDED, 20);
    CHECKF(a && a->status == LOOPER_OK && strcmp(a->path, "@/Loops/Sine.wav") && a->frames == 88200, "%d %s",
           a ? a->status : -1, a ? a->path : "");
    if (a) {
        uint32_t lay = 0, none = 0;
        looper_resolve(L, a->path, p, sizeof p);
        w = wav_read(p, &n, &why);
        for (i = 0; w && i < n; i++) {
            const int d = w[2 * i] - sine_at(i);
            lay += d == 8000 || d == 16000;
            none += d == 0;
        }
        CHECKF(w && lay > 0 && lay + none == n, "layered %u, untouched %u of %u", lay, none, n);
        free(w);
    }
    run_blocks(20);
    looper_status(L, &st);
    CHECK(st.lane[2].play == 4);                        /* (it played on) */
    ans_clear();
    reads = 0;
    looper_load(L, 20, "@/Loops/Sine.wav", 1, 1200);    /* (Undo) */
    a = wait_ans(LOOPER_A_LOADED, 20);
    CHECK(a && a->status == LOOPER_OK && !reads);
    /* item 6: the monitor: heard in the mix, never in the looper's own block */
    {
        static int16_t m[2 * N];
        double sa = 0;
        int k;
        for (i = 0; i < LOOPER_LANES; i++)
            looper_stop(L, (int)i, LOOPER_Q_INSTANT, 0);
        run_blocks(20);
        for (k = 0; k < 2 * N; k++)
            m[k] = 1000;
        mon_buf = m;
        blk();
        mon_buf = NULL;
        {
            int nz = 0;
            for (k = 0; k < 2 * N; k++)
                sa += acc[k], nz += own[k] != 0;
            CHECK(nz == 0);
        }
        CHECKF(fabs(sa / (2 * N) - 1000) < 1, "monitor %.1f", sa / (2 * N));
        blk();
        CHECK(acc[0] == 0);                             /* (a block's only) */
    }
    /* (item 7) the cost: four lanes in Beats (the dearest: its WSOLA search each half grain), a block's time */
    {
        static const int to[3] = { 4, 12, 28 };
        int k;
        clock_t t0;
        double us;
        for (k = 0; k < 3; k++)
            looper_copy(L, to[k], 20), looper_set(L, to[k], LOOPER_P_WARP, LOOPER_W_BEATS), looper_launch(L, to[k], LOOPER_Q_INSTANT, 0);
        looper_set(L, 20, LOOPER_P_WARP, LOOPER_W_BEATS), looper_set(L, 20, LOOPER_P_LENGTH, 32);
        looper_launch(L, 20, LOOPER_Q_INSTANT, 0);
        run_blocks(50);
        CHECK(looper_sounding(L) == 4);
        t0 = clock();
        run_blocks(2000);
        us = (double)(clock() - t0) * 1e6 / CLOCKS_PER_SEC / 2000.0;
        printf("  cost: 4 lanes in Beats, %.1f us a block of %d frames (%.1f %% of its %.0f us)\n", us, N,
               us * 100.0 / (N * 1e6 / FS), N * 1e6 / FS);
        for (k = 0; k < 3; k++)
            looper_load(L, to[k], NULL, 0, 0);
        looper_set(L, 20, LOOPER_P_WARP, LOOPER_W_REPITCH), looper_set(L, 20, LOOPER_P_LENGTH, 16);
    }
    /* Monitor Auto's cue: an input recording armed */
    looper_rec(L, 7, 0, LOOPER_SRC_INPUT, 0, 0);
    CHECK(looper_input_armed(L));
    looper_rec_cancel(L, 7);
    CHECK(!looper_input_armed(L));
}


/* ---- 7. (hf_looper_4) the grace window: a start 20 ms after a bar line records from it (the frames since from the
 * pre-roll ring, frame for frame), an end pressed before a line and acted 200 ms later (the step looper's release:
 * looper_ago) ends on it, an end 30 ms after a line ends on it and the loop plays from it in phase, a launch 30 ms
 * late starts in phase from the line, a stop 30 ms late stops at once */
static int own_is_loop(uint64_t line, uint64_t base, uint64_t len, int nblocks)
{                                                       /* (the loop's own output: the source from base, round len,
                                                         * cycle 0 at line; 1: frame for frame, past the fades) */
    int diff = 0, n = 0, b;
    for (b = 0; b < nblocks; b++) {
        const uint64_t f0 = gf;
        uint32_t i;
        blk();
        for (i = 0; i < N; i++) {
            const uint64_t f = f0 + i;
            const uint64_t src = base + (f - line) % len;
            if (f >= line + 2500 && src % 16000u && src % 16000u != 15999u) {   /* (pat's own wrap: skipped) */
                const int d = abs(own[2 * i] - pat(src));
                diff = d > diff ? d : diff, n++;
            }
        }
    }
    if (n < 200 || diff > 2)
        fprintf(stderr, "  own_is_loop: n %d diff %d\n", n, diff);
    return n >= 200 && diff <= 2;
}
static void t_grace(void)
{
    const looper_ans_t *a;
    looper_status_t st;
    char p[1024];
    uint32_t n = 0, i, bad = 0;
    const char *why;
    int16_t *w;
    const uint64_t late = (uint64_t)(0.020 * FS), late30 = (uint64_t)(0.030 * FS);
    const uint32_t ago = (uint32_t)(0.215 * FS);
    int k;
    ans_clear();
    for (k = 0; k < LOOPER_LANES; k++)
        looper_stop(L, k, LOOPER_Q_INSTANT, 0);
    play_from_start();
    run_blocks(4);
    while (gf + N <= bar_frame(4) + late)
        blk();
    looper_rec(L, 24, 0, LOOPER_SRC_TRACK1, 0, (uint32_t)(bar_frame(4) + late - gf));   /* (beat 4's line + 20 ms) */
    blk();
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 24 && st.rec[0].state == LOOPER_RS_RECORDING);
    {                                                   /* (pressed 15 ms before beat 12, acted 200 ms after it) */
        const uint64_t at = bar_frame(12) - (uint64_t)(0.015 * FS) + ago;
        while (gf + N <= at)
            blk();
        looper_ago(L, ago);
        looper_rec_end(L, 24, (uint32_t)(at - gf));
    }
    a = wait_ans(LOOPER_A_RECORDED, 24);
    CHECKF(a && a->status == LOOPER_OK && a->bars == 2 && a->frames == (uint32_t)(bar_frame(12) - bar_frame(4)),
           "status %d bars %d frames %u", a ? a->status : -1, a ? a->bars : 0, a ? a->frames : 0);
    if (a) {
        looper_resolve(L, a->path, p, sizeof p);
        w = wav_read(p, &n, &why);
        for (i = 0; w && i < n; i++)                    /* (frame for frame the source from the line) */
            bad += w[2 * i] != pat(bar_frame(4) + i);
        CHECKF(w && n == (uint32_t)(bar_frame(12) - bar_frame(4)) && !bad, "%u frames differ", bad);
        free(w);
    }
    /* a take in slot 25 (lane 4 too): its end 30 ms after beat 24's line: 1 bar, playing from that line */
    ans_clear();
    while (gf + N <= bar_frame(18))
        blk();
    looper_rec(L, 25, 0, LOOPER_SRC_TRACK1, 0, 0);    /* (the next line: beat 20) */
    while (gf + N <= bar_frame(24) + late30)
        blk();
    looper_rec_end(L, 25, (uint32_t)(bar_frame(24) + late30 - gf));
    blk();
    looper_status(L, &st);
    CHECK(st.rec[0].slot == -1 && st.lane[3].play == 1);
    CHECK(own_is_loop(bar_frame(24), bar_frame(20), bar_frame(24) - bar_frame(20), 40));
    a = wait_ans(LOOPER_A_RECORDED, 25);
    CHECKF(a && a->status == LOOPER_OK && a->bars == 1 && a->frames == (uint32_t)(bar_frame(24) - bar_frame(20)),
           "status %d bars %d frames %u", a ? a->status : -1, a ? a->bars : 0, a ? a->frames : 0);
    /* a launch 30 ms after beat 32's line: slot 24 from that line, in phase */
    while (gf + N <= bar_frame(32) + late30)
        blk();
    looper_launch(L, 24, LOOPER_Q_BAR, (uint32_t)(bar_frame(32) + late30 - gf));
    blk();
    looper_status(L, &st);
    CHECK(st.lane[3].play == 0);
    CHECK(own_is_loop(bar_frame(32), bar_frame(4), bar_frame(12) - bar_frame(4), 40));
    /* a stop 30 ms after beat 36's line: at once (no bar to wait) */
    while (gf + N <= bar_frame(36) + late30)
        blk();
    looper_stop(L, 3, LOOPER_Q_BAR, (uint32_t)(bar_frame(36) + late30 - gf));
    run_blocks(2);
    looper_status(L, &st);
    CHECK(st.lane[3].play == -1 && st.lane[3].next == -1);
    /* a start 200 ms after a line (past the window): the next line */
    while (gf + N <= bar_frame(40) + (uint64_t)(0.2 * FS))
        blk();
    looper_rec(L, 26, 1, LOOPER_SRC_TRACK1, 0, (uint32_t)(bar_frame(40) + (uint64_t)(0.2 * FS) - gf));
    blk();
    looper_status(L, &st);
    CHECK(st.rec[0].slot == 26 && st.rec[0].state == LOOPER_RS_ARMED);
    looper_rec_cancel(L, 26);
}

/* ---- 8. (hf_steplooper_2) an overdub from the press, at once (not the next cycle), its frames from the loop's place
 * then; acted later (looper_ago): from the press, the ring's frames onto the frames the loop read then */
static void t_dub_now(void)
{
    const looper_ans_t *a;
    char p[1024];
    uint32_t n = 0, i, first = 0, lay = 0;
    const char *why;
    int16_t *w, *w0;
    const uint32_t len = (uint32_t)(bar_frame(12) - bar_frame(4));   /* (slot 24: 2 bars of pat from bar_frame(4)) */
    const uint32_t back = 1000;
    uint64_t line, at;
    ans_clear();
    while (gf * bpf() - 4.0 * floor(gf * bpf() / 4.0) > 0.01)
        blk();                                          /* (a bar line: the launch's) */
    line = bar_frame((int)llround(4.0 * floor(gf * bpf() / 4.0 + 1e-9)));   /* (just passed: in the window) */
    looper_launch(L, 24, LOOPER_Q_BAR, 0);
    blk();
    run_blocks((int)(len / 3 / N));                     /* (a third into its cycle) */
    src_const = 1;
    run_blocks(12);                                     /* (the ring: the steady source) */
    at = gf;
    looper_ago(L, back);
    looper_dub(L, 24, 1, LOOPER_SRC_TRACK1, 0);
    run_blocks((int)(len / 4 / N));                     /* (a quarter cycle) */
    looper_dub(L, 24, 0, 0, 0);
    src_const = 0;
    a = wait_ans(LOOPER_A_RECORDED, 24);
    CHECKF(a && a->status == LOOPER_OK && a->frames == len, "line %llu at %llu", (unsigned long long)line, (unsigned long long)at);
    if (!a)
        return;
    looper_resolve(L, a->path, p, sizeof p);
    w = wav_read(p, &n, &why);
    w0 = malloc((size_t)len * 4u);
    for (i = 0; w0 && i < len; i++)
        w0[2 * i] = pat(bar_frame(4) + i);
    for (i = 0; w && w0 && i < n; i++)
        if (w[2 * i] - w0[2 * i] == 8000) {
            if (!lay)
                first = i;
            lay++;
        }
    {
        const uint32_t want = (uint32_t)((at - back - line) % len), span = (uint32_t)(len / 4 / N * N) + back;
        CHECKF(w && abs((int)first - (int)want) <= 2 && lay + 4 >= span && lay <= span + 4,
               "first %u want %u, %u layered of %u (line %llu at %llu)", first, want, lay, span, (unsigned long long)line,
               (unsigned long long)at);
    }
    free(w), free(w0);
    looper_stop(L, 3, LOOPER_Q_INSTANT, 0);
    run_blocks(4);
}

/* (the RC-505 keys) an overdub undone and redone while the loop plays: it plays on, in the same place; Stop while a
 * take records: it ends at the bar, kept and not playing */
static void t_505(void)
{
    const looper_ans_t *a;
    looper_status_t st;
    char one[LOOPER_PATH], two[LOOPER_PATH];
    int k, p0;
    ans_clear();
    looper_launch(L, 24, LOOPER_Q_INSTANT, 0);
    run_blocks(20);
    for (k = 0; k < 2; k++) {                           /* (two overdubs: two files of the same length) */
        ans_clear();
        looper_dub(L, 24, 1, LOOPER_SRC_TRACK1, 0);
        run_blocks(40);
        looper_dub(L, 24, 0, 0, 0);
        a = wait_ans(LOOPER_A_RECORDED, 24);
        CHECK(a && a->status == LOOPER_OK);
        if (!a)
            return;
        snprintf(k ? two : one, sizeof one, "%s", a->path);
    }
    CHECK(strcmp(one, two) != 0);
    for (k = 0; k < 4; k++) {                           /* (undo, redo, undo, redo) */
        looper_status(L, &st);
        p0 = st.lane[3].pos;
        looper_load(L, 24, k & 1 ? two : one, 2, 1200);
        blk();
        looper_status(L, &st);
        CHECKF(st.lane[3].play == 0 && ((st.lane[3].pos - p0) & 0xFFFF) < 200, "undo %d: play %d pos %d -> %d", k,
               st.lane[3].play, p0, st.lane[3].pos);
        run_blocks(10);
    }
    looper_stop(L, 3, LOOPER_Q_INSTANT, 0);
    run_blocks(4);
    ans_clear();                                        /* Stop while recording (lane 3's slot 23) */
    looper_rec(L, 23, 0, LOOPER_SRC_TRACK1, 0, 0);
    for (k = 0; k < 4000; k++) {
        blk();
        looper_status(L, &st);
        if (st.rec[0].slot == 23 && st.rec[0].state == LOOPER_RS_RECORDING)
            break;
    }
    run_blocks(100);
    looper_rec_end(L, 23, 0);
    looper_stop(L, 2, LOOPER_Q_BAR, 0);
    for (k = 0; k < 4000; k++) {
        blk();
        looper_status(L, &st);
        CHECK(st.lane[2].play < 0);
        if (!st.rec[0].state && !st.rec[1].state)
            break;
    }
    a = wait_ans(LOOPER_A_RECORDED, 23);
    looper_status(L, &st);
    CHECKF(a && a->status == LOOPER_OK && a->bars == 1 && st.lane[2].play < 0, "status %d play %d", a ? a->status : -1,
           st.lane[2].play);
    looper_launch(L, 23, LOOPER_Q_INSTANT, 0);          /* (and it plays when asked) */
    run_blocks(4);
    looper_status(L, &st);
    CHECK(st.lane[2].play == 7);
    looper_stop(L, 2, LOOPER_Q_INSTANT, 0);
    run_blocks(4);
    looper_load(L, 23, NULL, 0, 0);
}

/* ---- 9. (hf_looper_10) another project: a recording under way goes (nothing written there, no answer), an answer
 * on its way for the old one never reaches the core, and the old one's loops' names load nothing from memory */
static void t_proj(void)
{
    char p2[600], dir[700];
    looper_status_t st;
    const looper_ans_t *a;
    struct stat sb;
    ans_clear();
    snprintf(p2, sizeof p2, "%s-2", PROJ);
    mkdir(p2, 0755);
    looper_rec(L, 27, 1, LOOPER_SRC_TRACK1, 0, 0);
    while (1) {
        blk();
        looper_status(L, &st);
        if (st.rec[0].state == LOOPER_RS_RECORDING)
            break;
    }
    looper_project(L, p2);                              /* (mid-recording) */
    looper_status(L, &st);
    CHECK(st.rec[0].slot == -1);
    run_blocks((int)(bar_frame(8) / N));                /* (its bar would have ended) */
    CHECK(!wait_ans(LOOPER_A_RECORDED, 27));
    snprintf(dir, sizeof dir, "%s/Loops", p2);
    CHECK(stat(dir, &sb) != 0);                         /* (nothing written into the new one) */
    /* a take ended, its file and answer on the way, then the switch: the answer dropped */
    looper_project(L, PROJ);
    ans_clear();
    looper_rec(L, 28, 1, LOOPER_SRC_TRACK1, 0, 0);
    no_poll = 1;
    while (1) {
        blk();
        looper_status(L, &st);
        if (st.rec[0].slot == -1)
            break;
    }
    looper_project(L, p2);
    no_poll = 0;
    CHECK(!wait_ans(LOOPER_A_RECORDED, 28));
    /* the old one's name: from the new one's folder (missing), not the old sound in memory */
    ans_clear();
    looper_load(L, 29, "@/Loops/4-1 120bpm 2b.wav", 2, 1200);
    a = wait_ans(LOOPER_A_LOADED, 29);
    CHECKF(a && a->status == LOOPER_MISSING, "status %d", a ? a->status : -1);
    looper_project(L, PROJ);
}

/* ---- 10. (2026-11-27, the musician's review, batch 2) hf_looper_13: the monitor at its In Level only (the strip's
 * level, pan and mute never touch it), into the strip's sends; hf_cross_6: Repitch ignores Pitch (the kit's rule: the
 * fit sets the rate); hf_steplooper_15: the transport stopped mid-Dub (nothing layered while stopped, its file the
 * frames before), a power cut during a Dub's write (the old file intact, nothing renamed, the slot as it was), a fixed
 * 16 bars below 60 BPM (past the 64 s spare: kept cut, whole bars, not playing: LOOPER_CUT), a Dub on a sound past the
 * spare (Too Long, not Nothing) */
static int stopped_lanes(void)
{
    int i;
    for (i = 0; i < LOOPER_LANES; i++)
        looper_stop(L, i, LOOPER_Q_INSTANT, 0);
    run_blocks(20);
    return 1;
}
static void t_batch2(void)
{
    static int16_t m[2 * N], cap0[10 * 2 * N], cap1[10 * 2 * N];
    const int sends0[3] = { 0, 0, 0 }, s1_[3] = { 127, 0, 0 };
    const looper_ans_t *a;
    looper_status_t st;
    int i, k;
    stopped_lanes();
    /* hf_looper_13: the strip down to 0, hard left: the monitor still at its level in both sides; strip send 1: it */
    for (k = 0; k < 2 * N; k++)
        m[k] = 1000;
    looper_mix(L, 0, 0, s1_);
    mon_buf = m;
    blk();
    mon_buf = NULL;
    {
        double sl = 0, sr = 0, s0 = 0;
        for (k = 0; k < N; k++)
            sl += acc[2 * k], sr += acc[2 * k + 1], s0 += sbus[0][2 * k] + sbus[0][2 * k + 1];
        CHECKF(fabs(sl / N - 1000) < 1 && fabs(sr / N - 1000) < 1, "monitor %.1f %.1f with the strip at 0", sl / N, sr / N);
        CHECKF(fabs(s0 / (2 * N) - 1000) < 1, "monitor's send %.1f", s0 / (2 * N));
    }
    looper_master(L, 0);                                /* (the volume knob: it does follow the master) */
    mon_buf = m, blk(), mon_buf = NULL;
    CHECK(acc[0] == 0);
    looper_master(L, 1023);
    looper_mix(L, 100, 64, sends0);
    /* hf_cross_6: Repitch with Pitch +12: the same frames as without (a bar of 700 blocks at 118.125 BPM) */
    bpm = 118.125;
    play_from_start();
    ans_clear();
    looper_rec(L, 14, 1, LOOPER_SRC_TRACK1, 0, 0);
    a = wait_ans(LOOPER_A_RECORDED, 14);
    CHECK(a && a->status == LOOPER_OK && a->frames == 89600);
    run_blocks(50);
    for (i = 0; i < 10; i++)
        blk(), memcpy(cap0 + 2 * N * i, own, sizeof own);
    looper_set(L, 14, LOOPER_P_PITCH, 1200);
    run_blocks(700 - 10);
    for (i = 0; i < 10; i++)
        blk(), memcpy(cap1 + 2 * N * i, own, sizeof own);
    CHECK(!memcmp(cap0, cap1, sizeof cap0));
    looper_set(L, 14, LOOPER_P_PITCH, 0);
    /* hf_steplooper_15: the transport stopped mid-Dub: what was layered before stays, nothing while stopped */
    {
        char p[1024];
        uint32_t n = 0, lay = 0, j;
        const char *why;
        int16_t *w;
        ans_clear();
        src_const = 1;
        looper_dub(L, 14, 1, LOOPER_SRC_TRACK1, 0);
        run_blocks(100);                                /* (12800 frames layered) */
        playing = 0;
        run_blocks(300);                                /* (stopped: the voices quiet, nothing layered) */
        looper_dub(L, 14, 0, 0, 0);
        a = wait_ans(LOOPER_A_RECORDED, 14);
        CHECKF(a && a->status == LOOPER_OK && a->frames == 89600, "status %d", a ? a->status : -1);
        src_const = 0;
        if (a) {
            looper_resolve(L, a->path, p, sizeof p);
            w = wav_read(p, &n, &why);
            for (j = 0; w && j < n; j++)
                lay += abs(w[2 * j] - pat(j)) > 4000;   /* (the layer: +8000 over the loop's own frames) */
            CHECKF(w && lay >= 100 * N - 2 * N && lay <= 100 * N + 2 * N, "%u layered", lay);
            free(w);
        }
    }
    /* a power cut while a Dub's file is written: the old file untouched, no new WAV, the .tmp left; FAILED */
    {
        char p[1024], dir[1100], cmd[1300];
        struct stat sb0, sb1;
        FILE *f;
        int wavs0 = -1, wavs1 = -2, tmps = 0, same = 0;
        play_from_start();
        looper_launch(L, 14, LOOPER_Q_INSTANT, 0);
        run_blocks(30);
        looper_resolve(L, a ? a->path : "@/x", p, sizeof p);   /* (the loop's file: the last Dub's) */
        CHECK(!stat(p, &sb0));
        looper_resolve(L, "@/Loops", dir, sizeof dir);
        snprintf(cmd, sizeof cmd, "ls '%s' | grep -c '[.]wav$'", dir);
        if ((f = popen(cmd, "r")))
            wavs0 = fscanf(f, "%d", &wavs0) == 1 ? wavs0 : -1, pclose(f);
        ans_clear();
        __atomic_store_n(&looper_test_cut_write, 1, __ATOMIC_SEQ_CST);
        src_const = 1;
        looper_dub(L, 14, 1, LOOPER_SRC_TRACK1, 0);
        run_blocks(40);
        looper_dub(L, 14, 0, 0, 0);
        a = wait_ans(LOOPER_A_RECORDED, 14);
        src_const = 0;
        CHECKF(a && a->status == LOOPER_FAILED, "status %d", a ? a->status : -1);
        if ((f = popen(cmd, "r")))
            wavs1 = fscanf(f, "%d", &wavs1) == 1 ? wavs1 : -2, pclose(f);
        snprintf(cmd, sizeof cmd, "ls '%s' | grep -c '[.]tmp$'", dir);
        if ((f = popen(cmd, "r")))
            tmps = fscanf(f, "%d", &tmps) == 1 ? tmps : -1, pclose(f);
        same = !stat(p, &sb1) && sb1.st_size == sb0.st_size && sb1.st_mtime == sb0.st_mtime;
        CHECKF(wavs0 > 0 && wavs1 == wavs0 && tmps >= 1 && same, "wavs %d -> %d, tmp %d, old file %s", wavs0, wavs1, tmps,
               same ? "intact" : "changed");
        looper_status(L, &st);
        CHECK(st.lane[1].play == 6);                    /* (slot 14 plays on: its old sound) */
    }
    /* a fixed 16 bars at 59 BPM: 65 s, past the 64 s spare: 15 whole bars kept, cut, not played */
    stopped_lanes();
    bpm = 59.0;
    play_from_start();
    ans_clear();
    looper_rec(L, 15, 16, LOOPER_SRC_TRACK1, 0, 0);
    run_blocks((int)(bar_frame(4 * 16) / N) + 200);
    a = wait_ans(LOOPER_A_RECORDED, 15);
    CHECKF(a && a->status == LOOPER_CUT && a->bars == 15, "status %d bars %d", a ? a->status : -1, a ? a->bars : -1);
    looper_status(L, &st);
    CHECK(st.lane[1].play != 7);                        /* (not played by itself) */
    /* a sound past the spare (a 70 s file): a Dub on it is refused Too Long */
    bpm = 120.0;
    play_from_start();
    ans_clear();
    looper_file(L, 13, 2, 11, 1200);
    a = wait_ans(LOOPER_A_RECORDED, 13);
    CHECK(a && a->status == LOOPER_OK);
    looper_launch(L, 13, LOOPER_Q_INSTANT, 0);
    run_blocks(10);
    ans_clear();
    looper_dub(L, 13, 1, LOOPER_SRC_TRACK1, 0);
    a = wait_ans(LOOPER_A_RECORDED, 13);
    CHECKF(a && a->status == LOOPER_TOO_LONG, "status %d", a ? a->status : -1);
    stopped_lanes();
    bpm = 120.0;
    play_from_start();
}

int main(void)
{
    looper_cfg_t c;
    const char *d = getenv("LOOPER_TEST_DIR");
    snprintf(PROJ, sizeof PROJ, "%s/proj-%d", d && d[0] ? d : "/tmp", (int)getpid());
    mkdir(PROJ, 0755);
    memset(&c, 0, sizeof c);
    c.fs = FS;
    c.read = fake_read;                                 /* (round 2: looper_file's rows) */
    L = looper_new(&c);
    if (!L) {
        fprintf(stderr, "looper_new failed\n");
        return 1;
    }
    looper_project(L, PROJ);
    la_engine = pthread_self(), la_engine_set = 1;     /* (from here every looper call is the engine thread's) */
    t_record();
    t_launch();
    t_mix();
    t_more();
    t_round2();
    t_grace();
    t_dub_now();
    t_505();
    t_proj();
    t_batch2();
    CHECKF(la_engine_allocs == 0, "%ld allocations on the engine's thread", la_engine_allocs);
    t_cap_clean();
    CHECKF(la_engine_allocs == 0, "%ld allocations on the engine's thread", la_engine_allocs);
    la_engine_set = 0;
    looper_free(L);
    printf("%d checks\n", checks);
    if (fails) {
        printf("%d FAILED\n", fails);
        return 1;
    }
    printf("ALL LOOPER TESTS PASSED\n");
    return 0;
}
