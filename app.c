/* SPDX-License-Identifier: MPL-2.0 */
/* LYRA-KS: Polyphonic Karplus-Strong Synthesizer for M-VAVE FM-1 (built on fm1-base).
 *
 * Easy-to-learn visual interface:
 *   - Warm acoustic espresso, gold amber, emerald, and sky-blue FX accents
 *   - Persistent bottom tab bar shows where you are at all times: HOME / STR / CHR / DLY / REV
 *   - Animated 6-string vibrating harp display on HOME + live FX visualizers on CHR/DLY/REV
 *   - 64 saveable preset slots (00..35 factory, 36..63 user) with built-in 2-step save & naming
 *   - Full USB-MIDI, TRS MIDI IN, BLE-MIDI (own stack), USB Audio, velocity + pressure, and CC control */

#include "fastmath.h"
#include "lyra_dsp.h"
#include "lyra_presets.h"

/* ----------------------------------------------------- warm acoustic palette */
#define LY_BG       RGB(16, 13, 11)      /* deep acoustic espresso */
#define LY_CARD     RGB(28, 23, 19)      /* warm walnut card */
#define LY_CARD_HI  RGB(48, 38, 26)      /* highlighted active card */
#define LY_BORDER   RGB(64, 52, 40)      /* soft brass border */
#define LY_GOLD     RGB(246, 186, 72)    /* signature acoustic gold */
#define LY_AMBER    RGB(255, 138, 56)    /* warm sunset amber */
#define LY_EMERALD  RGB(84, 228, 152)    /* vibrant chorus silk green */
#define LY_SKY      RGB(98, 196, 255)    /* crisp delay sky blue */
#define LY_VIOLET   RGB(186, 138, 255)   /* lush reverb violet */
#define LY_CREAM    RGB(245, 238, 224)   /* crisp warm white text */
#define LY_MUTED    RGB(152, 138, 120)   /* gentle label tan */
#define LY_DIM      RGB(82, 72, 62)      /* subtle inactive tone */

/* -------------------------------------------------------- flash persistence --- */
#define SET_MAGIC   0x4C593031u          /* "LY01" */
#define BANK_MAGIC  0x4C594231u          /* "LYB1" */
#define BANK_HALF   32u                  /* 32 presets in Bank A (00..31), 32 in Bank B (32..63) */

typedef struct {
    uint32_t magic;
    int8_t   octave;                     /* -2 .. +2 */
    uint8_t  preset_idx;                 /* 0 .. 63 */
    uint8_t  midi_ch;                    /* 0 = OMNI, 1..16 */
    uint8_t  vel_curve;                  /* 0=SOFT, 1=NORM, 2=HARD */
    uint8_t  bend_range;                 /* 1..12 */
    uint8_t  ble_off;                    /* 0=ON, 1=OFF */
    uint8_t  rsv[2];
} ly_settings_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t rsv;
    lyra_preset_t p[BANK_HALF];
} ly_bank_t;

_Static_assert(sizeof(ly_bank_t) <= PLAT_STORE_MAX, "ly_bank_t fits in store object");

static ly_settings_t set;
static ly_bank_t bank_a PLAT_POOL;
static ly_bank_t bank_b PLAT_POOL;

static lyra_preset_t edit_p;             /* working active preset */
static lyra_preset_t saved_copy;         /* for A/B compare */
static uint8_t dirty;
static uint8_t comparing;
static uint8_t save_mode;                /* 1 while choosing save slot & name */
static uint8_t save_slot;                /* 0 .. 63 */
static uint8_t save_name_idx;            /* 0 = keep current name, 1..12 user name templates */

/* -------------------------------------------------------------- UI pages --- */
enum {
    PG_HOME = 0,
    PG_STR1,                             /* EDIT 1/2: Exciter, Pick Pos, Tone, Decay */
    PG_STR2,                             /* EDIT 2/2: Damping, Stiffness, Body, Release */
    PG_CHORUS,                           /* FX: Lush Quad-Phase Chorus (Mode, Depth, Rate, Mix) */
    PG_DELAY,                            /* SEL: Stereo Ping-Pong Tape Delay */
    PG_REVERB,                           /* ENV: Dattorro Stereo Plate/Hall Reverb */
    PG_MOD,                              /* LFO: Voice Mode, Vib Rate, Vib Depth, Spread */
    PG_GLO,                              /* GLO: MIDI Ch, Vel Curve, Bend, Vel->Tone */
    PG_COUNT
};

static const char *const PG_NAME[PG_COUNT] = {
    "HOME", "STRING 1/2", "STRING 2/2", "CHORUS", "DELAY", "REVERB", "VOICE/MOD", "GLOBAL"
};
static const char *const CAT_STR[8]    = { "PLUCK", "HARP", "WORLD", "MALLET", "BOWED", "KEYS", "BASS", "PAD" };
static const char *const EXC_STR[6]    = { "PICK", "FINGER", "MALLET", "METAL", "BOW", "BREATH" };
static const char *const VMODE_STR[3]  = { "POLY 6", "12-STR", "MONO" };
static const char *const CHR_STR[4]    = { "SILK", "JUNO", "ENSEM", "HALO" };
static const char *const VCURVE_STR[3] = { "SOFT", "NORM", "HARD" };

static const char *const USER_NAMES[13] = {
    "(KEEP)", "USER PLUCK", "USER HARP", "USER GUITR", "USER PAD",
    "USER BOWED", "USER BELL", "USER BASS", "USER KEYS", "USER CLOUD",
    "USER ECHO", "USER DREAM", "USER WORLD"
};

static struct {
    uint8_t  page;
    uint8_t  redraw;
    uint32_t keys, btn;
    uint8_t  vel[NKEYS], prs[NKEYS];
    int32_t  key_note[NKEYS];
    uint32_t rec_t;
    uint32_t turned_at[4];
    char     msg[2][24];
    uint32_t msg_until;
    uint32_t cpu_pct;
    uint32_t anim_tick;
} ui;

static volatile uint32_t midi_rx_cnt;
static volatile uint8_t  midi_pc_pending;
static volatile uint8_t  midi_pc_val;
static volatile uint8_t  midi_cc_dirty;

/* --------------------------------------------------------- string helpers --- */
static void s_cat(char *d, const char *s)
{
    while (*d) d++;
    while (*s) *d++ = *s++;
    *d = 0;
}

