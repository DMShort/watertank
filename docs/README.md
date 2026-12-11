# Watershed docs

Open the .html files in a browser (on GitHub: download them, or view them
through a raw-HTML previewer). Pins match the current firmware.

## Wiring

| Board | File | What it covers |
| --- | --- | --- |
| Heltec V2 | [tank_node_wiring_v2_basic.html](tank_node_wiring_v2_basic.html) | Sensors + Li-ion battery, the original build |
| Heltec V2 | [tank_node_wiring_v2_usb.html](tank_node_wiring_v2_usb.html) | Sensors, powered from USB |
| Heltec V2 | [tank_node_wiring_v2_12v.html](tank_node_wiring_v2_12v.html) | 12 V battery through the weatherproof plug, buck, battery sense |
| Heltec V2 | [tank_node_wiring_v2_full.html](tank_node_wiring_v2_full.html) | **Complete:** 12 V, sensors, pump switch box, flow meter, plugs, enclosure glands |
| Heltec V4 | [tank_node_wiring_v4.html](tank_node_wiring_v4.html) | **Complete:** the same on the V4 (SS34 feed, onboard OLED, new pins) |

## Parts and enclosure

- [buy_lists.md](buy_lists.md): pump parts, complete modules and printed-enclosure extras
  (live copy with prices: the "Watershed buy list" Claude Sheet).
- [../enclosure](../enclosure): 3D-printable tank module box and pump switch box.
  `watershed_enclosure.scad` is the OpenSCAD source (all sizes at the top);
  the STLs are ready to print (PETG/ASA, 4 walls, lids face-down).

## Pi base station

![Pi dashboard on the 1024×600 screen](images/pi_screen_1024x600.png)
