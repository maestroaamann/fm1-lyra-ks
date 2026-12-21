/* SPDX-License-Identifier: MPL-2.0 */
/* 36 distinct factory presets for LYRA-KS (slots 00..35; 36..63 user slots).
 * Field order matches lyra_preset_t in lyra_dsp.h. */
#pragma once
#include "lyra_dsp.h"

/* Compact readable macro:
 * LP(name, cat, exc,pos,etone,dec,dmp,stf,body,rel,  vm,vr,vd,spr,vt,
 *    cm,cd,cr,cx,  dt,df,dn,dx,  rs,rd,rm,rx) */
#define LP(nm, ct, ex,po,et,dc,dm,st,bd,rl, vm,vr,vd,sp,vt, \
           cm,cd,cr,cx, dt,df,dn,dx, rs,rd,rm,rx) \
    { nm, ct, ex,po,et,dc,dm,st,bd,rl, vm,vr,vd,sp,vt, \
      cm,cd,cr,cx, dt,df,dn,dx, rs,rd,rm,rx, {0, 0} }

static const lyra_preset_t LYRA_FACTORY[LYRA_NFACTORY] = {
    /* 00: Warm finger-plucked nylon harp with Silk Chorus & airy hall */
    LP("NYLON HARP",  KS_CAT_HARP,
       KS_EXC_FINGER, 42, 68, 72, 34, 6,  52, 92,   KS_MODE_POLY6, 38, 0,  60, 75,
       KS_CHR_SILK,   52, 26, 46,   36, 22, 62, 16,   64, 38, 42, 46),

    /* 01: Shimmering 12-string acoustic guitar with Juno Chorus */
    LP("12-STR FOLK", KS_CAT_PLUCK,
       KS_EXC_PICK,   22, 82, 66, 26, 12, 58, 68,   KS_MODE_12STR, 40, 0,  70, 80,
       KS_CHR_JUNO,   56, 34, 48,   28, 18, 68, 12,   48, 44, 30, 32),

    /* 02: Ultra-lush Halo Chorus + cathedral ambient string cloud */
    LP("SILK CLOUD",  KS_CAT_PAD,
       KS_EXC_FINGER, 52, 56, 84, 40, 14, 48, 96,   KS_MODE_POLY6, 28, 12, 85, 65,
       KS_CHR_HALO,   78, 22, 76,   58, 48, 46, 42,   88, 34, 78, 72),

    /* 03: Crisp woody thumb piano (kalimba) with ping-pong delay */
    LP("KALIMBA DLY", KS_CAT_MALLET,
       KS_EXC_MALLET, 58, 72, 54, 42, 26, 76, 88,   KS_MODE_POLY6, 40, 0,  55, 78,
       KS_CHR_SILK,   36, 24, 28,   44, 44, 58, 38,   54, 42, 36, 34),

    /* 04: Continuous bowed cello with warm wooden concert hall */
    LP("BOWED CELLO", KS_CAT_BOWED,
       KS_EXC_BOW,    26, 54, 78, 46, 8,  72, 42,   KS_MODE_POLY6, 48, 26, 40, 65,
       KS_CHR_SILK,   44, 28, 36,   30, 16, 52, 10,   68, 46, 38, 48),

    /* 05: Japanese plucked koto with crisp metallic stiffness */
    LP("KOTO SILK",   KS_CAT_WORLD,
       KS_EXC_METAL,  14, 88, 62, 22, 44, 44, 82,   KS_MODE_POLY6, 44, 10, 65, 85,
       KS_CHR_SILK,   40, 22, 30,   42, 28, 66, 22,   58, 32, 34, 38),

    /* 06: Warm hollow-body jazz archtop guitar */
    LP("JAZZ GUITAR", KS_CAT_PLUCK,
       KS_EXC_FINGER, 56, 48, 58, 56, 4,  78, 44,   KS_MODE_POLY6, 42, 0,  35, 82,
       KS_CHR_JUNO,   42, 28, 34,   34, 20, 44, 16,   44, 58, 24, 32),

    /* 07: Classic baroque bright pick-plucked harpsichord */
    LP("HARPSICHORD", KS_CAT_KEYS,
       KS_EXC_METAL,  10, 96, 58, 12, 24, 36, 22,   KS_MODE_POLY6, 40, 0,  50, 35,
       KS_CHR_SILK,   24, 20, 16,   20, 10, 72, 0,    46, 34, 20, 28),

    /* 08: Deep woody upright acoustic double bass */
    LP("UPRIGHT BS",  KS_CAT_BASS,
       KS_EXC_FINGER, 50, 42, 54, 64, 4,  88, 28,   KS_MODE_MONO,  36, 0,  0,  75,
       KS_CHR_SILK,   20, 20, 0,    24, 12, 40, 0,    34, 68, 12, 18),

    /* 09: Persian hammered dulcimer dancing through stereo tape echo */
    LP("SANTOOR DLY", KS_CAT_WORLD,
       KS_EXC_MALLET, 24, 86, 68, 20, 32, 50, 92,   KS_MODE_12STR, 40, 0,  75, 85,
       KS_CHR_SILK,   48, 26, 36,   48, 52, 58, 46,   64, 36, 40, 42),

    /* 10: Ethereal breath-excited aeolian harp in Halo Chorus + vast hall */
    LP("AEOLIAN PAD", KS_CAT_PAD,
       KS_EXC_BREATH, 48, 62, 88, 36, 18, 42, 92,   KS_MODE_POLY6, 24, 18, 90, 55,
       KS_CHR_HALO,   84, 18, 82,   66, 54, 44, 38,   92, 28, 84, 78),

    /* 11: Warm hollow wooden marimba mallet */
    LP("MARIMBA WOD", KS_CAT_MALLET,
       KS_EXC_MALLET, 64, 52, 40, 62, 16, 86, 74,   KS_MODE_POLY6, 40, 0,  50, 84,
       KS_CHR_SILK,   30, 22, 18,   32, 20, 50, 14,   48, 54, 24, 30),

    /* 12: Buzzing high-stiffness bridge-plucked sitar drone */
    LP("SITAR DRONE", KS_CAT_WORLD,
       KS_EXC_METAL,  6,  92, 76, 18, 72, 46, 88,   KS_MODE_12STR, 46, 18, 65, 80,
       KS_CHR_ENSEM,  54, 30, 42,   54, 40, 54, 28,   66, 36, 48, 44),

    /* 13: Expressive funky velocity-bright steel clavichord */
    LP("CLAVICHORD",  KS_CAT_KEYS,
       KS_EXC_PICK,   14, 84, 48, 28, 34, 48, 18,   KS_MODE_POLY6, 40, 0,  40, 95,
       KS_CHR_JUNO,   46, 42, 32,   26, 18, 64, 10,   36, 46, 20, 22),

    /* 14: High-dispersion glassy crystal chime bell */
    LP("CRYSTAL BEL", KS_CAT_MALLET,
       KS_EXC_METAL,  18, 94, 80, 10, 86, 24, 98,   KS_MODE_POLY6, 34, 0,  80, 80,
       KS_CHR_HALO,   72, 24, 62,   52, 44, 68, 36,   84, 20, 68, 62),

    /* 15: Singing legato solo bowed violin with vibrato */
    LP("SOLO VIOLIN", KS_CAT_BOWED,
       KS_EXC_BOW,    20, 74, 72, 32, 10, 56, 36,   KS_MODE_MONO,  58, 36, 20, 72,
       KS_CHR_SILK,   36, 26, 28,   36, 18, 56, 12,   66, 40, 34, 48),

    /* 16: Crisp bright high-register Italian mandolin */
    LP("MANDOLIN",    KS_CAT_WORLD,
       KS_EXC_PICK,   16, 90, 52, 24, 20, 54, 64,   KS_MODE_12STR, 44, 0,  60, 82,
       KS_CHR_SILK,   34, 28, 24,   22, 26, 66, 24,   48, 40, 26, 34),

    /* 17: Skanky muted nylon pluck feeding dark dub tape echo */
    LP("DUB GUITAR",  KS_CAT_PLUCK,
       KS_EXC_FINGER, 34, 64, 36, 52, 8,  62, 16,   KS_MODE_POLY6, 40, 0,  55, 80,
       KS_CHR_JUNO,   50, 32, 38,   64, 72, 34, 62,   60, 56, 44, 36),

    /* 18: Giant shimmering Ensemble Chorus concert harp */
    LP("DREAM HARP",  KS_CAT_HARP,
       KS_EXC_FINGER, 46, 74, 82, 26, 10, 48, 98,   KS_MODE_POLY6, 32, 6,  85, 76,
       KS_CHR_ENSEM,  76, 28, 74,   48, 36, 58, 28,   86, 30, 72, 68),

    /* 19: Snappy percussive funk bass pluck */
    LP("SLAP PLUCK",  KS_CAT_BASS,
       KS_EXC_PICK,   18, 86, 46, 40, 18, 64, 24,   KS_MODE_MONO,  40, 0,  0,  94,
       KS_CHR_JUNO,   34, 36, 22,   24, 16, 58, 0,    32, 54, 16, 18),

    /* 20: Delicate celesta / music box metallic mallet */
    LP("CELESTA BOX", KS_CAT_KEYS,
       KS_EXC_MALLET, 30, 88, 64, 18, 62, 32, 94,   KS_MODE_POLY6, 36, 0,  70, 74,
       KS_CHR_SILK,   58, 24, 48,   40, 32, 64, 26,   72, 28, 52, 52),

    /* 21: Endless bowed string ensemble pad in lush cloud */
    LP("AMBIENT BOW", KS_CAT_PAD,
       KS_EXC_BOW,    38, 58, 90, 42, 12, 60, 84,   KS_MODE_POLY6, 30, 20, 85, 50,
       KS_CHR_ENSEM,  82, 24, 78,   60, 46, 42, 34,   90, 36, 80, 74),

    /* 22: Tight bridge-plucked bright banjo twang */
    LP("BANJO TWANG", KS_CAT_WORLD,
       KS_EXC_PICK,   8,  94, 44, 20, 38, 42, 48,   KS_MODE_POLY6, 40, 0,  45, 86,
       KS_CHR_SILK,   20, 20, 10,   20, 12, 68, 0,    36, 44, 18, 22),

    /* 23: Warm shimmering vibraphone mallet with LFO vibrato */
    LP("VIBRAPHONE",  KS_CAT_MALLET,
       KS_EXC_MALLET, 52, 66, 74, 36, 46, 44, 88,   KS_MODE_POLY6, 56, 32, 65, 78,
       KS_CHR_SILK,   54, 32, 44,   38, 24, 60, 18,   62, 36, 42, 46),

    /* 24: Intimate renaissance wooden lute */
    LP("LUTE 1600",   KS_CAT_WORLD,
       KS_EXC_FINGER, 38, 60, 56, 46, 8,  74, 62,   KS_MODE_12STR, 40, 0,  50, 76,
       KS_CHR_SILK,   28, 22, 18,   26, 16, 50, 8,    56, 50, 26, 38),

    /* 25: Frozen high-stiffness glassy pizzicato strings */
    LP("ICE PIZZ",    KS_CAT_HARP,
       KS_EXC_METAL,  28, 90, 62, 14, 78, 22, 92,   KS_MODE_POLY6, 36, 0,  80, 82,
       KS_CHR_HALO,   76, 26, 68,   56, 50, 64, 42,   84, 22, 74, 64),

    /* 26: Classic 1980s chorus-drenched clean studio electric guitar */
    LP("80S CLEAN",   KS_CAT_PLUCK,
       KS_EXC_PICK,   26, 78, 68, 30, 10, 54, 62,   KS_MODE_POLY6, 40, 0,  75, 82,
       KS_CHR_JUNO,   76, 38, 72,   46, 40, 56, 36,   64, 40, 46, 44),

    /* 27: Expressive singing mono bowed erhu */
    LP("ERHU SONG",   KS_CAT_BOWED,
       KS_EXC_BOW,    16, 80, 74, 26, 22, 46, 34,   KS_MODE_MONO,  62, 44, 15, 75,
       KS_CHR_SILK,   40, 28, 30,   44, 30, 54, 22,   70, 38, 42, 50),

    /* 28: Bright tropical metallic steel drum mallet */
    LP("STEEL DRUM",  KS_CAT_MALLET,
       KS_EXC_METAL,  34, 86, 52, 26, 82, 50, 80,   KS_MODE_POLY6, 44, 12, 65, 88,
       KS_CHR_SILK,   44, 30, 34,   34, 28, 64, 22,   54, 36, 32, 36),

    /* 29: Wide Halo Chorus + ping-pong cosmic space zither */
    LP("SPACE ZITHR", KS_CAT_PAD,
       KS_EXC_METAL,  20, 84, 82, 24, 54, 36, 96,   KS_MODE_12STR, 32, 14, 90, 75,
       KS_CHR_HALO,   88, 20, 82,   68, 64, 52, 54,   90, 26, 82, 72),

    /* 30: Cheerful crisp mid-position nylon ukulele */
    LP("UKULELE",     KS_CAT_PLUCK,
       KS_EXC_FINGER, 46, 74, 46, 38, 10, 68, 56,   KS_MODE_POLY6, 40, 0,  45, 78,
       KS_CHR_SILK,   30, 24, 20,   24, 14, 62, 8,    40, 48, 22, 26),

    /* 31: Tight palm-muted rhythmic funk guitar */
    LP("MUTED FUNK",  KS_CAT_PLUCK,
       KS_EXC_PICK,   20, 78, 28, 58, 12, 56, 10,   KS_MODE_POLY6, 40, 0,  40, 92,
       KS_CHR_JUNO,   48, 36, 36,   30, 22, 58, 18,   34, 52, 20, 20),

    /* 32: Haunting glass-armonica bowed-bell hybrid */
    LP("GLASS BOW",   KS_CAT_BOWED,
       KS_EXC_BOW,    44, 72, 88, 20, 68, 30, 90,   KS_MODE_POLY6, 30, 16, 85, 60,
       KS_CHR_HALO,   74, 22, 70,   54, 44, 56, 34,   88, 24, 76, 70),

    /* 33: Deep resonant acoustic sub bass pluck */
    LP("SUB PLUCK",   KS_CAT_BASS,
       KS_EXC_MALLET, 56, 34, 66, 68, 2,  92, 40,   KS_MODE_MONO,  30, 0,  0,  70,
       KS_CHR_SILK,   24, 20, 12,   30, 14, 38, 0,    38, 70, 14, 20),

    /* 34: Breath-excited vocal string angel choir pad */
    LP("ANGEL CHOIR", KS_CAT_PAD,
       KS_EXC_BREATH, 54, 66, 92, 34, 14, 54, 94,   KS_MODE_POLY6, 28, 22, 95, 50,
       KS_CHR_ENSEM,  86, 26, 84,   56, 40, 46, 30,   94, 30, 86, 80),

    /* 35: Clean neutral acoustic Karplus-Strong starting point */
    LP("INIT PLUCK",  KS_CAT_PLUCK,
       KS_EXC_PICK,   30, 78, 62, 28, 0,  40, 72,   KS_MODE_POLY6, 40, 0,  40, 75,
       KS_CHR_SILK,   40, 25, 0,    40, 30, 60, 0,    50, 40, 30, 0),
};

#undef LP
