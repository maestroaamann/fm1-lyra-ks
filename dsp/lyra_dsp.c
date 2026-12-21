/* SPDX-License-Identifier: MPL-2.0 */
/* LYRA-KS DSP engine:
 *   - 6-voice polyphonic Extended Karplus-Strong physical modeling synthesizer
 *     (6 exciters, pick-position comb, fractional delay, frequency-calibrated decay,
 *     damping, allpass stiffness dispersion, wooden body resonator, 12-string & mono modes)
 *   - Quad-phase sinusoidal stereo analog Chorus (Silk / Juno / Ensemble / Halo)
 *   - Stereo ping-pong tape Delay with damped feedback (up to 742 ms per side)
 *   - Dattorro-inspired 4-diffuser modulated stereo Plate/Hall Reverb
 *   - Built-in expressive harp/guitar audition demo (PLAY button)
 *
 * Compiled as a separate -O2 unit (fm1.toml: o2 = ["dsp/lyra_dsp.c"]).
 * Hot per-sample inner loop runs from SRAM (PLAT_RAM_CODE) with zero XIP calls.
 * Single-precision float only; no doubles, no libm, no 64-bit divisions. */

#include <stdint.h>
#include "plat.h"
#include "fastmath.h"
#include "lyra_dsp.h"

#define KS_SR       44117.6f
#define KS_INV_SR   (1.0f / KS_SR)
#define KS_BUF_LEN  2048u               /* power-of-2 per-voice string buffer (down to ~22 Hz) */
#define KS_BUF_MASK (KS_BUF_LEN - 1u)

/* Lush quad-phase stereo chorus delay buffer (2048 samples = 46.4 ms per side) */
#define CHR_LEN     2048u
#define CHR_MASK    (CHR_LEN - 1u)

/* Stereo ping-pong tape delay buffer (32768 int16 samples = 742 ms per side, 128 KB) */
#define DLY_LEN     32768u
#define DLY_MASK    (DLY_LEN - 1u)

/* Dattorro-inspired stereo reverb buffer lengths (mutually prime, silky diffusion, ~35 KB) */
#define RV_AP1 139u
#define RV_AP2 103u
#define RV_AP3 359u
#define RV_AP4 263u
#define RV_LA1 607u
#define RV_LD1 1553u
#define RV_LA2 769u
#define RV_LD2 1277u
#define RV_RA1 659u
#define RV_RD1 1481u
#define RV_RA2 823u
#define RV_RD2 1193u

/* Per-voice string buffers in .pool RAM (6 x 2048 x 4 = 48 KB) */
static float ks_buf[LYRA_VOICES][KS_BUF_LEN] PLAT_POOL;

/* Chorus buffers (16 KB) */
static float chr_l[CHR_LEN] PLAT_POOL;
static float chr_r[CHR_LEN] PLAT_POOL;

/* Stereo ping-pong delay buffers in Q15 int16 (128 KB) */
static int16_t dly_l[DLY_LEN] PLAT_POOL;
static int16_t dly_r[DLY_LEN] PLAT_POOL;

/* Dattorro reverb buffers (total ~8826 floats = 35.3 KB) */
static float rv_ap1[RV_AP1] PLAT_POOL;
static float rv_ap2[RV_AP2] PLAT_POOL;
static float rv_ap3[RV_AP3] PLAT_POOL;
static float rv_ap4[RV_AP4] PLAT_POOL;
static float rv_la1[RV_LA1] PLAT_POOL;
static float rv_ld1[RV_LD1] PLAT_POOL;
static float rv_la2[RV_LA2] PLAT_POOL;
static float rv_ld2[RV_LD2] PLAT_POOL;
static float rv_ra1[RV_RA1] PLAT_POOL;
static float rv_rd1[RV_RD1] PLAT_POOL;
static float rv_ra2[RV_RA2] PLAT_POOL;
static float rv_rd2[RV_RD2] PLAT_POOL;

/* Per-voice Karplus-Strong state */
typedef struct {
    int32_t  note;
    uint32_t age;
    uint32_t wr;                        /* write cursor in ks_buf[v] */
    uint8_t  active;
    uint8_t  gate;
    uint8_t  held;
    uint8_t  vel;
    uint8_t  prs;
    uint8_t  course_b;                  /* 1 = second detuned string in 12-string mode */
    float    vel_f;
    float    pitch_cur;
    float    pitch_tgt;
    /* Exciter burst & continuous bow state */
    uint32_t exc_rem;                   /* remaining burst samples */
    uint32_t exc_total;                 /* initial burst length */
    float    exc_lp;                    /* exciter tone filter state */
    float    exc_tone_a;                /* exciter LPF coeff (velocity-brightened) */
    float    exc_amp;
    float    bow_env;                   /* continuous bow/breath envelope 0..1 */
    float    pick_buf[64];              /* short comb line for pluck position */
    uint32_t pick_wr;
    uint32_t pick_off;
    /* String loop filter states */
    float    lp_prev;                   /* 2-point KS blend previous sample */
    float    damp_z;                    /* extra dark 1-pole damping state */
    float    stiff_x1, stiff_y1;        /* allpass dispersion state */
    float    dc_x1, dc_y1;              /* DC blocker state */
    float    env_rms;                   /* smoothed string energy for auto-sleep & UI */
    /* Per-block control-rate parameters */
    float    delay_len;                 /* fractional delay length in samples */
    float    fb_gain;                   /* frequency-calibrated loop feedback */
    float    ks_blend;                  /* 2-point filter blend 0..0.5 */
    float    damp_a;                    /* extra 1-pole dark damping 0..0.45 */
    float    stiff_d;                   /* dispersion allpass coeff 0..0.52 */
    float    pan_l, pan_r;
} ks_voice_t;

/* FX states persisted across blocks */
typedef struct {
    uint32_t chr_wr;
    float    chr_ph;                    /* primary chorus LFO phase 0..1 */
    float    chr_drift;                 /* secondary organic drift LFO phase 0..1 */
    float    chr_lpf_l, chr_lpf_r;      /* warm BBD silk low-pass states */
    float    chr_fb_l, chr_fb_r;        /* subtle Halo mode cross-feedback */
    uint32_t dly_wr;
    float    dly_lp_l, dly_lp_r;        /* tape delay tone damping states */
    float    dly_time_sm;               /* smoothed delay time in samples */
    /* Reverb indices & states */
    uint32_t p_ap1, p_ap2, p_ap3, p_ap4;
    uint32_t p_la1, p_ld1, p_la2, p_ld2;
    uint32_t p_ra1, p_rd1, p_ra2, p_rd2;
    float    rv_lp_l, rv_lp_r;
    float    rv_tank_l, rv_tank_r;
    float    rv_lfo_ph;
    /* Acoustic wooden body resonator (warm stereo biquad shelf) */
    float    body_lp1_l, body_lp2_l;
    float    body_lp1_r, body_lp2_r;
} lyra_fx_state_t;

