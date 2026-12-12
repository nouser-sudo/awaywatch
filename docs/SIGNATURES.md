# What AwayWatch looks for, and why

Every line of `firmware/AwayWatch/signatures.h`, with its source and its
false-alarm risk. The scan is passive: the board only hears what devices
broadcast anyway (WiFi beacons, Bluetooth LE adverts). It cannot hear
Bluetooth Classic.

Confidence:
- **high**: an official registry or spec number that only that kind of device uses
- **medium**: consistent public research, or a registry number that sibling products share
- **low**: a hint that ordinary gadgets share too (off by default: alerts start at medium)

## Licence-plate cameras (Flock Safety)

| Signal | Value | Conf. | Notes |
|---|---|---|---|
| BLE name | `FS Ext Battery` | medium | the camera's external battery reports over BLE. ESP32 Marauder wiki "Flock-Sniff"; flock-you detection list |
| WiFi name | starts `Flock` | medium | only broadcast in setup / troubleshooting mode, so often silent |
| BLE / WiFi name | `Pigvision`, `Penguin` | low | community lists only; "Penguin" is a common word |

Left out on purpose: the MAC prefixes some lists give (70:C9:4E, 3C:91:80,
D8:F3:BC are Liteon; 58:8E:81, EC:1B:BD are Silicon Labs). Those makers' parts
are in millions of laptops and gadgets, so they would raise constant false alarms.

## Body cameras, tasers (Axon, formerly TASER International)

| Signal | Value | Conf. | Source |
|---|---|---|---|
| MAC prefix (WiFi, and BLE public address) | 00:25:DF | high | IEEE MA-L registry: Axon Enterprise (TASER International) |
| BLE company ID | 0x034D | high | Bluetooth SIG company identifiers: "TASER International, Inc." |
| BLE service UUID | 0xFC81 | medium | Bluetooth SIG member UUIDs: Axon Enterprise. Registered; not confirmed that cameras advertise it |

Axon gear is reported to keep its real (public) address, so the prefix match is reliable.

## Camera glasses (Meta / Ray-Ban Meta)

| Signal | Value | Conf. | Source |
|---|---|---|---|
| BLE service UUID | 0xFD5F | medium | Bluetooth SIG member UUIDs: Meta Platforms Technologies |
| BLE company ID | 0x058E | medium | Bluetooth SIG: Meta Platforms Technologies, LLC |
| BLE company ID | 0x0D53 | medium | Bluetooth SIG: Luxottica Group |
| BLE company ID | 0x01AB | low | Bluetooth SIG: Meta Platforms, Inc. (many Meta products) |

Quest headsets and other Meta hardware share these, so the card says
"Meta glasses / headset". Reports say the glasses advertise mostly when
switched on or pairing: a pair in use may be silent.

## Drones (Remote ID)

| Signal | Value | Conf. | Source |
|---|---|---|---|
| BLE service data UUID | 0xFFFA (then app code 0x0D) | high | Bluetooth SIG SDO UUIDs: "ASTM Remote ID"; opendroneid receiver code |

Not covered yet: Remote ID over WiFi beacons (vendor element FA:0B:BC, type
0x0D), which needs the raw-frame listener, and Bluetooth 5 long-range adverts
(Coded PHY), which need extended scanning. DJI's own OcuSync DroneID is not
WiFi or Bluetooth and can't be heard.

## Card-skimmer modules

| Signal | Value | Conf. | Notes |
|---|---|---|---|
| BLE name | `HC-08`, `HMSoft` (HM-10), `JDY-08`, `BT05` | low | default names of cheap serial BLE modules (vendor datasheets) |
| BLE name | `HC-05`, `HC-06` | low | these are normally Bluetooth Classic and can't be heard; kept for LE clones |

Most real skimmers found so far use HC-05/06 over Bluetooth Classic, which this
scan can't hear. Hobby gadgets use the same modules, so these are low
confidence: a default module name **at a fuel pump or cash machine** is what matters.
The shared service UUID 0xFFE0 is deliberately not used (thousands of LED
strips and car dongles use it).

## Hacking gadgets

| Signal | Value | Conf. | Source |
|---|---|---|---|
| BLE service UUID | 0x3081 / 0x3082 / 0x3083 (0x3080 = colour unknown) | high (0x3080 medium) | Flipper Zero firmware source (serial profile); facts only |
| BLE company ID | 0x0E29 | high | Bluetooth SIG: Flipper Devices Inc. |
| BLE name | starts `Flipper` | medium | Flipper firmware: "Flipper <name>" |
| WiFi address | de:ad:be:ef:de:ad | high | pwngrid source (Pwnagotchi's beacons) |
| MAC prefix | 00:13:37 | low | registered to Orient Power Home Network; only community reports tie it to the WiFi Pineapple |

Custom firmware can rename or silence any of these. A Flipper sending
Bluetooth spam pretends to be Apple/Samsung/Microsoft gear from random
addresses: that shows as a SPAM FLOOD (many new ones in a minute), and in
Attack watch.

## Trackers

From the scanner's own recognition (`scan_ble.cpp`): Apple Find My away from
its owner (high), Tile, Samsung SmartTag, Google Find My Device (medium).
Find My items next to their owner are not counted. Other people's trackers
pass by all day, so a tracker alerts only when it is **FOLLOWING** you.

## Verdicts

- **NEW**: first time this device was found (on this board, ever).
- **MET BEFORE**: found on an earlier start of the board. Devices with
  changing (private) addresses can't be recognised across days.
- **FOLLOWING**: heard for 10+ minutes without a 3-minute break, or back
  again after a break over a span of 15+ minutes.
- **SPAM FLOOD**: 6+ new devices of one kind within a minute (someone faking them).

Facts were collected from public registries, specs and research write-ups. No
code was copied from GPL projects (SquachWatch, flock-you, Flipper firmware,
pwngrid).
