# RF Survey Starter

A minimal Flipper Zero application scaffolded with [uFBT](https://github.com/flipperdevices/flipperzero-ufbt).
It displays static text on the screen and exits on the Back button. This is a starting
skeleton toward a Sub-GHz scanning app; it does not touch the radio yet.

## Build

Requires `ufbt` (installed via `pip install ufbt` in a virtual environment).

```bash
cd flipper/rf_survey_starter
ufbt            # builds dist/rf_survey_starter.fap
```

The first build downloads the Flipper SDK (`ufbt update` is run automatically if needed).

## Install on a device (not done here)

```bash
ufbt launch     # build + copy to a connected Flipper and run
```

## Files

- `application.fam` — app manifest (appid, entry point, category, stack size).
- `rf_survey_starter.c` — entry point; opens the GUI, draws text, waits for Back.