static void s_copy(char *d, const char *s, uint32_t max)
{
    uint32_t i;
    for (i = 0; i + 1u < max && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void s_int(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0) *b++ = '-';
    while (n) *b++ = t[--n];
    *b = 0;
}

static void s_signed(int32_t v, char *b)
{
    if (v > 0) { *b++ = '+'; s_int(v, b); }
    else s_int(v, b);
}

static void s_two(uint32_t v, char *b)
{
    b[0] = (char)('0' + (v / 10u) % 10u);
    b[1] = (char)('0' + v % 10u);
    b[2] = 0;
}

/* ------------------------------------------------------ preset persistence --- */
static lyra_preset_t *bank_ptr(uint32_t idx)
{
    if (idx < BANK_HALF)
        return &bank_a.p[idx];
    return &bank_b.p[(idx - BANK_HALF) % BANK_HALF];
}

static void init_user_slot(lyra_preset_t *dst, uint32_t idx)
{
    *dst = LYRA_FACTORY[LYRA_NFACTORY - 1u];
    dst->name[0] = 'U'; dst->name[1] = 'S'; dst->name[2] = 'E'; dst->name[3] = 'R';
    dst->name[4] = ' ';
    dst->name[5] = (char)('0' + (idx / 10u) % 10u);
    dst->name[6] = (char)('0' + idx % 10u);
    dst->name[7] = 0;
}

static void bank_defaults(void)
{
    uint32_t i;
    bank_a.magic = BANK_MAGIC; bank_a.version = 1u; bank_a.count = BANK_HALF; bank_a.rsv = 0u;
    bank_b.magic = BANK_MAGIC; bank_b.version = 1u; bank_b.count = BANK_HALF; bank_b.rsv = 0u;
    for (i = 0; i < LYRA_NPRESETS; i++) {
        if (i < LYRA_NFACTORY)
            *bank_ptr(i) = LYRA_FACTORY[i];
        else
            init_user_slot(bank_ptr(i), i);
    }
}

static void settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.octave = 0;
    set.preset_idx = 0u;
    set.midi_ch = 0u;
    set.vel_curve = 1u;
    set.bend_range = 2u;
    set.ble_off = 0u;
    set.rsv[0] = set.rsv[1] = 0u;
}

static void sanitize_preset(lyra_preset_t *p)
{
    p->name[11] = 0;
    if (p->cat > 7u) p->cat = KS_CAT_PLUCK;
    if (p->exc_type > 5u) p->exc_type = KS_EXC_PICK;
    if (p->pick_pos > 100u) p->pick_pos = 35u;
    if (p->exc_tone > 100u) p->exc_tone = 70u;
    if (p->decay > 100u) p->decay = 65u;
    if (p->damp > 100u) p->damp = 30u;
    if (p->stiff > 100u) p->stiff = 0u;
    if (p->body > 100u) p->body = 50u;
    if (p->release > 100u) p->release = 75u;
    if (p->voice_mode > 2u) p->voice_mode = KS_MODE_POLY6;
    if (p->vib_rate > 100u) p->vib_rate = 40u;
    if (p->vib_depth > 100u) p->vib_depth = 0u;
    if (p->spread > 100u) p->spread = 50u;
    if (p->vel_tone > 100u) p->vel_tone = 75u;
    if (p->chr_mode > 3u) p->chr_mode = KS_CHR_SILK;
    if (p->chr_depth > 100u) p->chr_depth = 50u;
    if (p->chr_rate > 100u) p->chr_rate = 26u;
    if (p->chr_mix > 100u) p->chr_mix = 40u;
    if (p->dly_time > 100u) p->dly_time = 40u;
    if (p->dly_fb > 100u) p->dly_fb = 30u;
    if (p->dly_tone > 100u) p->dly_tone = 60u;
    if (p->dly_mix > 100u) p->dly_mix = 0u;
    if (p->rev_size > 100u) p->rev_size = 60u;
    if (p->rev_damp > 100u) p->rev_damp = 40u;
    if (p->rev_mod > 100u) p->rev_mod = 40u;
    if (p->rev_mix > 100u) p->rev_mix = 40u;
}

static void load_preset(uint32_t idx)
{
    if (idx >= LYRA_NPRESETS) idx = 0u;
    set.preset_idx = (uint8_t)idx;
    edit_p = *bank_ptr(idx);
    sanitize_preset(&edit_p);
    saved_copy = edit_p;
    dirty = 0u;
    comparing = 0u;
    save_mode = 0u;
    lyra_dsp_set_preset(&edit_p);
    ui.redraw = 1u;
}

static void store_load_all(void)
{
    uint32_t i;
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || set.magic != SET_MAGIC
        || set.octave < -2 || set.octave > 2 || set.preset_idx >= LYRA_NPRESETS || set.midi_ch > 16u
        || set.vel_curve > 2u || set.bend_range < 1u || set.bend_range > 12u || set.ble_off > 1u) {
        settings_defaults();
    }
    bank_defaults();
    if (plat_store_load(OBJ_BANK_A, &bank_a, sizeof bank_a) != (int)sizeof bank_a
        || bank_a.magic != BANK_MAGIC || bank_a.count != BANK_HALF) {
        for (i = 0; i < BANK_HALF; i++)
            bank_a.p[i] = LYRA_FACTORY[i];
        bank_a.magic = BANK_MAGIC; bank_a.version = 1u; bank_a.count = BANK_HALF;
    }
    if (plat_store_load(OBJ_BANK_B, &bank_b, sizeof bank_b) != (int)sizeof bank_b
        || bank_b.magic != BANK_MAGIC || bank_b.count != BANK_HALF) {
        for (i = BANK_HALF; i < LYRA_NPRESETS; i++) {
            if (i < LYRA_NFACTORY)
                *bank_ptr(i) = LYRA_FACTORY[i];
            else
                init_user_slot(bank_ptr(i), i);
        }
        bank_b.magic = BANK_MAGIC; bank_b.version = 1u; bank_b.count = BANK_HALF;
    }
}

int lyra_ble_off(void) { return set.ble_off; }