/* Block-constant parameters passed into the SRAM audio loop */
typedef struct {
    uint32_t n;
    uint8_t  exc_type;
    uint8_t  chr_mode;
    float    body_amt;
    float    master_tgt;
    /* Chorus */
    float    chr_inc;
    float    chr_drift_inc;
    float    chr_base_ms;
    float    chr_depth;
    float    chr_fb;
    float    chr_mix;
    /* Delay */
    float    dly_tgt;
    float    dly_fb;
    float    dly_tone;
    float    dly_mix;
    /* Reverb */
    float    rev_decay;
    float    rev_damp;
    float    rev_mod;
    float    rev_mix;
} lyra_block_t;

static const float VOICE_PAN[LYRA_VOICES] = { -0.80f, 0.80f, -0.45f, 0.45f, -0.18f, 0.18f };

static lyra_preset_t cur_preset;
static ks_voice_t voices[LYRA_VOICES];
static lyra_fx_state_t fx;
static uint32_t voice_clock = 1u;
static uint32_t rng_state = 0x5A17C93Du;
static float    gain_now = 0.0f;
static float    vib_ph = 0.0f;

static float    ctrl_bend = 0.0f;
static float    ctrl_mod = 0.0f;
static float    ctrl_cprs = 0.0f;
static uint8_t  ctrl_sustain = 0u;
static uint8_t  cfg_bend_range = 2u;
static uint8_t  cfg_vel_curve = 1u;
static int32_t  mono_last_note = -1;

/* Built-in expressive acoustic harp/guitar audition demo (PLAY) */
static volatile uint8_t demo_on = 0u;
static uint32_t demo_samples = 0u;
static uint32_t demo_step = 0u;
static int8_t   demo_last_note = -1;

static lyra_meter_t meter;

/* ----------------------------------------------------- inline SRAM helpers --- */

