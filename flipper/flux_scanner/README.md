# Flux Scanner

A **receive-only** hopping scanner for the Flipper Zero that sweeps the
**425.0 – 450.5 MHz** range — the operating band of the Rabbit Labs **Flux Capacitor**
(an amplified external CC1101 based on the EBYTE **E07-433M20S**). It shows which
frequencies in that band are active and how strong they are. It never transmits.

Built with [uFBT](https://github.com/flipperdevices/flipperzero-ufbt), SDK **1.5.1**, target **f7**.

## What it does

- Hops across the band in **500 kHz** steps (52 channels from 425.000 to 450.500 MHz),
  reading the CC1101 **RSSI** at each step with the `AM650` (OOK, 650 kHz) preset.
- Keeps a **peak-hold** per channel (slow 2 dB/sweep decay) so brief bursts stay visible.
- Marks a channel **active** when its peak is at or above the threshold.

## Radio selection: external Flux Capacitor vs internal CC1101

The app uses the firmware's `subghz_devices` registry. On start it tries, in order:

1. `subghz_devices_get_by_name("cc1101_ext")` — the **external** Flux Capacitor path.
2. Falls back to `"cc1101_int")` — the Flipper's **internal** CC1101.

If the external device is returned but reports not connected, the app falls back to the
internal radio. The screen shows the active radio as `[EXT]` or `[INT]` (a trailing `?`
means the chosen radio did not report a connection).

**Limitation / note:** whether the external path is available depends on the firmware
providing the `cc1101_ext` driver plugin and the module being detected. On firmware that
exposes only the internal CC1101, the scan runs on the internal radio. The internal
CC1101's valid RX bands include 387–464 MHz, so the **entire 425–450.5 MHz range is
receivable on the internal radio** — the scan is strictly constrained to that range either
way. Outside 433 MHz the Flux Capacitor's PA/LNA and antenna matching do not apply, which
is exactly why this app is capped at 450.5 MHz.

## UI / controls

| Element | Meaning |
|---|---|
| Title + `[EXT]`/`[INT]` | active radio |
| `RUN` / `STOP` | scan state |
| `thr -90dBm` | active-detection threshold |
| `act N` | number of active channels this moment |
| Spectrum strip | one bar per 500 kHz channel, height = peak RSSI; a tick above the strongest active bar |
| `1: … MHz … dBm` / `2:` | two strongest active frequencies |

| Button | Action |
|---|---|
| OK | start / stop scan |
| Up / Down | threshold ±5 dB (−100…−50 dBm) |
| Back | exit |

## Build

```bash
cd flipper/flux_scanner
ufbt              # -> dist/flux_scanner.fap
```

Nothing is flashed by the build. To install on a connected device yourself: `ufbt launch`.