/* ------------------------------------------------------------- MIDI input --- */
static void midi_in_poll(void)
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu;
        uint32_t d2 = (pkt >> 24) & 0x7Fu;
        uint32_t cmd = st & 0xF0u;
        uint32_t ch = (st & 0x0Fu) + 1u;
        (void)port;

        if (st >= 0xF8u) continue;
        if (set.midi_ch != 0u && ch != set.midi_ch) continue;
        midi_rx_cnt++;

        if (cmd == 0x90u && d2 > 0u) {
            lyra_dsp_note_on((int32_t)d1, (uint8_t)d2);
        } else if (cmd == 0x80u || (cmd == 0x90u && d2 == 0u)) {
            lyra_dsp_note_off((int32_t)d1);
        } else if (cmd == 0xA0u) {
            lyra_dsp_poly_pressure((int32_t)d1, (uint8_t)d2);
        } else if (cmd == 0xD0u) {
            lyra_dsp_channel_pressure((uint8_t)d1);
        } else if (cmd == 0xE0u) {
            lyra_dsp_pitch_bend(((int32_t)d1 | ((int32_t)d2 << 7)) - 8192);
        } else if (cmd == 0xC0u) {
            if (d1 < LYRA_NPRESETS) {
                midi_pc_val = (uint8_t)d1;
                midi_pc_pending = 1u;
            }
        } else if (cmd == 0xB0u) {
            uint8_t pct = (uint8_t)((d2 * 100u + 63u) / 127u);
            if (d1 == 1u)       lyra_dsp_mod_wheel((uint8_t)d2);
            else if (d1 == 64u) lyra_dsp_sustain(d2 >= 64u ? 1u : 0u);
            else if (d1 == 120u || d1 == 123u) lyra_dsp_all_notes_off();
            else if (d1 == 74u) { edit_p.exc_tone = pct; midi_cc_dirty = 1u; }
            else if (d1 == 71u) { edit_p.damp = pct;     midi_cc_dirty = 1u; }
            else if (d1 == 72u) { edit_p.decay = pct;    midi_cc_dirty = 1u; }
            else if (d1 == 93u) { edit_p.chr_mix = pct;  midi_cc_dirty = 1u; }
            else if (d1 == 94u) { edit_p.dly_mix = pct;  midi_cc_dirty = 1u; }
            else if (d1 == 91u) { edit_p.rev_mix = pct;  midi_cc_dirty = 1u; }
            if (midi_cc_dirty)
                lyra_dsp_set_preset(&edit_p);
        }
    }
}

/* ------------------------------------------------------- platform audio --- */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    midi_in_poll();
    lyra_dsp_render(lr, n, master_q12);
}

void app_panic(void) { lyra_dsp_panic(); }

void app_init(void)
{
    uint32_t i;
    for (i = 0; i < NKEYS; i++)
        ui.key_note[i] = -1;
    lyra_dsp_init();
    store_load_all();
    lyra_dsp_set_global(set.bend_range, set.vel_curve);
    load_preset(set.preset_idx);
}

/* ----------------------------------------------------------- app_say / TTS --- */
void app_say(const char *a, const char *b)
{
    char t[48];
    s_copy(ui.msg[0], a, 24u);
    s_copy(ui.msg[1], b, 24u);
    ui.msg_until = plat_ms() + 1150u;
    ui.redraw = 1u;
    if (ann_on()) {
        t[0] = 0;
        s_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) { s_cat(t, " "); s_cat(t, ui.msg[1]); }
        ann_say(t, 0, ANN_NOW);
    }
}

static void speak(void)
{
    if (ann_on() && ann_where()) {
        char t[96], n[4];
        s_two(set.preset_idx, n);
        t[0] = 0;
        s_cat(t, "LYRA-KS ");
        s_cat(t, n);
        s_cat(t, " ");
        s_cat(t, edit_p.name);
        s_cat(t, ". ");
        s_cat(t, PG_NAME[ui.page]);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

/* --------------------------------------------------- parameter adjustment --- */
static void apply_edit(const char *lbl, const char *val)
{
    if (comparing) {
        comparing = 0u;
        saved_copy = *bank_ptr(set.preset_idx);
    }
    dirty = 1u;
    lyra_dsp_set_preset(&edit_p);
    app_say(lbl, val);
}

static int32_t adj_u8(uint8_t *p, int32_t d, int32_t lo, int32_t hi)
{
    int32_t v = clamp((int32_t)*p + d, lo, hi);
    *p = (uint8_t)v;
    return v;
}

static void turn_knob(uint32_t k, int32_t d)
{
    char b[16];
    int32_t v;
    int32_t step = (d > 1 || d < -1) ? d * 2 : d;

    ui.turned_at[k] = plat_ms();

    /* On Save confirmation overlay, K1 selects user preset name template */
    if (save_mode) {
        if (k == 0u) {
            int32_t ni = (int32_t)save_name_idx + d;
            while (ni < 0) ni += 13;
            while (ni >= 13) ni -= 13;
            save_name_idx = (uint8_t)ni;
            ui.redraw = 1u;
        }
        return;
    }

    switch (ui.page) {
    case PG_HOME:
        if (k == 0u) {
            v = adj_u8(&edit_p.decay, step * 2, 0, 100);
            s_int(v, b); apply_edit("DECAY", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.exc_tone, step * 2, 0, 100);
            s_int(v, b); apply_edit("TONE", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.chr_mix, step * 2, 0, 100);
            s_int(v, b); apply_edit("CHORUS", b);
        } else {
            v = adj_u8(&edit_p.rev_mix, step * 2, 0, 100);
            s_int(v, b); apply_edit("REVERB", b);
        }
        break;

    case PG_STR1:
        if (k == 0u) {
            v = adj_u8(&edit_p.exc_type, d, 0, 5);
            apply_edit("EXCITER", EXC_STR[v]);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.pick_pos, step * 2, 0, 100);
            s_int(v, b); apply_edit("PICK POS", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.exc_tone, step * 2, 0, 100);
            s_int(v, b); apply_edit("EXC TONE", b);
        } else {
            v = adj_u8(&edit_p.decay, step * 2, 0, 100);
            s_int(v, b); apply_edit("DECAY", b);
        }
        break;

    case PG_STR2:
        if (k == 0u) {
            v = adj_u8(&edit_p.damp, step * 2, 0, 100);
            s_int(v, b); apply_edit("DAMPING", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.stiff, step * 2, 0, 100);
            s_int(v, b); apply_edit("STIFF", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.body, step * 2, 0, 100);
            s_int(v, b); apply_edit("BODY", b);
        } else {
            v = adj_u8(&edit_p.release, step * 2, 0, 100);
            s_int(v, b); apply_edit("RELEASE", b);
        }
        break;

    case PG_CHORUS:
        if (k == 0u) {
            v = adj_u8(&edit_p.chr_mode, d, 0, 3);
            apply_edit("CHORUS", CHR_STR[v]);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.chr_depth, step * 2, 0, 100);
            s_int(v, b); apply_edit("CHR DPTH", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.chr_rate, step * 2, 0, 100);
            s_int(v, b); apply_edit("CHR RATE", b);
        } else {
            v = adj_u8(&edit_p.chr_mix, step * 2, 0, 100);
            s_int(v, b); apply_edit("CHR MIX", b);
        }
        break;

    case PG_DELAY:
        if (k == 0u) {
            v = adj_u8(&edit_p.dly_time, step * 2, 0, 100);
            s_int(45 + (v * 675) / 100, b); s_cat(b, "ms");
            apply_edit("DLY TIME", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.dly_fb, step * 2, 0, 100);
            s_int(v, b); apply_edit("DLY FDBK", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.dly_tone, step * 2, 0, 100);
            s_int(v, b); apply_edit("DLY TONE", b);
        } else {
            v = adj_u8(&edit_p.dly_mix, step * 2, 0, 100);
            s_int(v, b); apply_edit("DLY MIX", b);
        }
        break;

    case PG_REVERB:
        if (k == 0u) {
            v = adj_u8(&edit_p.rev_size, step * 2, 0, 100);
            s_int(v, b); apply_edit("REV SIZE", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.rev_damp, step * 2, 0, 100);
            s_int(v, b); apply_edit("REV DAMP", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.rev_mod, step * 2, 0, 100);
            s_int(v, b); apply_edit("REV MOD", b);
        } else {
            v = adj_u8(&edit_p.rev_mix, step * 2, 0, 100);
            s_int(v, b); apply_edit("REV MIX", b);
        }
        break;

    case PG_MOD:
        if (k == 0u) {
            v = adj_u8(&edit_p.voice_mode, d, 0, 2);
            lyra_dsp_all_notes_off();
            apply_edit("VOICE", VMODE_STR[v]);
        } else if (k == 1u) {
            v = adj_u8(&edit_p.vib_rate, step * 2, 0, 100);
            s_int(v, b); apply_edit("VIB RATE", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_p.vib_depth, step * 2, 0, 100);
            s_int(v, b); apply_edit("VIB DPTH", b);
        } else {
            v = adj_u8(&edit_p.spread, step * 2, 0, 100);
            s_int(v, b); apply_edit("SPREAD", b);
        }
        break;

    case PG_GLO:
        if (k == 0u) {
            v = adj_u8(&set.midi_ch, d, 0, 16);
            if (v == 0) app_say("MIDI CH", "OMNI");
            else { s_int(v, b); app_say("MIDI CH", b); }
        } else if (k == 1u) {
            v = adj_u8(&set.vel_curve, d, 0, 2);
            lyra_dsp_set_global(set.bend_range, set.vel_curve);
            app_say("VEL CRV", VCURVE_STR[v]);
        } else if (k == 2u) {
            v = adj_u8(&set.bend_range, d, 1, 12);
            lyra_dsp_set_global(set.bend_range, set.vel_curve);
            s_int(v, b); app_say("BEND", b);
        } else {
            v = adj_u8(&edit_p.vel_tone, step * 2, 0, 100);
            s_int(v, b); apply_edit("VEL TONE", b);
        }
        break;

    default:
        break;
    }
}

