/* SPDX-License-Identifier: MPL-2.0 */
/* LYRA-KS DSP engine interface:
 *   - 6-voice polyphonic Extended Karplus-Strong physical modeling synthesizer
 *   - 6 exciters (Pick, Finger, Mallet, Metal, Bow, Breath) + Pick Position comb
 *   - Fractional-delay tuned string loop with damping, stiffness dispersion, body resonance
 *   - 4-mode quad-phase stereo analog Chorus (Silk, Juno, Ensemble, Halo)
 *   - Stereo ping-pong tape Delay with damped feedback
 *   - Dattorro-inspired 4-diffuser modulated stereo Plate/Hall Reverb */
#pragma once
#include <stdint.h>

#define LYRA_VOICES   6u
#define LYRA_NPRESETS 64u       /* 00..63 total saveable slots */
#define LYRA_NFACTORY 36u       /* 00..35 factory voiced presets (>= 32) */

/* Exciter types */
enum {
    KS_EXC_PICK = 0,            /* bright plectrum burst */
    KS_EXC_FINGER,              /* warm nylon / thumb pluck */
    KS_EXC_MALLET,              /* soft woody marimba / kalimba impulse */
    KS_EXC_METAL,               /* crisp metallic chime / harpsichord / koto */
    KS_EXC_BOW,                 /* continuous bowed string excitation while held */
    KS_EXC_BREATH               /* airy blown-string / aeolian harp */
};

/* Voice allocation modes */
enum {
    KS_MODE_POLY6 = 0,          /* 6-voice polyphonic */
    KS_MODE_12STR,              /* 3-note 12-string double-course pairs (detuned/octave) */
    KS_MODE_MONO                /* legato mono with expressive glide */
};

/* Lush stereo chorus modes */
enum {
    KS_CHR_SILK = 0,            /* Dimension-D ultra-wide zero-wobble liquid silk */
    KS_CHR_JUNO,                /* classic lush dual-BBD 80s chorus */
    KS_CHR_ENSEM,               /* Solina triple-phase rich string ensemble */
    KS_CHR_HALO                 /* holographic cross-fed shimmer detune cloud */
};

/* Preset categories (shown as pill badge on HOME) */
enum {
    KS_CAT_PLUCK = 0,
    KS_CAT_HARP,
    KS_CAT_WORLD,
    KS_CAT_MALLET,
    KS_CAT_BOWED,
    KS_CAT_KEYS,
    KS_CAT_BASS,
    KS_CAT_PAD
};

/* Preset record: exactly 40 bytes (32 presets = 1280 B -> well under 3840 B store max) */
typedef struct {
    char    name[12];           /* 11 ASCII chars + NUL */
    uint8_t cat;                /* KS_CAT_* (0..7) */
    /* String & Exciter */
    uint8_t exc_type;           /* KS_EXC_* (0..5) */
    uint8_t pick_pos;           /* 0..100 (bridge -> middle of string) */
    uint8_t exc_tone;           /* 0..100 exciter brightness */
    uint8_t decay;              /* 0..100 string sustain length */
    uint8_t damp;               /* 0..100 loop high-frequency damping */
    uint8_t stiff;              /* 0..100 allpass dispersion stiffness */
    uint8_t body;               /* 0..100 wooden body warmth resonance */
    uint8_t release;            /* 0..100 mute on release (0=palm mute, 100=free ring) */
    /* Voice & Expression */
    uint8_t voice_mode;         /* KS_MODE_* (0..2) */
    uint8_t vib_rate;           /* 0..100 vibrato rate */
    uint8_t vib_depth;          /* 0..100 vibrato depth */
    uint8_t spread;             /* 0..100 stereo voice pan spread */
    uint8_t vel_tone;           /* 0..100 velocity -> pluck brightness */
    /* Lush Quad-Phase Stereo Chorus */
    uint8_t chr_mode;           /* KS_CHR_* (0..3) */
    uint8_t chr_depth;          /* 0..100 */
    uint8_t chr_rate;           /* 0..100 */
    uint8_t chr_mix;            /* 0..100 */
    /* Stereo Ping-Pong Tape Delay */
    uint8_t dly_time;           /* 0..100 (45 ms .. 720 ms) */
    uint8_t dly_fb;             /* 0..100 (0 .. 90% feedback) */
    uint8_t dly_tone;           /* 0..100 (tape damping) */
    uint8_t dly_mix;            /* 0..100 */
    /* Dattorro Modulated Stereo Reverb */
    uint8_t rev_size;           /* 0..100 (room -> cathedral) */
    uint8_t rev_damp;           /* 0..100 (bright plate -> warm hall) */
    uint8_t rev_mod;            /* 0..100 (tank modulation shimmer) */
    uint8_t rev_mix;            /* 0..100 */
    uint8_t rsv[2];             /* reserved padding -> 40 bytes exact */
} lyra_preset_t;

_Static_assert(sizeof(lyra_preset_t) == 40u, "lyra_preset_t size check");

/* Voice telemetry exported to UI */
typedef struct {
    uint8_t level[LYRA_VOICES];     /* 0..255 instantaneous string energy per voice */
    int8_t  note[LYRA_VOICES];      /* MIDI note or -1 */
    uint8_t active_count;           /* sounding strings (0..6) */
    uint8_t fx_level;               /* 0..255 FX tail energy */
} lyra_meter_t;

/* Real-time DSP engine API (dsp/lyra_dsp.c, compiled at -O2) */
void lyra_dsp_init(void);
void lyra_dsp_set_preset(const lyra_preset_t *p);
void lyra_dsp_set_global(uint8_t bend_range, uint8_t vel_curve);
void lyra_dsp_note_on(int32_t note, uint8_t vel);
void lyra_dsp_note_off(int32_t note);
void lyra_dsp_poly_pressure(int32_t note, uint8_t prs);
void lyra_dsp_channel_pressure(uint8_t prs);
void lyra_dsp_pitch_bend(int32_t bend14);
void lyra_dsp_mod_wheel(uint8_t val);
void lyra_dsp_sustain(uint8_t down);
void lyra_dsp_all_notes_off(void);
void lyra_dsp_panic(void);
void lyra_dsp_demo_toggle(int on);
int  lyra_dsp_demo_running(void);
void lyra_dsp_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void lyra_dsp_get_meter(lyra_meter_t *m);
