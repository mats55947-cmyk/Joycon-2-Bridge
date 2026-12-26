[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/P8E82D64FH)


# Joy-Con 2 Bridge

Homebrew for a Switch 1 running Atmosphère: connects Joy-Con 2 controllers (Switch 2) via Bluetooth LE and presents them to the system as standard controllers.

Developer: Mats.

**Status: Some Joy-Con 2 controllers work on firmware 22.5.0 (Atmosphère 1.12.2), including in games, with motion controls and the overlay.**

| Step | Feature | Status |
| --- | --- | --- |
| 1 | Connection, buttons and sticks, virtual controller | Connection and input confirmed on firmware 22.5.0 |
| 2 | Sysmodule: runs in the background, including in games | Working, including paired controllers |
| 3 | Motion control passthrough | Working |
| 4 | Ultrahand/Tesla overlay | Working |
| 5 | Rumble (0.6.0) | Experimental, not confirmed on hardware yet |

## Installation

1. Copy `joycon2-bridge.nro` to `/switch/` on your SD card.
2. Open "Joy-Con 2 Bridge" in the Homebrew Menu. The app automatically installs and starts the background module, and updates it when a newer version is available on the SD card.
3. Hold the SYNC button on the Joy-Con 2 until the lights start cycling. Turn off any nearby Switch 2 consoles.
4. Close the app using `-` + `+` and launch a game.

If you have Ultrahand or Tesla (the `/switch/.overlays` folder exists), the app also installs the overlay. It displays connected controllers and provides toggles for enabling/disabling the bridge and starting it automatically with the Switch.

Once everything works, enable automatic startup using `-` + `Y`.

**Uninstallation:** Stop the module in the app, then delete `/atmosphere/contents/4200000000004A32`, `/switch/.overlays/joycon2-bridge.ovl` and `/switch/joycon2-bridge.nro`.

If your Switch fails to boot properly after enabling automatic startup, remove the first folder using a PC.

## Important Notes

- Joy-Con use (0.7.0, experimental): by default a single Joy-Con 2 is presented sideways and two are combined into a pair. `-` + `ZL` in the app, or "Joy-Con use" in the overlay, switches to "each one sideways" (two players) or "the Switch decides". A game that does not support a sideways Joy-Con will ask for another controller; choose "the Switch decides" there. In the app, you can use `-` + `A` to combine them into a single Pro Controller.
- Two controllers at once: press SYNC on both controllers shortly after each other. If one is already connected and the other was used before, just hold SYNC on the other one: it is called for two minutes after every change, and as long as "Change Grip/Order" is open. `-` + `ZR` in the app or "Find Joy-Con 2" in the overlay starts that again. A Joy-Con 2 that was never used before has to be found while nothing is connected: hold SL + SR on the connected one for 3 seconds first.
- Pairing is also possible through "Change Grip/Order". The app alternates between its own search and the Switch's built-in search.
- HOS probably clears SL and SR inputs from virtual Joy-Cons, so those two buttons may not work on a sideways Joy-Con. In Pro Controller mode, SL and SR work as L and R for a single Joy-Con.
- After sleep mode or disconnection, SYNC must be pressed again. No pairing information is stored on the Joy-Con. The Bluetooth addresses of the last used Joy-Cons are kept on your own SD card (`known-joycons` in the log directory).
- After 15 minutes without a Joy-Con 2, the app searches less frequently. Reconnecting can then take up to approximately 15 seconds.
- The C button does not exist on the Switch 1 and therefore does nothing.
- Motion controls: the first time the app is opened with a connected Joy-Con 2, it automatically measures how HOS reads the motion sensor of a virtual controller (6 seconds). To recalibrate, press `-` + `L`. The result is saved as `motion-mode` in the log directory.
- Fixed in 0.6.1: the module kept using the SD card while the console was going to sleep, which could make the console hang or restart.
- Rumble test: press `-` + `R` in the app. The first buzz is sent directly to the Joy-Con 2, the second one the way a game does it. If you only feel the first, the Switch does not pass game rumble on to virtual controllers and rumble will not work in games yet.
- If a game removes the virtual controllers when it starts, press any button on the Joy-Con 2 to bring them back.
- Logs contain the Bluetooth addresses of your controllers. Remove those before sharing a log publicly.
- Logs: `sdmc:/switch/joycon2-bridge/log.txt`. The previous log is saved as `log-previous.txt`.

## Building

The overlay uses [libultrahand](https://github.com/ppkantorski/libultrahand) (GPLv2). Clone it first:

```bash
git clone https://github.com/ppkantorski/libultrahand overlay/libultrahand
git -C overlay/libultrahand checkout 7572558d23537a983711b99686fe1f6f5782467c
```

Then build using Docker:

```bash
docker run --rm -v "$PWD":/p -w /p devkitpro/devkita64 make pakket
```

The SD card directory structure will be generated in `pakket/`.

`make test` runs the protocol and connection tests on a regular PC (GCC required).

## Project Structure

- `source/jc2_protocol.c` – Joy-Con 2 protocol, independently testable without the Switch
- `source/motion.c` – Motion conversion, gyro resting-value tracking and motion testing
- `source/ble_link.c` – Scanning, connecting and reading input through HOS BLE functions
- `sysmodule/source/players.c` – Sideways or pair
- `source/vpad.c` – Virtual controllers (hid:dbg HDLS)
- `sysmodule/` – Background module
- `overlay/` – Ultrahand/Tesla overlay
- `assets/make_icon.py` – Generates `icon.jpg`
- `app/main.c` – Control panel

Protocol research: [switch2_controller_research](https://github.com/ndeadly/switch2_controller_research) by ndeadly.

Thanks to SleepyDarlin for finding and explaining the radio time, disappearing controller and player light problems ([issue 1](https://github.com/mats55947-cmyk/Joycon-2-Bridge/issues/1)).