static void save_confirm_write(void)
{
    int rc_p, rc_s;
    char b[8];
    if (save_name_idx > 0u && save_name_idx < 13u)
        s_copy(edit_p.name, USER_NAMES[save_name_idx], 12u);

    *bank_ptr(save_slot) = edit_p;
    set.preset_idx = save_slot;
    saved_copy = edit_p;
    comparing = 0u;
    save_mode = 0u;

    lyra_dsp_all_notes_off();
    if (save_slot < BANK_HALF)
        rc_p = plat_store_save(OBJ_BANK_A, &bank_a, sizeof bank_a);
    else
        rc_p = plat_store_save(OBJ_BANK_B, &bank_b, sizeof bank_b);
    rc_s = plat_store_save(OBJ_SETTINGS, &set, sizeof set);

    s_two(save_slot, b);
    if (rc_p == 0 && rc_s == 0) {
        dirty = 0u;
        app_say("SAVED", b);
    } else {
        app_say("SAVE", "FAILED");
    }
}

/* ----------------------------------------------------------- input handler --- */
static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;

    if (midi_pc_pending) {
        uint8_t pc = midi_pc_val;
        midi_pc_pending = 0u;
        load_preset(pc);
        {
            char n[4];
            s_two(pc, n);
            app_say(n, edit_p.name);
        }
    }
    if (midi_cc_dirty) {
        midi_cc_dirty = 0u;
        dirty = 1u;
        ui.redraw = 1u;
    }

    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t v = touch_vel(k);
            int32_t note = 53 + (int32_t)k + 12 * set.octave;
            ui.vel[k] = (uint8_t)v;
            ui.prs[k] = 0u;
            ui.key_note[k] = note;
            lyra_dsp_note_on(note, (uint8_t)v);
            plat_midi_send(0x09u | (0x90u << 8) | ((uint32_t)note << 16) | (v << 24), TO_USB | TO_BLE);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            int32_t note = ui.key_note[k];
            ui.prs[k] = 0u;
            ui.key_note[k] = -1;
            if (note >= 0) {
                lyra_dsp_note_off(note);
                plat_midi_send(0x08u | (0x80u << 8) | ((uint32_t)note << 16), TO_USB | TO_BLE);
            }
        } else if ((keys & bit) && touch_pressure(k) != ui.prs[k]) {
            int32_t note = ui.key_note[k];
            ui.prs[k] = touch_pressure(k);
            if (note >= 0) {
                lyra_dsp_poly_pressure(note, ui.prs[k]);
                plat_midi_send(0x0Au | (0xA0u << 8) | ((uint32_t)note << 16) | ((uint32_t)ui.prs[k] << 24),
                               TO_USB | TO_BLE);
            }
            ui.redraw = 1u;
        }
    }

    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;

        if (save_mode && k != B_SAVE) {
            save_mode = 0u;
            app_say("SAVE", "CANCEL");
            continue;
        }

        if (k == B_HOME) {
            ui.page = PG_HOME; ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_EDIT) {
            ui.page = (ui.page == PG_STR1) ? PG_STR2 : PG_STR1;
            ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_FX) {
            ui.page = PG_CHORUS; ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_SEL) {
            ui.page = PG_DELAY; ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_ENV) {
            ui.page = PG_REVERB; ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_LFO) {
            ui.page = PG_MOD; ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_GLO) {
            ui.page = PG_GLO; ui.msg_until = 0u; ui.redraw = 1u;
        } else if (k == B_OCTDN || k == B_OCTUP) {
            int32_t o = clamp(set.octave + (k == B_OCTUP ? 1 : -1), -2, 2);
            if (o != set.octave) {
                char b[4];
                set.octave = (int8_t)o;
                s_signed(o, b);
                app_say("OCTAVE", b);
            }
        } else if (k == B_PLAY) {
            int on = !lyra_dsp_demo_running();
            lyra_dsp_demo_toggle(on);
            app_say("DEMO", on ? "PLAY" : "STOP");
        } else if (k == B_ARP) {
            lyra_preset_t tmp = edit_p;
            edit_p = saved_copy;
            saved_copy = tmp;
            comparing = (uint8_t)!comparing;
            lyra_dsp_set_preset(&edit_p);
            app_say("COMPARE", comparing ? "SAVED" : "EDITED");
        } else if (k == B_SEQ) {
            edit_p.voice_mode = (uint8_t)((edit_p.voice_mode + 1u) % 3u);
            lyra_dsp_all_notes_off();
            apply_edit("VOICE", VMODE_STR[edit_p.voice_mode]);
        } else if (k == B_SAVE) {
            if (!save_mode) {
                save_mode = 1u;
                /* Default destination: current slot if user slot, else first user slot 36 or current */
                save_slot = set.preset_idx;
                save_name_idx = 0u;
                ui.msg_until = 0u;
                ui.redraw = 1u;
            } else {
                save_confirm_write();
            }
        } else if (k == B_REC && FM1B_BLE) {
            ui.rec_t = plat_ms();
        }
    }

    if (FM1B_BLE && ui.rec_t) {
        if ((btn >> B_REC) & 1u) {
            if (plat_ms() - ui.rec_t >= 1000u) {
                ui.rec_t = 0u;
                set.ble_off = (uint8_t)!set.ble_off;
                plat_ble_enable(!set.ble_off);
                plat_store_save(OBJ_SETTINGS, &set, sizeof set);
                app_say("BLUETOOTH", set.ble_off ? "OFF" : "ON");
            }
        } else {
            ui.rec_t = 0u;
            lyra_dsp_all_notes_off();
            app_say("STRINGS", "MUTED");
        }
    }

    if ((e = plat_enc(EN_PRESET)) != 0) {
        if (save_mode) {
            int32_t s = (int32_t)save_slot + e;
            while (s < 0) s += (int32_t)LYRA_NPRESETS;
            while (s >= (int32_t)LYRA_NPRESETS) s -= (int32_t)LYRA_NPRESETS;
            save_slot = (uint8_t)s;
            ui.redraw = 1u;
        } else {
            int32_t idx = (int32_t)set.preset_idx + e;
            while (idx < 0) idx += (int32_t)LYRA_NPRESETS;
            while (idx >= (int32_t)LYRA_NPRESETS) idx -= (int32_t)LYRA_NPRESETS;
            load_preset((uint32_t)idx);
            {
                char n[4];
                s_two((uint32_t)idx, n);
                app_say(n, edit_p.name);
            }
        }
    }

    if ((e = plat_enc(EN_SELECT)) != 0) {
        if (!save_mode) {
            int32_t pg = (int32_t)ui.page + e;
            while (pg < 0) pg += PG_COUNT;
            while (pg >= PG_COUNT) pg -= PG_COUNT;
            ui.page = (uint8_t)pg;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        }
    }

    if ((e = plat_enc(EN_ALGO)) != 0) {
        if (!save_mode) {
            int32_t v = adj_u8(&edit_p.exc_type, e, 0, 5);
            apply_edit("EXCITER", EXC_STR[v]);
        }
    }

    for (k = 0; k < 4u; k++) {
        if ((e = plat_enc((int)(EN_K1 + k))) != 0)
            turn_knob(k, e);
    }

    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1u;
    ui.keys = keys;
    ui.btn = btn;

    /* Illuminated button LEDs mirror the active page & FX status */
    {
        uint32_t bleds = 0u;
        if (ui.page == PG_HOME) bleds |= 1u << B_HOME;
        else if (ui.page == PG_STR1 || ui.page == PG_STR2) bleds |= 1u << B_EDIT;
        else if (ui.page == PG_CHORUS) bleds |= 1u << B_FX;
        else if (ui.page == PG_DELAY) bleds |= 1u << B_SEL;
        else if (ui.page == PG_REVERB) bleds |= 1u << B_ENV;
        else if (ui.page == PG_MOD) bleds |= 1u << B_LFO;
        else if (ui.page == PG_GLO) bleds |= 1u << B_GLO;
        if (dirty || save_mode) bleds |= 1u << B_SAVE;
        if (comparing) bleds |= 1u << B_ARP;
        if (lyra_dsp_demo_running()) bleds |= 1u << B_PLAY;
        plat_play_red(0);
        plat_glow(1);
        plat_leds(bleds | btn, keys);
    }
}

