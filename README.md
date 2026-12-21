# LYRA-KS — Polyphonic Karplus-Strong Synthesizer for M-VAVE FM-1

A custom firmware for the **M-VAVE FM-1** featuring a 6-voice polyphonic **Extended Karplus-Strong** physical modeling engine, a lush 4-mode quad-phase stereo analog chorus, stereo ping-pong tape delay, Dattorro modulated stereo reverb, 36 factory presets, and 64 saveable preset slots.

## Sound Engine
- **6-Voice Extended Karplus-Strong Waveguide** (`POLY 6`, `12-STR` double-course pairs, `MONO` legato with glide):
  - **6 Exciters**: `PICK`, `FINGER`, `MALLET`, `METAL`, `BOW` (continuous bowed strings), and `BREATH` (aeolian harp / blown string).
  - **Pluck Position Comb Filter** (`PICK POS`), velocity-linked **Exciter Tone**, frequency-calibrated **Decay** (`0.18 s – 14 s+`), **Damping**, **Stiffness** (inharmonic allpass dispersion), **Wood Body** resonator, and finger-mute **Release**.
  - Vibrato LFO + Pitch Bend + Per-Key Aftertouch/Pressure + Stereo Voice Pan.
- **Lush Quad-Phase Stereo Chorus** (`SILK` Dimension-D, `JUNO` dual-BBD, `ENSEM` Solina string ensemble, `HALO` cross-fed micro-pitch stereo cloud) with 4 quadrature sinusoidal taps, organic secondary drift, and warm analog BBD silk filtering.
- **Stereo Ping-Pong Tape Delay**: `45 ms – 720 ms` stereo ping-pong echo with analog tape tone damping and soft saturation.
- **Dattorro Modulated Stereo Reverb**: 4-stage input allpass diffuser + dual cross-coupled modulated feedback tank for grain-free acoustic rooms, plates, and shimmering cathedrals.
- **64 Saveable Preset Slots (`00`–`63`)**: 36 hand-voiced factory presets (`00`–`35`) + 28 user slots (`36`–`63`), all editable and persisted to flash (`OBJ_BANK_A` / `OBJ_BANK_B`).

## Easy-to-Learn Controls
A persistent bottom tab bar shows all 5 main pages at a glance: `HOME | EDIT:STR | FX:CHR | SEL:DLY | ENV:REV`.

| Button / Knob | Function |
| --- | --- |
| `HOME` | Play view: vibrating 6-string display, `CHR/DLY/REV` status pills, `K1` Decay, `K2` Tone, `K3` Chorus Mix, `K4` Reverb Mix |
| `EDIT` | Press repeatedly for **STRING 1/2** (Exciter, Pick Pos, Tone, Decay) & **STRING 2/2** (Damp, Stiffness, Body, Release) |
| `FX` | **CHORUS** (Mode `SILK/JUNO/ENSEM/HALO`, Depth, Rate, Mix) + live stereo wave visualizer |
| `SEL` | **DELAY** (Time `45–720 ms`, Feedback, Tape Tone, Mix) + tap visualizer |
| `ENV` | **REVERB** (Size, Damp, Mod, Mix) + decay tail visualizer |
| `LFO` | **VOICE / MOD** (Poly 6 / 12-Str / Mono, Vibrato Rate, Vibrato Depth, Stereo Pan) |
| `GLO` | **GLOBAL** (MIDI Channel, Velocity Curve, Pitch Bend Range, Vel → Tone) |
| `PRESET` encoder | Browse presets `00`–`63` (or pick save slot when saving) |
| `ALGO` encoder | Quick-switch Exciter (`PICK / FINGER / MALLET / METAL / BOW / BREATH`) |
| `SAVE` | Press once → pick slot (`PRESET`) & user name (`K1`) → press `SAVE` again to write to flash |
| `PLAY` | Toggle built-in acoustic harp arpeggio audition demo |
| `ARP` | A/B Compare (edited vs. saved preset) |
| `SEQ` | Quick-cycle Voice Mode (`POLY 6` → `12-STR` → `MONO`) |
| `REC` | Tap: Mute all strings · Hold 1 s: Toggle Bluetooth MIDI On/Off |

## MIDI CC Map
- `CC 1` Mod Wheel · `CC 64` Sustain · `CC 71` Damping · `CC 72` Decay · `CC 74` Tone · `CC 91` Reverb Mix · `CC 93` Chorus Mix · `CC 94` Delay Mix · `Program Change 0–63` Preset Recall.

## Flashing & Recovery
> **Always back up your FM-1's full 1 MiB flash with [M-Flasher](https://github.com/jvitkauskas/m-flasher) first.**

Flash `lyraks-1.0.0.fwsc` (with Bluetooth MIDI) or `lyraks-usb-1.0.0.fwsc` (USB-only) over USB-C via `fm1_install.py`, M-Flasher, or Web MIDI. Hold **REC** while powering on for ROM download mode (`4C4A:8057`).

## License
MPL-2.0. Built on `fm1-base` and `felucca-bsp` (MPL-2.0).
