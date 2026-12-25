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

- Each Joy-Con 2 appears as a separate Joy-Con (L) or (R). To pair them, use "Change Grip/Order" and press L and R simultaneously. In the app, you can use `-` + `A` to combine them into a single Pro Controller.
- Two controllers at once: press SYNC on both controllers shortly after each other. After detecting the first controller, the app searches for a second one for another 8 seconds. If one is already connected, hold SL + SR on it for 3 seconds first. Searching while a controller is connected is not supported, as it causes Bluetooth to crash.
- Pairing is also possible through "Change Grip/Order". The app alternates between its own search and the Switch's built-in search.
- HOS probably clears SL and SR inputs from virtual Joy-Cons, making it difficult to use a single Joy-Con sideways. In Pro Controller mode, SL and SR work as L and R for a single Joy-Con.
- After sleep mode or disconnection, SYNC must be pressed again. No pairing information is stored on the Joy-Con.
- After three minutes without a Joy-Con 2, the app searches less frequently. Reconnecting can then take up to approximately 15 seconds.
- The C button does not exist on the Switch 1 and therefore does nothing.
- Motion controls: the first time the app is opened with a connected Joy-Con 2, it automatically measures how HOS reads the motion sensor of a virtual controller (6 seconds). To recalibrate, press `-` + `L`. The result is saved as `motion-mode` in the log directory.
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
- `source/vpad.c` – Virtual controllers (hid:dbg HDLS)
- `sysmodule/` – Background module
- `overlay/` – Ultrahand/Tesla overlay
- `assets/make_icon.py` – Generates `icon.jpg`
- `app/main.c` – Control panel

Protocol research: [switch2_controller_research](https://github.com/ndeadly/switch2_controller_research) by ndeadly.