void app_input_only(void) { input(); }

/* ----------------------------------------------------------- UI drawing --- */

static void draw_card(int32_t x, int32_t y, int32_t w, int32_t h,
                      const char *ktag, const char *label, const char *val,
                      int32_t pct, int lit, uint16_t accent)
{
    uint16_t bg = lit ? LY_CARD_HI : LY_CARD;
    uint16_t br = lit ? accent : LY_BORDER;
    int32_t bw = w - 12;
    int32_t fill = (clamp(pct, 0, 100) * bw) / 100;

    cv_rect(x, y, w, h, br);
    cv_rect(x + 1, y + 1, w - 2, h - 2, bg);
    cv_rect(x + 1, y + 1, w - 2, 15, lit ? accent : RGB(40, 33, 27));
    cv_text(x + 5, y + 2, &FONT_XS, ktag, lit ? C_BLACK : accent);
    cv_text(x + 24, y + 2, &FONT_XS, label, lit ? C_BLACK : LY_CREAM);

    cv_text(x + (w - text_w(&FONT_B, val)) / 2, y + 20, &FONT_B, val, C_WHITE);

    cv_rect(x + 6, y + h - 9, bw, 4, LY_BG);
    if (fill > 0)
        cv_rect(x + 6, y + h - 9, fill, 4, accent);
}

/* Vibrating 6-string harp graphic on HOME */
static void draw_strings(int32_t x, int32_t y, int32_t w, int32_t h, const lyra_meter_t *m)
{
    uint32_t i;
    cv_rect(x, y, w, h, LY_CARD);
    cv_rect(x, y, w, 1, LY_BORDER);
    cv_rect(x, y + h - 1, w, 1, LY_BORDER);

    for (i = 0; i < LYRA_VOICES; i++) {
        int32_t sy = y + 4 + (int32_t)i * 5;
        uint8_t lv = m->level[i];
        if (lv > 8u) {
            int32_t amp = (int32_t)lv / 52;
            int32_t dir = ((ui.anim_tick + i) & 1u) ? amp : -amp;
            uint16_t sc = lv > 110u ? LY_GOLD : LY_EMERALD;
            cv_line(x + 6, sy, x + w / 2, sy + dir, sc);
            cv_line(x + w / 2, sy + dir, x + w - 6, sy, sc);
            cv_rect(x + 2, sy - 1, 3, 3, LY_GOLD);
            cv_rect(x + w - 5, sy - 1, 3, 3, LY_GOLD);
        } else {
            cv_rect(x + 6, sy, w - 12, 1, LY_DIM);
            cv_rect(x + 2, sy, 2, 1, LY_MUTED);
            cv_rect(x + w - 4, sy, 2, 1, LY_MUTED);
        }
    }
}

