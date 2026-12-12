# AwayWatch

A pocket detector for the LilyGO T-Display-S3: surveillance gear, trackers and
WiFi attacks around you, plus tools and games. HomeWatch's second version,
built to work **on its own**: no PC companion, nothing that needs a script
running on a computer.

## What it does

- **Detect** (in the background, whatever page is open):
  - trackers following you (AirTag away from its owner, Tile, SmartTag, Google)
  - licence-plate cameras (Flock), body cameras and tasers (Axon)
  - camera glasses (Meta / Ray-Ban Meta)
  - drones broadcasting Remote ID
  - card-skimmer Bluetooth modules
  - hacking gadgets (Flipper Zero, Pwnagotchi, WiFi Pineapple)

  Each finding has a confidence (high / medium / low) and a verdict: NEW, MET
  BEFORE, FOLLOWING, SPAM FLOOD. See [docs/SIGNATURES.md](docs/SIGNATURES.md)
  for what it looks for and the sources.
- **Alerts**: a card pops up for a new finding. Snooze that device (10 min,
  1 h, 4 h) or ignore it forever. Alert settings: snooze everything, filter by
  confidence or type, auto-snooze a device that keeps alerting, log only.
- **Also kept from HomeWatch:** Hidden cameras, Attack watch (deauth floods,
  Bluetooth spam), Leak watch, Finder, Radar, Signal walker, the WiFi and
  Bluetooth lists, Channel planner, Device history, My network, Fake hotspots,
  the iPhone page, the tools, and every game.
- **Lock & privacy**: 4-digit PIN, at start and when the screen goes off;
  waits that grow after wrong PINs; wipe after 10 wrong; a duress PIN that
  unlocks but quietly wipes; privacy mode masks addresses and names on screen.
- **Battery saver**: on battery the background watch listens 20 s every 2 minutes.

## The buttons

**Main pages**, cycled with the upper button like HomeWatch: Home, Detect,
WiFi, Bluetooth, Radar, iPhone, Battery. The header shows where you are
("2/7"), and a battery icon at the right (a lightning bolt on USB power). Hold
upper for the menu; holding upper in the menu goes back where you were.
Settings picks which pages are in the cycle ("Cycle: ...") and which one the
board starts on ("Start on").

| | tap | hold |
|---|---|---|
| upper, on a main page | next main page | the menu |
| upper, in other apps | open / do | back to the menu |
| lower | next / scroll | previous, or the page's second action |

Home: lower switches the card (Nearby, Latest, Board); hold lower locks (with a
PIN set). Detect: lower goes down the list, hold lower opens a finding's card.
Battery: lower switches between Now (voltage, last hour) and Health (an
estimate from full-charge runtime, charge cycles and voltages; the board has no
current sensor, so it learns over a few full charges).
Games use both buttons; hold both for 1 s to quit.

## Build

Try it on the PC first: [pc/README.md](pc/README.md).

```powershell
pc\build.ps1 -Run
```

For the board (arduino-cli with the esp32 core 2.0.14, TFT_eSPI with Setup206):

```powershell
tools\hw.ps1 compile
```

```powershell
tools\hw.ps1 flash -Port COM4
```

WiFi is optional. Copy `firmware/AwayWatch/awaywatch_config.example.h` to
`awaywatch_config.h` only if you want the clock set from the internet or My
network to check a network. Type the details there yourself; the file is ignored by git.

## Not possible on this board

- logging to an SD card, wardriving with GPS, LoRa / mesh: no SD slot, GPS or LoRa radio
- Bluetooth Classic devices (most card skimmers): the ESP32-S3 only has Bluetooth LE
- Remote ID over WiFi and Bluetooth 5 long range: not yet

Not done (yet): over-the-air updates with rollback (no update server), making a
tracker ring (it would mean connecting to someone's device), WiFi motion sensing.