/* Fast smooth rational tanh for warm analog saturation & bow friction */
static inline __attribute__((always_inline)) float ks_tanh(float x)
{
    float x2;
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* Smooth parabolic sine on phase [0, 1) -> [-1, +1] (zero trig calls in SRAM,
 * continuous smooth derivatives -> zero chorus turnaround artifacts!) */
static inline __attribute__((always_inline)) float ks_sin01(float ph)
{
    float x = ph - (float)((int32_t)ph);
    float t, y;
    if (x < 0.0f) x += 1.0f;
    t = x * 2.0f - 1.0f;                /* [-1, 1) */
    y = 4.0f * t * (1.0f - (t < 0.0f ? -t : t));
    /* Second-order refinement: max error < 0.001 vs exact sin(2*pi*ph) */
    return 0.225f * (y * (y < 0.0f ? -y : y) - y) + y;
}

/* Fast XorShift32 white noise in [-1, +1] */
static inline __attribute__((always_inline)) float ks_rand(uint32_t *st)
{
    uint32_t s = *st;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    *st = s;
    return (float)((int32_t)s) * (1.0f / 2147483648.0f);
}

/* Inline 1-pole allpass diffuser helper for Dattorro reverb */
static inline __attribute__((always_inline)) float rv_allpass(float *buf, uint32_t len, uint32_t *pos, float in, float g)
{
    uint32_t p = *pos;
    float d = buf[p];
    float v = in - g * d;
    float out = d + g * v;
    buf[p] = v;
    p++;
    if (p >= len) p = 0u;
    *pos = p;
    return out;
}

/* Inline fractional-delay read from power-of-2 float ring buffer */
static inline __attribute__((always_inline)) float ring_read_f(const float *buf, uint32_t mask, uint32_t wr, float delay)
{
    int32_t di = (int32_t)delay;
    float frac = delay - (float)di;
    uint32_t r0 = (wr - (uint32_t)di) & mask;
    uint32_t r1 = (r0 - 1u) & mask;
    return buf[r0] + (buf[r1] - buf[r0]) * frac;
}

/* -------------------------------------------------------- SRAM audio loop --- */
/* Runs directly from on-chip SRAM with zero XIP calls (verified by ramcode.py). */
static PLAT_RAM_CODE void lyra_dsp_loop(int32_t *lr, const lyra_block_t *b)
{
    uint32_t i, v;
    uint32_t n = b->n;
    uint32_t rng = rng_state;
    float gnow = gain_now;
    float gtgt = b->master_tgt;
    uint8_t etype = b->exc_type;
    uint8_t cmode = b->chr_mode;
    float fx_peak = 0.0f;

    for (i = 0; i < n; i++) {
        float dry_l = 0.0f;
        float dry_r = 0.0f;

        /* ========== 1. 6-VOICE EXTENDED KARPLUS-STRONG ENGINE ========== */
        for (v = 0; v < LYRA_VOICES; v++) {
            ks_voice_t *vc = &voices[v];
            float exc = 0.0f;
            float rd, lp, y, dco;

            if (!vc->active)
                continue;

            /* Exciter signal: burst (Pick / Finger / Mallet / Metal) or continuous (Bow / Breath) */
            if (etype == KS_EXC_BOW || etype == KS_EXC_BREATH) {
                float tgt = vc->gate ? 1.0f : 0.0f;
                float rate = vc->gate ? 0.0014f : 0.0022f;
                vc->bow_env += (tgt - vc->bow_env) * rate;
                if (vc->bow_env > 0.0005f) {
                    float nz = ks_rand(&rng);
                    vc->exc_lp += (nz - vc->exc_lp) * vc->exc_tone_a;
                    if (etype == KS_EXC_BOW) {
                        /* Soft rosin-friction nonlinear excitation */
                        float drv = vc->exc_lp * 1.45f;
                        exc = ks_tanh(drv) * vc->bow_env * vc->exc_amp * 0.11f;
                    } else {
                        /* Airy aeolian breath excitation */
                        exc = vc->exc_lp * vc->bow_env * vc->exc_amp * 0.085f;
                    }
                }
            } else if (vc->exc_rem > 0u) {
                float nz = ks_rand(&rng);
                float env_w;
                vc->exc_rem--;
                /* Smooth Hann-like burst envelope so plucks have zero digital click */
                env_w = (float)vc->exc_rem / (float)(vc->exc_total ? vc->exc_total : 1u);
                if (etype == KS_EXC_MALLET) {
                    /* Warm woody mallet: half-sine impulse + tiny soft noise */
                    float m = ks_sin01(env_w * 0.5f);
                    nz = m * 0.78f + nz * 0.22f * m;
                } else if (etype == KS_EXC_METAL) {
                    /* Crisp metallic transient + bright burst */
                    nz = nz * (0.55f + 0.45f * env_w);
                    if (vc->exc_rem + 6u >= vc->exc_total)
                        nz += 0.55f;
                } else if (etype == KS_EXC_FINGER) {
                    /* Soft rounded finger/thumb release */
                    nz *= ks_sin01(env_w * 0.5f);
                } else {
                    /* Crisp plectrum pick */
                    nz *= (0.25f + 0.75f * env_w);
                }

                /* Exciter brightness filter (opened by velocity) */
                vc->exc_lp += (nz - vc->exc_lp) * vc->exc_tone_a;

                /* Authentic pluck-position comb filter (bridge vs middle of string) */
                {
                    uint32_t pwr = vc->pick_wr;
                    uint32_t prd = (pwr - vc->pick_off) & 63u;
                    float raw_e = vc->exc_lp;
                    vc->pick_buf[pwr] = raw_e;
                    vc->pick_wr = (pwr + 1u) & 63u;
                    exc = (raw_e - vc->pick_buf[prd] * 0.72f) * vc->exc_amp;
                }
            }

            /* Fractional delay read from string waveguide */
            rd = ring_read_f(ks_buf[v], KS_BUF_MASK, vc->wr, vc->delay_len);

            /* 2-point Karplus-Strong loop blend (constant fractional phase delay) */
            lp = rd * (1.0f - vc->ks_blend) + vc->lp_prev * vc->ks_blend;
            vc->lp_prev = rd;

            /* Additional smooth 1-pole dark damping for nylon/bass/muted tones */
            if (vc->damp_a > 0.001f) {
                vc->damp_z += (lp - vc->damp_z) * (1.0f - vc->damp_a);
                lp = vc->damp_z;
            }

            /* Stiffness / dispersion 1st-order allpass (stretches upper partials) */
            if (vc->stiff_d > 0.001f) {
                float d = vc->stiff_d;
                float ay = -d * lp + vc->stiff_x1 + d * vc->stiff_y1;
                vc->stiff_x1 = lp;
                vc->stiff_y1 = ay;
                lp = ay;
            }

            /* Loop feedback + gentle soft limit + DC blocker */
            y = exc + lp * vc->fb_gain;
            if (y > 1.35f || y < -1.35f)
                y = ks_tanh(y * 0.72f) * 1.38f;
            dco = y - vc->dc_x1 + 0.996f * vc->dc_y1;
            vc->dc_x1 = y;
            vc->dc_y1 = dco;

            ks_buf[v][vc->wr] = dco;
            vc->wr = (vc->wr + 1u) & KS_BUF_MASK;

            /* Track string energy for UI vibrating strings & silent voice auto-sleep */
            {
                float ay = dco < 0.0f ? -dco : dco;
                vc->env_rms += (ay - vc->env_rms) * 0.003f;
                if (vc->exc_rem == 0u && !vc->gate && vc->bow_env < 0.001f && vc->env_rms < 0.00025f) {
                    vc->active = 0u;
                    vc->env_rms = 0.0f;
                    continue;
                }
            }

            dry_l += dco * vc->pan_l;
            dry_r += dco * vc->pan_r;
        }

        /* Subtle acoustic wooden body warmth resonator (dual-band low-mid body shelf) */
        if (b->body_amt > 0.01f) {
            float b_l, b_r;
            fx.body_lp1_l += (dry_l - fx.body_lp1_l) * 0.068f;   /* ~480 Hz wooden top */
            fx.body_lp2_l += (dry_l - fx.body_lp2_l) * 0.022f;   /* ~155 Hz air cavity */
            b_l = (fx.body_lp1_l - fx.body_lp2_l) * 0.85f + fx.body_lp2_l * 0.45f;

            fx.body_lp1_r += (dry_r - fx.body_lp1_r) * 0.068f;
            fx.body_lp2_r += (dry_r - fx.body_lp2_r) * 0.022f;
            b_r = (fx.body_lp1_r - fx.body_lp2_r) * 0.85f + fx.body_lp2_r * 0.45f;

            dry_l += b_l * b->body_amt;
            dry_r += b_r * b->body_amt;
        }

        /* ========== 2. MOST BEAUTIFUL QUAD-PHASE STEREO ANALOG CHORUS ========== */
        {
            float sig_l = dry_l;
            float sig_r = dry_r;

            if (b->chr_mix > 0.002f) {
                float ph = fx.chr_ph + b->chr_inc;
                float dr = fx.chr_drift + b->chr_drift_inc;
                float s0, s90, s180, s270, drift_s;
                float d0, d1, d2, d3;
                float t0, t1, t2, t3, wl, wr_s;
                uint32_t cwr = fx.chr_wr;

                if (ph >= 1.0f) ph -= 1.0f;
                if (dr >= 1.0f) dr -= 1.0f;
                fx.chr_ph = ph;
                fx.chr_drift = dr;

                /* Feed input + subtle Halo cross-feedback into stereo BBD delay lines */
                chr_l[cwr] = sig_l + fx.chr_fb_r * b->chr_fb;
                chr_r[cwr] = sig_r + fx.chr_fb_l * b->chr_fb;

                /* 4 quadrature smooth sinusoidal phases + organic drift */
                drift_s = ks_sin01(dr) * (b->chr_depth * 0.28f);
                s0   = ks_sin01(ph);
                s90  = ks_sin01(ph + 0.25f);
                s180 = -s0;
                s270 = -s90;

                if (cmode == KS_CHR_ENSEM) {
                    /* Solina Italian string ensemble: add gentle fast liquid shimmer */
                    float sh = ks_sin01(dr * 3.0f) * (b->chr_depth * 0.22f);
                    d0 = b->chr_base_ms + b->chr_depth * s0   + sh;
                    d1 = b->chr_base_ms + b->chr_depth * s90  - sh;
                    d2 = b->chr_base_ms + b->chr_depth * s180 + drift_s;
                    d3 = b->chr_base_ms + b->chr_depth * s270 - drift_s;
                } else {
                    d0 = b->chr_base_ms + b->chr_depth * s0   + drift_s;
                    d1 = b->chr_base_ms + b->chr_depth * s90  - drift_s;
                    d2 = b->chr_base_ms + b->chr_depth * s180 - drift_s;
                    d3 = b->chr_base_ms + b->chr_depth * s270 + drift_s;
                }

                t0 = ring_read_f(chr_l, CHR_MASK, cwr, d0);
                t1 = ring_read_f(chr_r, CHR_MASK, cwr, d1);
                t2 = ring_read_f(chr_l, CHR_MASK, cwr, d2);
                t3 = ring_read_f(chr_r, CHR_MASK, cwr, d3);

                /* Cross-coupled holographic 3D stereo image (mono-compatible!) */
                if (cmode == KS_CHR_JUNO) {
                    wl   = (t0 * 0.62f + t1 * 0.38f);
                    wr_s = (t3 * 0.62f + t2 * 0.38f);
                } else {
                    wl   = (t0 + t2) * 0.38f + (t1 - t3) * 0.26f;
                    wr_s = (t1 + t3) * 0.38f + (t2 - t0) * 0.26f;
                }

                /* Warm analog BBD silk smoothing filter (~7.5 kHz) + gentle glow */
                fx.chr_lpf_l += (wl   - fx.chr_lpf_l) * 0.58f;
                fx.chr_lpf_r += (wr_s - fx.chr_lpf_r) * 0.58f;
                fx.chr_fb_l = ks_tanh(fx.chr_lpf_l);
                fx.chr_fb_r = ks_tanh(fx.chr_lpf_r);

                fx.chr_wr = (cwr + 1u) & CHR_MASK;

                /* Equal-power-leaning lush wet/dry blend */
                dry_l = sig_l * (1.0f - b->chr_mix * 0.38f) + fx.chr_lpf_l * b->chr_mix;
                dry_r = sig_r * (1.0f - b->chr_mix * 0.38f) + fx.chr_lpf_r * b->chr_mix;
            }
        }

        /* ========== 3. STEREO PING-PONG TAPE DELAY ========== */
        {
            float d_in_l = dry_l;
            float d_in_r = dry_r;

            /* Smooth delay time to avoid zipper noise when turning TIME knob */
            fx.dly_time_sm += (b->dly_tgt - fx.dly_time_sm) * 0.0008f;

            if (b->dly_mix > 0.002f || b->dly_fb > 0.01f) {
                uint32_t dwr = fx.dly_wr;
                int32_t di = (int32_t)fx.dly_time_sm;
                float frac = fx.dly_time_sm - (float)di;
                /* Slight 0.75x right-channel offset for natural musical ping-pong bounce */
                int32_t di_r = (di * 3) >> 2;
                uint32_t r0l = (dwr - (uint32_t)di) & DLY_MASK;
                uint32_t r1l = (r0l - 1u) & DLY_MASK;
                uint32_t r0r = (dwr - (uint32_t)di_r) & DLY_MASK;
                uint32_t r1r = (r0r - 1u) & DLY_MASK;

                float dl = ((float)dly_l[r0l] + ((float)dly_l[r1l] - (float)dly_l[r0l]) * frac) * (1.0f / 32768.0f);
                float dr = ((float)dly_r[r0r] + ((float)dly_r[r1r] - (float)dly_r[r0r]) * frac) * (1.0f / 32768.0f);

                /* Analog tape tone damping inside feedback loop */
                fx.dly_lp_l += (dl - fx.dly_lp_l) * b->dly_tone;
                fx.dly_lp_r += (dr - fx.dly_lp_r) * b->dly_tone;

                /* Ping-pong cross-feedback with soft tape saturation */
                {
                    float wl = ks_tanh((d_in_l + fx.dly_lp_r * b->dly_fb) * 0.92f);
                    float wr_v = ks_tanh((d_in_r + fx.dly_lp_l * b->dly_fb) * 0.92f);
                    int32_t il = (int32_t)(wl * 32000.0f);
                    int32_t ir = (int32_t)(wr_v * 32000.0f);
                    if (il > 32767) il = 32767; else if (il < -32768) il = -32768;
                    if (ir > 32767) ir = 32767; else if (ir < -32768) ir = -32768;
                    dly_l[dwr] = (int16_t)il;
                    dly_r[dwr] = (int16_t)ir;
                }
                fx.dly_wr = (dwr + 1u) & DLY_MASK;

                dry_l += fx.dly_lp_l * b->dly_mix;
                dry_r += fx.dly_lp_r * b->dly_mix;
            }
        }

        /* ========== 4. DATTORRO MODULATED STEREO PLATE / HALL REVERB ========== */
        {
            float out_l = dry_l;
            float out_r = dry_r;

            if (b->rev_mix > 0.002f) {
                float mono_in = (dry_l + dry_r) * 0.38f;
                float diff, tl, tr, rl, rr, mod_s;

                /* 4 cascaded input allpass diffusers -> instant grain-free velvet */
                diff = rv_allpass(rv_ap1, RV_AP1, &fx.p_ap1, mono_in, 0.72f);
                diff = rv_allpass(rv_ap2, RV_AP2, &fx.p_ap2, diff,    0.72f);
                diff = rv_allpass(rv_ap3, RV_AP3, &fx.p_ap3, diff,    0.62f);
                diff = rv_allpass(rv_ap4, RV_AP4, &fx.p_ap4, diff,    0.62f);

                /* Slow tank LFO modulation eliminates metallic ringing on long tails */
                fx.rv_lfo_ph += 0.65f * KS_INV_SR;
                if (fx.rv_lfo_ph >= 1.0f) fx.rv_lfo_ph -= 1.0f;
                mod_s = ks_sin01(fx.rv_lfo_ph) * b->rev_mod;

                /* Left tank (fed by diffused input + Right tank decay) */
                {
                    float x = diff + fx.rv_tank_r * b->rev_decay;
                    /* Modulated allpass tap */
                    uint32_t p = fx.p_la1;
                    int32_t m_off = (int32_t)(16.0f + mod_s);
                    uint32_t rp = p + RV_LA1 - (uint32_t)m_off;
                    if (rp >= RV_LA1) rp -= RV_LA1;
                    float d = rv_la1[rp];
                    float v1 = x + 0.65f * d;
                    float y1 = d - 0.65f * v1;
                    rv_la1[p] = v1;
                    if (++p >= RV_LA1) p = 0u;
                    fx.p_la1 = p;

                    /* Tank delay 1 + damping low-pass */
                    p = fx.p_ld1;
                    d = rv_ld1[p];
                    rv_ld1[p] = y1;
                    if (++p >= RV_LD1) p = 0u;
                    fx.p_ld1 = p;

                    fx.rv_lp_l += (d - fx.rv_lp_l) * b->rev_damp;
                    y1 = rv_allpass(rv_la2, RV_LA2, &fx.p_la2, fx.rv_lp_l * b->rev_decay, 0.50f);

                    /* Tank delay 2 */
                    p = fx.p_ld2;
                    tl = rv_ld2[p];
                    rv_ld2[p] = y1;
                    if (++p >= RV_LD2) p = 0u;
                    fx.p_ld2 = p;
                    fx.rv_tank_l = tl;
                }

                /* Right tank (fed by diffused input + Left tank decay) */
                {
                    float x = diff + fx.rv_tank_l * b->rev_decay;
                    uint32_t p = fx.p_ra1;
                    int32_t m_off = (int32_t)(16.0f - mod_s);
                    uint32_t rp = p + RV_RA1 - (uint32_t)m_off;
                    if (rp >= RV_RA1) rp -= RV_RA1;
                    float d = rv_ra1[rp];
                    float v1 = x + 0.65f * d;
                    float y1 = d - 0.65f * v1;
                    rv_ra1[p] = v1;
                    if (++p >= RV_RA1) p = 0u;
                    fx.p_ra1 = p;

                    p = fx.p_rd1;
                    d = rv_rd1[p];
                    rv_rd1[p] = y1;
                    if (++p >= RV_RD1) p = 0u;
                    fx.p_rd1 = p;

                    fx.rv_lp_r += (d - fx.rv_lp_r) * b->rev_damp;
                    y1 = rv_allpass(rv_ra2, RV_RA2, &fx.p_ra2, fx.rv_lp_r * b->rev_decay, 0.50f);

                    p = fx.p_rd2;
                    tr = rv_rd2[p];
                    rv_rd2[p] = y1;
                    if (++p >= RV_RD2) p = 0u;
                    fx.p_rd2 = p;
                    fx.rv_tank_r = tr;
                }

                /* Multi-tap decorrelated stereo hall output */
                rl = (fx.rv_lp_l * 0.55f + tr * 0.45f - fx.rv_lp_r * 0.22f);
                rr = (fx.rv_lp_r * 0.55f + tl * 0.45f - fx.rv_lp_l * 0.22f);

                out_l = dry_l * (1.0f - b->rev_mix * 0.35f) + rl * b->rev_mix * 1.15f;
                out_r = dry_r * (1.0f - b->rev_mix * 0.35f) + rr * b->rev_mix * 1.15f;

                {
                    float af = (rl < 0.0f ? -rl : rl) + (rr < 0.0f ? -rr : rr);
                    if (af > fx_peak) fx_peak = af;
                }
            }

            /* Master soft saturation limiter + click-free MASTER knob */
            gnow += (gtgt - gnow) * 0.004f;
            out_l = ks_tanh(out_l * 0.92f) * gnow;
            out_r = ks_tanh(out_r * 0.92f) * gnow;

            lr[2u * i]      = (int32_t)out_l;
            lr[2u * i + 1u] = (int32_t)out_r;
        }
    }

    rng_state = rng;
    gain_now = gnow;
    {
        int32_t fl = (int32_t)(fx_peak * 220.0f);
        meter.fx_level = (uint8_t)(fl > 255 ? 255 : fl);
    }
}

/* ----------------------------------------------------- control-rate helpers --- */

static float ks_curve_vel(uint8_t vel)
{
    float v = (float)vel * (1.0f / 127.0f);
    if (cfg_vel_curve == 0u) return fm_sqrtf(v);
    if (cfg_vel_curve == 2u) return v * v;
    return v;
}

static uint32_t ks_find_voice(int32_t note)
{
    uint32_t i, best = 0u, oldest = 0xFFFFFFFFu;
    for (i = 0; i < LYRA_VOICES; i++)
        if (!voices[i].active)
            return i;
    for (i = 0; i < LYRA_VOICES; i++) {
        if (!voices[i].gate && voices[i].age < oldest) {
            oldest = voices[i].age;
            best = i;
        }
    }
    if (oldest != 0xFFFFFFFFu)
        return best;
    for (i = 0; i < LYRA_VOICES; i++) {
        if (voices[i].note == note)
            return i;
    }
    for (i = 0; i < LYRA_VOICES; i++) {
        if (voices[i].age < oldest) {
            oldest = voices[i].age;
            best = i;
        }
    }
    return best;
}

static void ks_trigger_voice(uint32_t idx, int32_t note, uint8_t vel, int legato, uint8_t course_b)
{
    ks_voice_t *vc = &voices[idx];
    float f0, d_est, tone_v;
    uint32_t i;

    vc->note = note;
    vc->age = voice_clock++;
    vc->gate = 1u;
    vc->held = 1u;
    vc->vel = vel ? vel : 1u;
    vc->vel_f = ks_curve_vel(vc->vel);
    vc->prs = 0u;
    vc->course_b = course_b;
    vc->pitch_tgt = (float)note + (course_b ? 0.09f : 0.0f); /* +9c 12-string chorus pair */

    if (!vc->active || !legato) {
        vc->pitch_cur = vc->pitch_tgt;
        /* Gently damp previous string energy on voice steal (no click!) */
        for (i = 0; i < KS_BUF_LEN; i++)
            ks_buf[idx][i] *= 0.12f;
        for (i = 0; i < 64u; i++)
            vc->pick_buf[i] = 0.0f;
        vc->lp_prev = 0.0f;
        vc->damp_z = 0.0f;
        vc->stiff_x1 = vc->stiff_y1 = 0.0f;
        vc->dc_x1 = vc->dc_y1 = 0.0f;
        vc->exc_lp = 0.0f;
        vc->bow_env = 0.0f;
    }

    /* Size exciter burst to ~1.1 periods of the target pitch (clamped 28..420 samples) */
    f0 = 440.0f * fm_exp2f((vc->pitch_tgt - 69.0f) * (1.0f / 12.0f));
    d_est = fm_clampf(KS_SR / fm_maxf(f0, 28.0f), 20.0f, 1600.0f);
    if (cur_preset.exc_type == KS_EXC_MALLET)
        vc->exc_total = (uint32_t)fm_clampf(d_est * 0.65f, 24.0f, 180.0f);
    else if (cur_preset.exc_type == KS_EXC_METAL)
        vc->exc_total = (uint32_t)fm_clampf(d_est * 0.85f, 24.0f, 220.0f);
    else if (cur_preset.exc_type == KS_EXC_FINGER)
        vc->exc_total = (uint32_t)fm_clampf(d_est * 1.25f, 40.0f, 420.0f);
    else
        vc->exc_total = (uint32_t)fm_clampf(d_est * 1.05f, 32.0f, 360.0f);

    vc->exc_rem = (cur_preset.exc_type == KS_EXC_BOW || cur_preset.exc_type == KS_EXC_BREATH)
                ? 0u : vc->exc_total;

    /* Pluck position comb offset (1..56 samples) */
    {
        float pf = 0.04f + (float)cur_preset.pick_pos * 0.0046f; /* 4%..50% of string */
        uint32_t po = (uint32_t)(d_est * pf);
        if (po < 1u) po = 1u;
        if (po > 58u) po = 58u;
        vc->pick_off = po;
    }

    /* Velocity-coupled exciter brightness */
    tone_v = fm_clampf((float)cur_preset.exc_tone * 0.01f
                       + (vc->vel_f - 0.5f) * ((float)cur_preset.vel_tone * 0.0085f), 0.05f, 1.0f);
    vc->exc_tone_a = 0.06f + tone_v * tone_v * 0.90f;
    vc->exc_amp = (0.28f + 0.72f * vc->vel_f) * (course_b ? 0.72f : 0.92f);
    vc->env_rms = 0.45f * vc->vel_f;
    vc->active = 1u;
}

/* Expressive harp / plucked arpeggio audition demo (PLAY) */
static void ks_demo_step(uint32_t n)
{
    /* Dreamy acoustic arpeggio (Dmaj9 - Bm7 - Gmaj7 - A6) */
    static const int8_t NOTES[16] = {
        50, 57, 62, 66, 69, 73, 69, 66,
        47, 54, 59, 62, 66, 69, 66, 62
    };
    static const uint8_t VELS[16] = {
        104, 78, 88, 96, 110, 84, 72, 90,
        102, 76, 86, 94, 108, 80, 74, 88
    };
    const uint32_t step_len = (uint32_t)(KS_SR * 0.24f);     /* ~125 BPM 8th-note harp arp */
    const uint32_t gate_len = (uint32_t)(KS_SR * 0.21f);

    if (!demo_on)
        return;

    if (demo_samples == 0u) {
        uint32_t s = demo_step & 15u;
        int8_t nt = NOTES[s];
        if (cur_preset.cat == KS_CAT_BASS)
            nt -= 12;
        demo_last_note = nt;
        lyra_dsp_note_on(nt, VELS[s]);
    }
    demo_samples += n;
    if (demo_samples >= gate_len && demo_last_note >= 0) {
        lyra_dsp_note_off(demo_last_note);
        demo_last_note = -1;
    }
    if (demo_samples >= step_len) {
        demo_samples = 0u;
        demo_step++;
    }
}

/* --------------------------------------------------------------- public API --- */

void lyra_dsp_init(void)
{
    uint32_t i, v;
    for (v = 0; v < LYRA_VOICES; v++) {
        voices[v].note = -1;
        voices[v].active = 0u;
        voices[v].gate = 0u;
        voices[v].held = 0u;
        voices[v].wr = 0u;
        voices[v].env_rms = 0.0f;
        for (i = 0; i < KS_BUF_LEN; i++)
            ks_buf[v][i] = 0.0f;
    }
    for (i = 0; i < CHR_LEN; i++) { chr_l[i] = 0.0f; chr_r[i] = 0.0f; }
    for (i = 0; i < DLY_LEN; i++) { dly_l[i] = 0; dly_r[i] = 0; }
    for (i = 0; i < RV_AP1; i++) rv_ap1[i] = 0.0f;
    for (i = 0; i < RV_AP2; i++) rv_ap2[i] = 0.0f;
    for (i = 0; i < RV_AP3; i++) rv_ap3[i] = 0.0f;
    for (i = 0; i < RV_AP4; i++) rv_ap4[i] = 0.0f;
    for (i = 0; i < RV_LA1; i++) rv_la1[i] = 0.0f;
    for (i = 0; i < RV_LD1; i++) rv_ld1[i] = 0.0f;
    for (i = 0; i < RV_LA2; i++) rv_la2[i] = 0.0f;
    for (i = 0; i < RV_LD2; i++) rv_ld2[i] = 0.0f;
    for (i = 0; i < RV_RA1; i++) rv_ra1[i] = 0.0f;
    for (i = 0; i < RV_RD1; i++) rv_rd1[i] = 0.0f;
    for (i = 0; i < RV_RA2; i++) rv_ra2[i] = 0.0f;
    for (i = 0; i < RV_RD2; i++) rv_rd2[i] = 0.0f;

    fx.chr_wr = 0u;
    fx.chr_ph = 0.0f;
    fx.chr_drift = 0.25f;
    fx.chr_lpf_l = fx.chr_lpf_r = 0.0f;
    fx.chr_fb_l = fx.chr_fb_r = 0.0f;
    fx.dly_wr = 0u;
    fx.dly_lp_l = fx.dly_lp_r = 0.0f;
    fx.dly_time_sm = 11000.0f;
    fx.p_ap1 = fx.p_ap2 = fx.p_ap3 = fx.p_ap4 = 0u;
    fx.p_la1 = fx.p_ld1 = fx.p_la2 = fx.p_ld2 = 0u;
    fx.p_ra1 = fx.p_rd1 = fx.p_ra2 = fx.p_rd2 = 0u;
    fx.rv_lp_l = fx.rv_lp_r = 0.0f;
    fx.rv_tank_l = fx.rv_tank_r = 0.0f;
    fx.rv_lfo_ph = 0.0f;
    fx.body_lp1_l = fx.body_lp2_l = 0.0f;
    fx.body_lp1_r = fx.body_lp2_r = 0.0f;

    gain_now = 0.0f;
    ctrl_bend = 0.0f;
    ctrl_mod = 0.0f;
    ctrl_cprs = 0.0f;
    ctrl_sustain = 0u;
    demo_on = 0u;
}

void lyra_dsp_set_preset(const lyra_preset_t *p)
{
    cur_preset = *p;
}

void lyra_dsp_set_global(uint8_t bend_range, uint8_t vel_curve)
{
    cfg_bend_range = bend_range > 12u ? 12u : bend_range;
    cfg_vel_curve = vel_curve > 2u ? 1u : vel_curve;
}

void lyra_dsp_note_on(int32_t note, uint8_t vel)
{
    if (note < 24 || note > 108)
        return;
    if (vel == 0u) {
        lyra_dsp_note_off(note);
        return;
    }

    if (cur_preset.voice_mode == KS_MODE_MONO) {
        int leg = (mono_last_note >= 0 && voices[0].gate);
        mono_last_note = note;
        ks_trigger_voice(0u, note, vel, leg, 0u);
    } else if (cur_preset.voice_mode == KS_MODE_12STR) {
        /* Allocate a 2-string chorus/octave course pair */
        uint32_t v1 = ks_find_voice(note);
        uint32_t v2;
        ks_trigger_voice(v1, note, vel, 0, 0u);
        v2 = ks_find_voice(note + 1000);
        if (v2 == v1) v2 = (v1 + 1u) % LYRA_VOICES;
        ks_trigger_voice(v2, note, vel, 0, 1u);
    } else {
        uint32_t idx = ks_find_voice(note);
        ks_trigger_voice(idx, note, vel, 0, 0u);
    }
}

void lyra_dsp_note_off(int32_t note)
{
    uint32_t i;
    if (cur_preset.voice_mode == KS_MODE_MONO) {
        if (note != mono_last_note)
            return;
        mono_last_note = -1;
        voices[0].held = 0u;
        if (!ctrl_sustain)
            voices[0].gate = 0u;
        return;
    }
    for (i = 0; i < LYRA_VOICES; i++) {
        if (voices[i].active && voices[i].note == note && voices[i].held) {
            voices[i].held = 0u;
            if (!ctrl_sustain)
                voices[i].gate = 0u;
        }
    }
}

void lyra_dsp_poly_pressure(int32_t note, uint8_t prs)
{
    uint32_t i;
    for (i = 0; i < LYRA_VOICES; i++)
        if (voices[i].active && voices[i].note == note)
            voices[i].prs = prs;
}

void lyra_dsp_channel_pressure(uint8_t prs) { ctrl_cprs = (float)prs * (1.0f / 127.0f); }
void lyra_dsp_pitch_bend(int32_t bend14)    { ctrl_bend = fm_clampf((float)bend14 * (1.0f / 8192.0f), -1.0f, 1.0f); }
void lyra_dsp_mod_wheel(uint8_t val)        { ctrl_mod  = (float)(val & 0x7Fu) * (1.0f / 127.0f); }

void lyra_dsp_sustain(uint8_t down)
{
    uint32_t i;
    ctrl_sustain = down ? 1u : 0u;
    if (!ctrl_sustain) {
        for (i = 0; i < LYRA_VOICES; i++)
            if (voices[i].active && voices[i].gate && !voices[i].held)
                voices[i].gate = 0u;
    }
}

void lyra_dsp_all_notes_off(void)
{
    uint32_t i;
    ctrl_sustain = 0u;
    mono_last_note = -1;
    for (i = 0; i < LYRA_VOICES; i++) {
        voices[i].gate = 0u;
        voices[i].held = 0u;
    }
}

void lyra_dsp_panic(void)
{
    uint32_t i, v;
    demo_on = 0u;
    ctrl_sustain = 0u;
    mono_last_note = -1;
    for (v = 0; v < LYRA_VOICES; v++) {
        voices[v].active = 0u;
        voices[v].gate = 0u;
        voices[v].held = 0u;
        voices[v].env_rms = 0.0f;
        for (i = 0; i < KS_BUF_LEN; i++)
            ks_buf[v][i] = 0.0f;
    }
    gain_now = 0.0f;
}

void lyra_dsp_demo_toggle(int on)
{
    if (on && !demo_on) {
        demo_on = 1u;
        demo_samples = 0u;
        demo_step = 0u;
        demo_last_note = -1;
    } else if (!on && demo_on) {
        demo_on = 0u;
        if (demo_last_note >= 0) {
            lyra_dsp_note_off(demo_last_note);
            demo_last_note = -1;
        }
    }
}

int  lyra_dsp_demo_running(void)     { return (int)demo_on; }
void lyra_dsp_get_meter(lyra_meter_t *m) { *m = meter; }

void lyra_dsp_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    lyra_block_t blk;
    float dt_blk = (float)n * KS_INV_SR;
    float vib_hz = 0.8f + (float)cur_preset.vib_rate * 0.075f;
    float vib_val;
    float bend_semi = ctrl_bend * (float)cfg_bend_range;
    float spread_amt = (float)cur_preset.spread * 0.01f;
    float damp_norm = (float)cur_preset.damp * 0.01f;
    float ks_blend = fm_clampf(damp_norm * 0.92f, 0.0f, 0.50f);
    float damp_a = damp_norm > 0.54f ? (damp_norm - 0.54f) * 0.92f : 0.0f;
    float tau_lp = ks_blend + (damp_a / (1.0f - damp_a));
    float stiff_d = (float)cur_preset.stiff * 0.0052f;
    float rt60_hold = 0.18f * fm_exp2f((float)cur_preset.decay * 0.063f);   /* 0.18 s .. 14.2 s */
    float rel_norm = (float)cur_preset.release * 0.01f;
    float rt60_rel = 0.045f + rel_norm * rel_norm * (rt60_hold - 0.045f);
    uint32_t v, active_cnt = 0u;

    if (demo_on)
        ks_demo_step(n);

    /* Advance vibrato LFO */
    vib_ph += vib_hz * dt_blk;
    if (vib_ph >= 1.0f) vib_ph -= fm_floorf(vib_ph);
    vib_val = fm_sin_turns(vib_ph);

    /* Flush FX filter states against denormals */
    fx.chr_lpf_l = fm_flush(fx.chr_lpf_l);
    fx.chr_lpf_r = fm_flush(fx.chr_lpf_r);
    fx.chr_fb_l  = fm_flush(fx.chr_fb_l);
    fx.chr_fb_r  = fm_flush(fx.chr_fb_r);
    fx.dly_lp_l  = fm_flush(fx.dly_lp_l);
    fx.dly_lp_r  = fm_flush(fx.dly_lp_r);
    fx.rv_lp_l   = fm_flush(fx.rv_lp_l);
    fx.rv_lp_r   = fm_flush(fx.rv_lp_r);
    fx.rv_tank_l = fm_flush(fx.rv_tank_l);
    fx.rv_tank_r = fm_flush(fx.rv_tank_r);

    for (v = 0; v < LYRA_VOICES; v++) {
        ks_voice_t *vc = &voices[v];
        float prs_f, vib_semi, note_f, f0, d_len, rt60, fb, pan;

        vc->damp_z = fm_flush(vc->damp_z);
        vc->stiff_y1 = fm_flush(vc->stiff_y1);
        vc->dc_y1 = fm_flush(vc->dc_y1);

        if (!vc->active) {
            meter.level[v] = 0u;
            meter.note[v] = -1;
            continue;
        }
        active_cnt++;

        /* Smooth legato glide in MONO mode */
        if (cur_preset.voice_mode == KS_MODE_MONO)
            vc->pitch_cur += (vc->pitch_tgt - vc->pitch_cur) * 0.22f;
        else
            vc->pitch_cur = vc->pitch_tgt;

        prs_f = fm_maxf((float)vc->prs * (1.0f / 127.0f), ctrl_cprs);
        vib_semi = vib_val * (((float)cur_preset.vib_depth * 0.0085f) + ctrl_mod * 0.45f + prs_f * 0.35f);
        note_f = vc->pitch_cur + bend_semi + vib_semi;
        f0 = 440.0f * fm_exp2f((note_f - 69.0f) * (1.0f / 12.0f));
        d_len = fm_clampf((KS_SR / fm_maxf(f0, 24.0f)) - tau_lp - (stiff_d * 0.65f), 4.0f, (float)(KS_BUF_LEN - 4u));

        /* Frequency-calibrated feedback decay (balanced across all octaves) */
        rt60 = vc->gate ? rt60_hold : rt60_rel;
        if (cur_preset.decay >= 99u && vc->gate)
            fb = 0.9994f;
        else
            fb = fm_clampf(fm_exp2f(-9.9658f / fm_maxf(rt60 * f0, 0.25f)), 0.72f, 0.9992f);

        vc->delay_len = d_len;
        vc->fb_gain   = fb;
        vc->ks_blend  = ks_blend;
        vc->damp_a    = damp_a;
        vc->stiff_d   = stiff_d;

        pan = VOICE_PAN[v] * spread_amt;
        vc->pan_l = 0.65f * (1.0f - pan * 0.55f);
        vc->pan_r = 0.65f * (1.0f + pan * 0.55f);

        {
            int32_t lv = (int32_t)(vc->env_rms * 520.0f);
            meter.level[v] = (uint8_t)(lv > 255 ? 255 : lv);
            meter.note[v] = (int8_t)vc->note;
        }
    }
    meter.active_count = (uint8_t)active_cnt;

    /* Prepare FX block parameters */
    blk.n = n;
    blk.exc_type = cur_preset.exc_type;
    blk.chr_mode = cur_preset.chr_mode;
    blk.body_amt = (float)cur_preset.body * 0.0055f;
    blk.master_tgt = (float)master_q12 * (1.0f / 4096.0f) * 8150000.0f;

    /* Lush Quad-Phase Stereo Chorus tuning */
    {
        float rate_hz = 0.12f * fm_exp2f((float)cur_preset.chr_rate * 0.049f); /* 0.12 .. 3.6 Hz */
        float depth_norm = (float)cur_preset.chr_depth * 0.01f;
        blk.chr_inc = rate_hz * KS_INV_SR;
        blk.chr_drift_inc = (rate_hz * 0.37f) * KS_INV_SR;
        blk.chr_mix = (float)cur_preset.chr_mix * 0.0085f;

        if (cur_preset.chr_mode == KS_CHR_SILK) {
            /* Dimension-D warm wide zero-wobble liquid stereo */
            blk.chr_base_ms = 420.0f;                       /* ~9.5 ms */
            blk.chr_depth   = 32.0f + depth_norm * 135.0f;
            blk.chr_fb      = 0.06f;
        } else if (cur_preset.chr_mode == KS_CHR_JUNO) {
            /* Classic 1984 Juno dual-BBD lush sweep */
            blk.chr_base_ms = 310.0f;                       /* ~7.0 ms */
            blk.chr_depth   = 45.0f + depth_norm * 190.0f;
            blk.chr_fb      = 0.04f;
        } else if (cur_preset.chr_mode == KS_CHR_ENSEM) {
            /* Italian Solina triple-phase string ensemble */
            blk.chr_base_ms = 480.0f;                       /* ~10.9 ms */
            blk.chr_depth   = 40.0f + depth_norm * 165.0f;
            blk.chr_fb      = 0.10f;
        } else {                                            /* KS_CHR_HALO */
            /* Boutique ambient micro-pitch cross-fed stereo halo */
            blk.chr_base_ms = 760.0f;                       /* ~17.2 ms */
            blk.chr_depth   = 55.0f + depth_norm * 240.0f;
            blk.chr_fb      = 0.22f * depth_norm;
        }
    }

    /* Stereo Ping-Pong Tape Delay */
    blk.dly_tgt  = 1980.0f + (float)cur_preset.dly_time * 298.0f; /* 45 ms .. 720 ms */
    blk.dly_fb   = (float)cur_preset.dly_fb * 0.0088f;            /* 0 .. 88% */
    blk.dly_tone = 0.08f + (float)cur_preset.dly_tone * 0.0088f;
    blk.dly_mix  = (float)cur_preset.dly_mix * 0.0072f;

    /* Dattorro Modulated Stereo Reverb */
    {
        float sz = (float)cur_preset.rev_size * 0.01f;
        blk.rev_decay = 0.35f + sz * 0.59f;                 /* 0.35 room .. 0.94 vast cathedral */
        blk.rev_damp  = 0.92f - (float)cur_preset.rev_damp * 0.0076f;
        blk.rev_mod   = (float)cur_preset.rev_mod * 0.14f;  /* 0 .. 14 samples tank shimmer */
        blk.rev_mix   = (float)cur_preset.rev_mix * 0.0085f;
    }

    /* Execute hot SRAM audio core via PLAT_FAR */
    PLAT_FAR(lyra_dsp_loop)(lr, &blk);
}