/* Visualizers for Chorus, Delay, and Reverb pages */
static void draw_chorus_viz(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t mid = y + h / 2;
    int32_t px, py1 = mid, py2 = mid;
    int32_t amp = 2 + ((int32_t)edit_p.chr_depth * (h / 2 - 4)) / 100;
    cv_rect(x, y, w, h, LY_CARD);
    cv_rect(x, mid, w, 1, LY_DIM);
    for (px = 4; px < w - 4; px += 4) {
        float t = (float)px * 0.032f + (float)(ui.anim_tick & 63u) * 0.1f;
        int32_t ny1 = mid + (int32_t)(fm_sinf(t) * (float)amp);
        int32_t ny2 = mid + (int32_t)(fm_cosf(t) * (float)amp);
        if (px > 4) {
            cv_line(x + px - 4, py1, x + px, ny1, LY_EMERALD);
            cv_line(x + px - 4, py2, x + px, ny2, LY_SKY);
        }
        py1 = ny1; py2 = ny2;
    }
}

static void draw_delay_viz(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t step = 10 + ((int32_t)edit_p.dly_time * 28) / 100;
    int32_t fb = (int32_t)edit_p.dly_fb;
    int32_t amp = h - 8;
    int32_t px = x + 10;
    int side = 0;
    cv_rect(x, y, w, h, LY_CARD);
    cv_rect(x + 4, y + h - 3, w - 8, 1, LY_DIM);
    while (px < x + w - 8 && amp >= 3) {
        cv_rect(px, y + h - 3 - amp, 5, amp, side ? LY_GOLD : LY_SKY);
        px += step;
        amp = (amp * (25 + fb * 68 / 100)) / 100;
        side ^= 1;
    }
}

static void draw_reverb_viz(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t tail = 30 + ((int32_t)edit_p.rev_size * (w - 46)) / 100;
    int32_t i;
    cv_rect(x, y, w, h, LY_CARD);
    for (i = 0; i < tail; i += 4) {
        int32_t rem = tail - i;
        int32_t bar = ((rem * rem) / (tail ? tail : 1)) * (h - 8) / (tail ? tail : 1);
        if (bar < 2) bar = 2;
        cv_rect(x + 8 + i, y + h - 4 - bar, 3, bar, (i & 4) ? LY_VIOLET : LY_SKY);
    }
}

