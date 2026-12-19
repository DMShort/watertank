# Watershed docs

Open the .html files in a browser (on GitHub: download them, or view them
through a raw-HTML previewer). Pins match the current firmware.

## Wiring

| Board | File |
| --- | --- |
| Heltec V2 | [tank_node_wiring_v2_full.html](tank_node_wiring_v2_full.html) |
| Heltec V4 | [tank_node_wiring_v4.html](tank_node_wiring_v4.html) |

Each is the complete module: 12 V battery through the weatherproof plug,
fuse, buck and battery sense, the JSN-SR04T and DS18B20, the pump switch
box, the flow meter, every plug, and which enclosure gland each cable uses.
For a bench test on USB, skip the 12 V side and power the Heltec from its
USB socket; the sensor wiring is the same.

## Parts and enclosure

- [Watershed_buy_list.xlsx](Watershed_buy_list.xlsx) (Excel, with price columns and totals) and [buy_lists.md](buy_lists.md): pump parts, complete modules and printed-enclosure extras
  (live copy with prices: the "Watershed buy list" Claude Sheet).
- [../enclosure](../enclosure): 3D-printable tank module box and pump switch box.
  `watershed_enclosure.scad` is the OpenSCAD source (all sizes at the top);
  the STLs are ready to print (PETG/ASA, 4 walls, lids face-down);
  `watershed_enclosure_3d.html` is a 3D viewer (open it in a browser).

## Pi base station

![Pi dashboard on the 1024×600 screen](images/pi_screen_1024x600.png)
