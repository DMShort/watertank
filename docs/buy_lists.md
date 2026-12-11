# Watershed buy lists

The live copy, with price columns and totals, is the Claude Sheet
"Watershed buy list": https://claude.ai/artifact/YA4GGFbAkv6RPUNur1QPGa
(it downloads as .xlsx or CSV from the Sheet's page). This file is a
snapshot so the lists stay with the code. Prices are AUD and left for you
to fill in.

## Pump parts (one tank)

Pump switch box, plugs and flow meter for ONE tank module. The pump itself
is not included. See [the V2 full wiring](tank_node_wiring_v2_full.html) or
[the V4 wiring](tank_node_wiring_v4.html) for where each part goes.

| Item | Qty | What to look for | Where to buy |
| --- | --- | --- | --- |
| MOSFET switch module, dual AOD4184 | 2 | "15A 400W MOSFET trigger switch drive module", DC 5–36 V, trigger 3.3–20 V. One spare. For a pump over ~10 A use a 12 V 40 A automotive relay + relay module instead | AliExpress, eBay, Core Electronics |
| IP65 junction box | 1 | About 150 × 110 × 70 mm, with cable glands (or print `enclosure/pump_box.stl`) | Bunnings, Jaycar |
| Flyback diode SB560 | 2 | Schottky, 5 A 60 V (1N5822 or SB540 also fine). Across the pump output, stripe to +. One spare | Jaycar, Altronics, AliExpress |
| Waterproof inline blade fuse holder | 1 | For 2.5 mm² (12–14 AWG) wire, with cover | Supercheap Auto, Jaycar |
| Blade fuse (pump) | 3 | Size to the pump: about 1.5 × its running current (a 6 A pump takes 10 A). Spares | Supercheap Auto, Bunnings |
| Twin cable 2.5 mm² red/black (pump power) | 6 m | Tinned automotive/marine twin, UV-rated outer. Battery → switch box → pump | Supercheap Auto, Jaycar |
| Waterproof 2-pin plug + socket, 13 A+ (PUMP OUT) | 1 | Pair. Deutsch DT 2-pin kit or a heavy-duty IP67 2-pin connector for 14–16 AWG. Sockets on the switch-box side | Jaycar, Supercheap Auto, AliExpress |
| Waterproof 2-pin plug + socket, small (control cable) | 2 | Pairs. Same type as the battery plug (Superseal 1.5 style). One at the tank module (PUMP plug), one at the switch box | AliExpress, Jaycar |
| 2-core sheathed cable 0.5–0.75 mm² (control) | 5 m | Outdoor/UV-rated. Tank module → switch box | Jaycar, Bunnings |
| Flow meter, hall-effect | 1 | YF-S201 (½", 1–30 L/min) or YF-DN20 (¾") to suit the pump's hose. 5–18 V, 3 wires (red/black/yellow) | Core Electronics, Jaycar, AliExpress |
| Hose/pipe adapters for the flow meter | 2 | BSP thread to your hose barb size, with thread tape | Bunnings |
| Waterproof 3-pin plug + socket (FLOW) | 1 | Pair. Superseal 1.5 style 3-pin, so it can't be mixed up with the 2-pin plugs | AliExpress, Jaycar |
| 3-core sheathed cable 0.5 mm² (flow meter) | 3 m | Outdoor/UV-rated | Jaycar, Bunnings |
| Resistors 1 kΩ, 10 kΩ, 20 kΩ | 1 | One of each (22 kΩ instead of 20 kΩ is fine). From a ¼ W resistor kit | Jaycar, Altronics |
| Ring terminals for the battery | 4 | Insulated, 2.5 mm², hole to suit the battery posts (M6/M8) | Supercheap Auto |
| Adhesive-lined heatshrink assortment | 1 | For sealing joins and plug tails | Jaycar, Supercheap Auto |
| Dielectric grease | 1 | Small tube, for the plug seals | Supercheap Auto |

## Complete modules (Heltec V4, 12 V, with pump control)

Quantities are per module; multiply by the number of modules. The pump and
the batteries are optional. The one Pi base station serves all modules
(give each its own node ID).

| Item | Per module | What to look for | Where to buy |
| --- | --- | --- | --- |
| Heltec WiFi LoRa 32 V4, 915 MHz (standard, not R8) | 1 | ESP32-S3R2 + SX1262, 863–928 MHz high-power version. NOT the V4-R8 (different pins). Buy one first and test it with the dev firmware. Antenna included | Heltec store (heltec.org / AliExpress), OpenELAB |
| 915 MHz antenna on the box (recommended) | 1 | IPEX (u.FL) → SMA bulkhead pigtail plus a 2–3 dBi 915 MHz antenna. Keep to 3 dBi or less: the V4 can transmit up to 28 dBm | Core Electronics, AliExpress |
| JSN-SR04T waterproof ultrasonic sensor | 1 | v3.0 driver board, transducer with ~2.5 m cable | Core Electronics, Jaycar, AliExpress |
| DS18B20 waterproof temperature probe | 1 | Stainless probe, 1 m, 3 wires | Core Electronics, Jaycar |
| External OLED (not needed with the V4) | 0 | The V4 has an onboard OLED, seen through the lid window. Only for another V2 | — |
| 12 V → 5 V buck converter | 1 | MP1584 or LM2596 adjustable module, set to 5.2 V for the V4 (it loses 0.3 V in the SS34 diode), or 5.0 V for a V2. A fixed 5 V Pololu D24V10F5 also works with the V2 | Core Electronics, Jaycar, AliExpress |
| 1N5819 Schottky diode | 1 | 1 A 40 V, reverse-polarity protection | Jaycar, Altronics |
| Inline fuse holder + 1 A fuse (module) | 1 | Small blade or glass type, on the battery side of the plug | Supercheap Auto, Jaycar |
| Waterproof 2-pin plug + socket (battery lead) | 1 | Pair, Superseal 1.5 style. Sockets on the battery side | AliExpress, Jaycar |
| Enclosure for the module | 1 | Print `enclosure/tank_box.stl` + `tank_lid.stl` (PETG/ASA), or an IP65 box about 150 × 100 × 70 mm with a clear lid | Bunnings, Jaycar |
| Cable glands | 5 | PG7 (cable 3–6.5 mm), one per gland hole in the printed box | Jaycar, Bunnings |
| Prototype board + female header strips | 1 | 70 × 50 mm, so the Heltec plugs in and can be swapped without soldering | Jaycar, Altronics |
| Sensor mount for the tank lid | 1 | 20 mm PVC conduit fitting or bracket to hold the JSN transducer pointing straight down | Bunnings |
| Pump parts kit | 1 | Everything in the list above | see above |
| 12 V pump (optional) | 1 | Note its running current: it sets the pump fuse. Over ~10 A use the relay version of the switch box | Bunnings, Supercheap Auto, Burson |
| 12 V battery 20 Ah+ (optional) | 1 | AGM, or 12.8 V LiFePO4 with built-in BMS. Skip if the site already has one | Supercheap Auto, Jaycar |
| 30 W solar panel + 12 V charge controller (optional) | 1 | Controller with LOAD output and low-voltage cut-off; feed the module from LOAD | Jaycar, Supercheap Auto, Bunnings |
| Resistor kit, ¼ W | 1 kit | Per module: 1 kΩ × 2, 2 kΩ, 4.7 kΩ, 10 kΩ, 20 kΩ, 100 kΩ, 390 kΩ. One kit covers all modules | Jaycar, Altronics |
| 100 nF ceramic capacitors | 1 kit | One per module (battery sense) | Jaycar, Altronics |
| Hook-up wire 22 AWG, assorted colours | 1 kit | For wiring inside the module box | Jaycar |
| SS34 Schottky diode (V4 5 V feed) | 1 | 3 A 40 V. Between the buck and the V4's 5V pin, so battery and USB can be connected at the same time. Set the buck to 5.2 V | Jaycar, Altronics |

## Printed enclosure extras

| Item | Qty | Notes |
| --- | --- | --- |
| M3 brass heat-set inserts | 8 | 4 per box (tank box + pump box) |
| M3 × 10 pan/cap screws | 8 | Lid screws, stainless |
| M2 × 6 self-tapping screws | 4 | Proto board onto the standoffs |
| 2 mm TPU filament or foam cord | ~1.5 m | Lid seals, pressed into the rim groove |
| Clear acrylic/PETG sheet, 1 mm | 46 × 32 mm | OLED window pane, glued in with clear silicone |
| PG9 cable glands | 2 | Pump box: 12V IN and PUMP (plus a PG7 for CTRL) |
| Cable ties 3 mm | ~10 | Buck, JSN board and MOSFET module into their cradles |