static void draw(void)
{
    lyra_meter_t m;
    uint32_t i, now = plat_ms();
    char b0[16], b1[16], b2[16], b3[16];
    int lit[4];

    lyra_dsp_get_meter(&m);
    for (i = 0; i < 4u; i++)
        lit[i] = (ui.turned_at[i] && now - ui.turned_at[i] < 450u) ? 1 : 0;

    /* ===== TOP HEADER (240 x 32) ===== */
    cv_begin(240, 32, LY_BG);
    cv_rect(0, 0, 240, 30, LY_CARD);
    cv_rect(0, 30, 240, 2, LY_GOLD);

    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 6, &FONT_B, ui.msg[0], LY_CREAM);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], LY_GOLD);
    } else {
        int32_t x = cv_text(8, 6, &FONT_B, "LYRA-KS", LY_GOLD);
        if (dirty)
            x = cv_text(x + 3, 6, &FONT_B, "*", LY_AMBER);
        if (lyra_dsp_demo_running())
            cv_text(x + 8, 8, &FONT_XS, "DEMO", LY_EMERALD);
        else if (comparing)
            cv_text(x + 8, 8, &FONT_XS, "CMP", LY_AMBER);
        else if (FM1B_BLE)
            cv_text(x + 8, 8, &FONT_XS, "BLE", plat_ble_connected() ? LY_SKY : LY_DIM);

        {
            const char *pt = save_mode ? "SAVE PRESET" : PG_NAME[ui.page];
            int32_t pw = text_w(&FONT_XS, pt) + 10;
            cv_rect(234 - pw, 5, pw, 19, save_mode ? LY_AMBER : LY_BORDER);
            cv_text(234 - pw + 5, 7, &FONT_XS, pt, save_mode ? C_BLACK : C_WHITE);
        }
    }
    cv_blit(0, 0);

    /* ===== MAIN AREA (240 x 146) ===== */
    cv_begin(240, 146, LY_BG);

    if (save_mode) {
        /* Crystal-clear 2-step Save User Preset screen */
        s_two(save_slot, b0);
        cv_rect(8, 6, 224, 134, LY_GOLD);
        cv_rect(9, 7, 222, 132, LY_CARD);
        cv_text(18, 14, &FONT_B, "SAVE USER PRESET", LY_GOLD);
        cv_text(18, 38, &FONT_XS, "SLOT (TURN PRESET):", LY_MUTED);
        cv_rect(18, 54, 48, 28, LY_BG);
        cv_text(28, 58, &FONT_M, b0, LY_AMBER);
        cv_text(74, 58, &FONT_B, bank_ptr(save_slot)->name, LY_CREAM);

        cv_text(18, 88, &FONT_XS, "NAME (TURN K1):", LY_MUTED);
        cv_text(122, 88, &FONT_XS, save_name_idx == 0u ? edit_p.name : USER_NAMES[save_name_idx], LY_EMERALD);

        cv_rect(18, 110, 204, 22, LY_EMERALD);
        cv_text(32, 113, &FONT_XS, "PRESS SAVE TO CONFIRM", C_BLACK);
    } else if (ui.page == PG_HOME) {
        /* Big Preset Badge + Name + Category + FX Pills */
        s_two(set.preset_idx, b0);
        cv_rect(6, 5, 44, 38, LY_BORDER);
        cv_rect(7, 6, 42, 36, LY_CARD_HI);
        cv_text(13, 10, &FONT_M, b0, LY_GOLD);

        cv_text(56, 5, &FONT_B, edit_p.name, C_WHITE);
        cv_rect(56, 25, 46, 15, LY_BORDER);
        cv_text(60, 26, &FONT_T, CAT_STR[edit_p.cat], LY_GOLD);
        cv_text(107, 26, &FONT_XS, EXC_STR[edit_p.exc_type], LY_CREAM);

        /* FX Active Pills (CHR / DLY / REV) */
        cv_rect(158, 25, 24, 15, edit_p.chr_mix > 0u ? LY_EMERALD : LY_CARD);
        cv_text(161, 26, &FONT_T, "CHR", edit_p.chr_mix > 0u ? C_BLACK : LY_DIM);
        cv_rect(184, 25, 24, 15, edit_p.dly_mix > 0u ? LY_SKY : LY_CARD);
        cv_text(187, 26, &FONT_T, "DLY", edit_p.dly_mix > 0u ? C_BLACK : LY_DIM);
        cv_rect(210, 25, 24, 15, edit_p.rev_mix > 0u ? LY_VIOLET : LY_CARD);
        cv_text(213, 26, &FONT_T, "REV", edit_p.rev_mix > 0u ? C_BLACK : LY_DIM);

        /* Animated 6-string vibrating harp display */
        draw_strings(6, 47, 228, 36, &m);

        /* 4 Instant Performance Knobs (Decay, Tone, Chorus, Reverb) */
        s_int(edit_p.decay, b0);
        s_int(edit_p.exc_tone, b1);
        s_int(edit_p.chr_mix, b2);
        s_int(edit_p.rev_mix, b3);
        draw_card(6,   88, 54, 54, "1", "DEC", b0, edit_p.decay,    lit[0], LY_GOLD);
        draw_card(64,  88, 54, 54, "2", "TON", b1, edit_p.exc_tone, lit[1], LY_AMBER);
        draw_card(122, 88, 54, 54, "3", "CHR", b2, edit_p.chr_mix,  lit[2], LY_EMERALD);
        draw_card(180, 88, 54, 54, "4", "REV", b3, edit_p.rev_mix,  lit[3], LY_VIOLET);
    } else if (ui.page == PG_STR1) {
        s_int(edit_p.pick_pos, b1);
        s_int(edit_p.exc_tone, b2);
        s_int(edit_p.decay, b3);
        draw_card(6,   6, 112, 65, "K1", "EXCITER",  EXC_STR[edit_p.exc_type], (int32_t)edit_p.exc_type * 20, lit[0], LY_GOLD);
        draw_card(122, 6, 112, 65, "K2", "PICK POS", b1, edit_p.pick_pos, lit[1], LY_AMBER);
        draw_card(6,  76, 112, 65, "K3", "EXC TONE", b2, edit_p.exc_tone, lit[2], LY_AMBER);
        draw_card(122,76, 112, 65, "K4", "DECAY",    b3, edit_p.decay,    lit[3], LY_GOLD);
    } else if (ui.page == PG_STR2) {
        s_int(edit_p.damp, b0);
        s_int(edit_p.stiff, b1);
        s_int(edit_p.body, b2);
        s_int(edit_p.release, b3);
        draw_card(6,   6, 112, 65, "K1", "DAMPING",   b0, edit_p.damp,    lit[0], LY_GOLD);
        draw_card(122, 6, 112, 65, "K2", "STIFFNESS", b1, edit_p.stiff,   lit[1], LY_AMBER);
        draw_card(6,  76, 112, 65, "K3", "WOOD BODY", b2, edit_p.body,    lit[2], LY_GOLD);
        draw_card(122,76, 112, 65, "K4", "RELEASE",   b3, edit_p.release, lit[3], LY_EMERALD);
    } else if (ui.page == PG_CHORUS) {
        draw_chorus_viz(6, 4, 228, 30);
        s_int(edit_p.chr_depth, b1);
        s_int(edit_p.chr_rate, b2);
        s_int(edit_p.chr_mix, b3);
        draw_card(6,  38, 112, 50, "K1", "MODE",  CHR_STR[edit_p.chr_mode], (int32_t)edit_p.chr_mode * 33, lit[0], LY_EMERALD);
        draw_card(122,38, 112, 50, "K2", "DEPTH", b1, edit_p.chr_depth, lit[1], LY_EMERALD);
        draw_card(6,  92, 112, 50, "K3", "RATE",  b2, edit_p.chr_rate,  lit[2], LY_SKY);
        draw_card(122,92, 112, 50, "K4", "MIX",   b3, edit_p.chr_mix,   lit[3], LY_EMERALD);
    } else if (ui.page == PG_DELAY) {
        draw_delay_viz(6, 4, 228, 30);
        s_int(45 + ((int32_t)edit_p.dly_time * 675) / 100, b0); s_cat(b0, "ms");
        s_int(edit_p.dly_fb, b1);
        s_int(edit_p.dly_tone, b2);
        s_int(edit_p.dly_mix, b3);
        draw_card(6,  38, 112, 50, "K1", "TIME",     b0, edit_p.dly_time, lit[0], LY_SKY);
        draw_card(122,38, 112, 50, "K2", "FEEDBACK", b1, edit_p.dly_fb,   lit[1], LY_SKY);
        draw_card(6,  92, 112, 50, "K3", "TAPE TONE",b2, edit_p.dly_tone, lit[2], LY_GOLD);
        draw_card(122,92, 112, 50, "K4", "MIX",      b3, edit_p.dly_mix,  lit[3], LY_SKY);
    } else if (ui.page == PG_REVERB) {
        draw_reverb_viz(6, 4, 228, 30);
        s_int(edit_p.rev_size, b0);
        s_int(edit_p.rev_damp, b1);
        s_int(edit_p.rev_mod, b2);
        s_int(edit_p.rev_mix, b3);
        draw_card(6,  38, 112, 50, "K1", "SIZE",   b0, edit_p.rev_size, lit[0], LY_VIOLET);
        draw_card(122,38, 112, 50, "K2", "DAMP",   b1, edit_p.rev_damp, lit[1], LY_VIOLET);
        draw_card(6,  92, 112, 50, "K3", "MOD",    b2, edit_p.rev_mod,  lit[2], LY_SKY);
        draw_card(122,92, 112, 50, "K4", "MIX",    b3, edit_p.rev_mix,  lit[3], LY_VIOLET);
    } else if (ui.page == PG_MOD) {
        s_int(edit_p.vib_rate, b1);
        s_int(edit_p.vib_depth, b2);
        s_int(edit_p.spread, b3);
        draw_card(6,   6, 112, 65, "K1", "VOICE",     VMODE_STR[edit_p.voice_mode], (int32_t)edit_p.voice_mode * 50, lit[0], LY_GOLD);
        draw_card(122, 6, 112, 65, "K2", "VIB RATE",  b1, edit_p.vib_rate,  lit[1], LY_AMBER);
        draw_card(6,  76, 112, 65, "K3", "VIB DEPTH", b2, edit_p.vib_depth, lit[2], LY_AMBER);
        draw_card(122,76, 112, 65, "K4", "PAN WIDE",  b3, edit_p.spread,    lit[3], LY_EMERALD);
    } else {
        if (set.midi_ch == 0u) s_copy(b0, "OMNI", 8u); else s_int(set.midi_ch, b0);
        s_int(set.bend_range, b2); s_cat(b2, " ST");
        s_int(edit_p.vel_tone, b3);
        draw_card(6,   6, 112, 65, "K1", "MIDI CH",   b0, (int32_t)set.midi_ch * 6, lit[0], LY_GOLD);
        draw_card(122, 6, 112, 65, "K2", "VEL CURVE", VCURVE_STR[set.vel_curve], (int32_t)set.vel_curve * 50, lit[1], LY_AMBER);
        draw_card(6,  76, 112, 65, "K3", "BEND RNG",  b2, (int32_t)set.bend_range * 8, lit[2], LY_SKY);
        draw_card(122,76, 112, 65, "K4", "VEL->TONE", b3, edit_p.vel_tone, lit[3], LY_EMERALD);
    }
    cv_blit(0, 32);

    /* ===== BOTTOM FOOTER (240 x 62): Easy-to-learn 5-Tab Bar + Telemetry ===== */
    cv_begin(240, 62, LY_BG);
    cv_rect(0, 0, 240, 1, LY_BORDER);

    /* Persistent 5-Tab Quick-Guide Navigation Bar (matches FM-1 buttons!) */
    {
        static const char *const TABS[5] = { "HOME", "EDIT:STR", "FX:CHR", "SEL:DLY", "ENV:REV" };
        static const uint16_t TCOL[5]    = { LY_GOLD, LY_AMBER, LY_EMERALD, LY_SKY, LY_VIOLET };
        int active_tab = (ui.page == PG_HOME) ? 0
                       : (ui.page == PG_STR1 || ui.page == PG_STR2) ? 1
                       : (ui.page == PG_CHORUS) ? 2
                       : (ui.page == PG_DELAY)  ? 3
                       : (ui.page == PG_REVERB) ? 4 : -1;
        for (i = 0; i < 5u; i++) {
            int32_t tx = 4 + (int32_t)i * 47;
            int on = ((int)i == active_tab);
            cv_rect(tx, 5, 44, 17, on ? TCOL[i] : LY_CARD);
            cv_text(tx + (44 - text_w(&FONT_T, TABS[i])) / 2, 7, &FONT_T, TABS[i], on ? C_BLACK : LY_MUTED);
        }
    }

    /* Compact live keyboard strip */
    {
        static const uint8_t WK[16] = PLAT_WHITE_KEYS;
        static const uint8_t BK[11] = PLAT_BLACK_KEYS;
        static const uint8_t AT[11] = { 0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14 };
        for (i = 0; i < 16u; i++) {
            int on = (ui.keys >> WK[i]) & 1u;
            cv_rect(8 + (int32_t)i * 14, 30, 12, 10, on ? LY_GOLD : LY_CARD);
        }
        for (i = 0; i < 11u; i++) {
            int on = (ui.keys >> BK[i]) & 1u;
            cv_rect(8 + (int32_t)AT[i] * 14 + 8, 25, 10, 7, on ? LY_AMBER : LY_BORDER);
        }
    }

    /* Telemetry row: OCT, VOICE, CPU%, VOL% */
    cv_text(6, 45, &FONT_XS, "OCT", LY_MUTED);
    s_signed(set.octave, b0);
    cv_text(30, 45, &FONT_XS, b0, LY_GOLD);

    cv_text(60, 45, &FONT_XS, VMODE_STR[edit_p.voice_mode], LY_EMERALD);

    cv_text(118, 45, &FONT_XS, "CPU", LY_MUTED);
    s_int((int32_t)ui.cpu_pct, b1); s_cat(b1, "%");
    cv_text(142, 45, &FONT_XS, b1, ui.cpu_pct > 75u ? LY_AMBER : LY_EMERALD);

    cv_text(178, 45, &FONT_XS, "VOL", LY_MUTED);
    s_int((int32_t)(plat_master() * 100u / 4096u), b2); s_cat(b2, "%");
    cv_text(204, 45, &FONT_XS, b2, LY_CREAM);
    cv_blit(0, 178);
}

