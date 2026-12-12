# AwayWatch, PC version

The board's firmware running on Windows, for trying things before flashing:
the screen in a terminal, the two buttons on the keyboard, and the laptop's own
WiFi and Bluetooth instead of the board's radio. The firmware's own .cpp files
compile unchanged; `pc\shim` stands in for the ESP32's headers and `pc\src`
for the parts only a board has.

## Build and run

```powershell
pc\build.ps1 -Run
```

`pc\build.ps1` builds only what changed (a quick compile check too). It needs
llvm-mingw in `..\..\tools\llvm-mingw` (next to the AwayWatch folder) and the
board's Arduino libraries (TFT_eSPI, ArduinoJson). Output:
`pc\build\awaywatch-pc.exe` and `awaywatch-ble.exe` (the Bluetooth listener).

The PC version keeps its "flash" (settings, PIN hash, logs) in
`%USERPROFILE%\.awaywatch\pc`, or wherever `--data DIR` says. Delete that
folder to start fresh.

## Keys

| Key | Button |
|---|---|
| Down | lower button: next / scroll |
| Up | upper button: next main page (Home, Detect, WiFi, Bluetooth, Radar, iPhone, Battery); in other apps open / do |
| Shift + Up | hold upper: the menu (in the menu: back where you were) |
| Shift + Down | hold lower: previous / second action |
| Up + Down held | games: quit |
| `:` | type a serial command, e.g. `open Detect`, `inject 3`, `battmv 3700` (pretend a battery at 3.7 V; `battmv 0` = USB) |
| Tab | full / compact view |
| Esc | quit |

Make the terminal big (or zoom out with Ctrl + minus): the full view needs 320 x 94 characters.

## Trying the detector

Real detections need the real gear nearby. To see the alert card and verdicts
without it:

- `:inject 0` to `:inject 6` pretends a device of that type was heard
  (0 tracker, 1 ALPR camera, 2 body camera, 3 camera glasses, 4 drone,
  5 skimmer module, 6 hacking gadget).
- The test files replay made-up radios that match the real signatures:

```powershell
pc\build\awaywatch-pc.exe --fake-wifi pc\tests\fake-wifi.txt --fake-ble pc\tests\fake-ble.txt
```

## Scripted tests

```powershell
pc\build\awaywatch-pc.exe --headless --data $env:TEMP\aw-test --script pc\tests\smoke.txt --fake-wifi pc\tests\fake-wifi.txt --fake-ble pc\tests\fake-ble.txt
```

`smoke.txt` walks through the alert card, Home, Detect, ignoring a device,
Alert settings, setting a PIN (1111), locking, a wrong PIN and unlocking; it
saves screenshots in `<data>\snaps`. `all-pages.txt` opens every app once.

## What differs from the board

- **WiFi: 2.4, 5 and 6 GHz** (the board hears 2.4 GHz only). Windows needs
  Location on for WiFi scans (Settings > Privacy & security > Location).
- **Bluetooth: listening only**, through Windows. The iPhone page needs the board.
- **Not on a PC:** anything that listens to raw WiFi frames (Windows has no
  monitor mode): Attack watch's WiFi part, Leak watch, Hidden cameras. They
  say "needs the board".
- **Fake hotspots** asks Windows for a scan of a made-up name; it still asks
  you to confirm first, as on the board.
- No awaywatch_config.h: "your network" is the one the PC is on.
