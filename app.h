/* SPDX-License-Identifier: MPL-2.0 */
/* LYRA-KS: Polyphonic Karplus-Strong synthesizer with lush chorus, delay, and reverb. */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "LYRA-KS"
#define APP_SPLASH_RGB RGB(242, 178, 68)   /* warm acoustic amber gold */
#define APP_BLOCK 256u                     /* 5.8 ms audio block at 44.1 kHz */
#define APP_TOUCH                          /* velocity + per-key aftertouch/pressure */
#define APP_BLE_AT_BOOT (!lyra_ble_off())
int lyra_ble_off(void);

/* Flash store objects (A/B sector pairs, max 3840 bytes per object):
 *   OBJ_SETTINGS : global config (octave, preset index, MIDI ch, vel curve, bend, ble_off)
 *   OBJ_PANEL    : FM-1 key velocity/pressure calibration
 *   OBJ_BLE      : own BLE stack address and pairing bonds
 *   OBJ_BANK_A   : Presets 00..31 (32 x 44 B + 16 B header = 1424 B)
 *   OBJ_BANK_B   : Presets 32..63 (32 x 44 B + 16 B header = 1424 B) */
enum {
    OBJ_SETTINGS,
    OBJ_PANEL,
    OBJ_BLE,
    OBJ_BANK_A,
    OBJ_BANK_B,
    OBJ_NOBJ
};
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u, 0xD8000u, 0xDA000u}

/* Companion service objects (backup/restore settings & 64 presets over USB) */
#define APP_FILE_OBJS { \
    {OBJ_SETTINGS, PLAT_FK_SETTINGS, PLAT_FF_READ | PLAT_FF_WRITE, "settings"}, \
    {OBJ_BANK_A,   PLAT_FK_BANK,     PLAT_FF_READ | PLAT_FF_WRITE, "bank_a"}, \
    {OBJ_BANK_B,   PLAT_FK_BANK,     PLAT_FF_READ | PLAT_FF_WRITE, "bank_b"} \
}
int app_file_busy(void);
void app_file_changed(uint32_t obj);

/* Platform contract callbacks */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* Host simulator assertions */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