void app_ui_init(void)
{
    touch_on(1);
    lcd_fill(0, 0, 240, 240, LY_BG);
    ui.redraw = 1u;
}

void app_frame(void)
{
    static uint32_t last_pct, last_ble, last_midi, last_anim_t;
    uint32_t i, now = plat_ms(), pct = plat_master() * 100u / 4096u;
    uint32_t ble_st = (uint32_t)plat_ble_connected();

    input();
    speak();

    for (i = 0; i < 4u; i++) {
        if (ui.turned_at[i] && now - ui.turned_at[i] >= 450u) {
            ui.turned_at[i] = 0u;
            ui.redraw = 1u;
        }
    }

    if (now - last_anim_t >= 66u) {
        lyra_meter_t m;
        last_anim_t = now;
        ui.anim_tick++;
        ui.cpu_pct = plat_cpu_pct();
        lyra_dsp_get_meter(&m);
        if (m.active_count > 0u || lyra_dsp_demo_running() || ui.page == PG_CHORUS)
            ui.redraw = 1u;
    }

    if (midi_rx_cnt != last_midi || pct != last_pct || ble_st != last_ble
        || (ui.msg_until && now >= ui.msg_until)) {
        last_midi = midi_rx_cnt;
        last_pct = pct;
        last_ble = ble_st;
        if (now >= ui.msg_until)
            ui.msg_until = 0u;
        ui.redraw = 1u;
    }

    if (ui.redraw) {
        ui.redraw = 0u;
        draw();
    }
}

/* ----------------------------------------------------------- companion --- */
int app_file_busy(void) { return lyra_dsp_demo_running(); }

void app_file_changed(uint32_t obj)
{
    if (obj == OBJ_SETTINGS || obj == OBJ_BANK_A || obj == OBJ_BANK_B) {
        store_load_all();
        lyra_dsp_set_global(set.bend_range, set.vel_curve);
        load_preset(set.preset_idx);
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    lyra_meter_t m;
    lyra_dsp_get_meter(&m);
    if (!strcmp(what, "preset"))       *got = (int)set.preset_idx;
    else if (!strcmp(what, "page"))    *got = (int)ui.page;
    else if (!strcmp(what, "voices"))  *got = (int)m.active_count;
    else if (!strcmp(what, "decay"))   *got = (int)edit_p.decay;
    else if (!strcmp(what, "chorus"))  *got = (int)edit_p.chr_mix;
    else if (!strcmp(what, "delay"))   *got = (int)edit_p.dly_mix;
    else if (!strcmp(what, "reverb"))  *got = (int)edit_p.rev_mix;
    else if (!strcmp(what, "dirty"))   *got = (int)dirty;
    else if (!strcmp(what, "demo"))    *got = lyra_dsp_demo_running();
    else if (!strcmp(what, "savemode"))*got = (int)save_mode;
    else return 0;
    return 1;
}
#endif
