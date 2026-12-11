// =====================================================================
//  Watershed tank module enclosure (Heltec V4 build) - parametric
//
//  Parts (set `part` or use the -D option on the command line):
//    "tank_box"   tank module box: proto board with the Heltec V4, 5 V buck,
//                 JSN-SR04T driver board, 5 cable glands, SMA antenna
//    "tank_lid"   its lid, with a window over the Heltec's OLED
//    "pump_box"   pump switch box: MOSFET module, 3 cable glands
//    "pump_lid"   its lid
//    "assembly"   everything laid out, for a look (don't print this)
//
//  Mount the box upright on a post or the tank: glands at the BOTTOM
//  (rain runs off them), antenna on TOP, lid facing you.
//
//  All sizes in mm. Measure your own boards and change the numbers in
//  "Your parts" if they differ - everything else follows.
//
//  Print: PETG or ASA (not PLA: it softens in the sun), 0.2 mm layers,
//  4 walls, 25 % infill. No supports needed for the boxes; print lids
//  window-side down. M3 heat-set inserts in the box corners
//  (or 2.8 mm holes for M3 self-tappers: set insert_d = 2.8).
// =====================================================================

part = "assembly";

/* ---------------- Your parts ---------------- */
// prototype board the Heltec V4 plugs into (female headers)
proto      = [70, 50, 1.6];   // 5 x 7 cm proto board
proto_hole_inset = 2.5;       // hole centre from each edge
proto_hole_d     = 2.0;       // M2 (use 2.6 for M2.5)
heltec     = [51.7, 25.4];    // Heltec WiFi LoRa 32 V4
heltec_top = 24;              // proto board to top of the Heltec's OLED
// OLED window in the lid, centred on the Heltec (generous: covers V3/V4)
oled_win   = [38, 24];

buck       = [43, 21.5];      // LM2596 module (MP1584: 22.5 x 17)
jsn_board  = [42, 29];        // JSN-SR04T driver board
mosfet     = [34, 17];        // dual AOD4184 MOSFET module (pump box)

// cable glands: PG7 = 12.5 mm hole (cable 3-6.5 mm), PG9 = 15.5 mm (4-8 mm)
pg7_hole   = 12.5;
pg9_hole   = 15.5;
sma_hole   = 6.6;             // SMA bulkhead, with a flat
sma_flat   = 5.9;

/* ---------------- Box settings ---------------- */
wall       = 2.8;
floor_t    = 3;
lid_t      = 3;
corner_r   = 5;
boss_d     = 9;               // corner screw bosses
insert_d   = 4.2;             // M3 heat-set insert hole (2.8 for self-tappers)
insert_depth = 8;
lid_screw_d  = 3.4;
lid_head_d   = 6.2;           // M3 cap/pan head counterbore
gasket_w   = 2.2;             // groove in the rim for 2 mm TPU/foam cord
gasket_h   = 1.6;
tongue_w   = 1.4;             // lid tongue that presses the gasket
tongue_h   = 1.4;
standoff_h = 6;               // under the proto board
tab_len    = 14;              // mounting tabs (top and bottom)
tab_slot   = [5.5, 10];       // screw slot in each tab

$fn = 48;

/* ---------------- Tank box layout ---------------- */
tank_in = [130, 95, 46];      // inside size: x (width), y (height), z (depth)

// x, y of each part's lower-left corner inside the box (y = 0 is the bottom wall)
proto_at = [6, 38];
buck_at  = [83, 63];
jsn_at   = [83, 24];

// bottom-wall glands: x position, hole, label
tank_glands = [
  [18,  pg7_hole, "BATT"],
  [40,  pg7_hole, "PUMP"],
  [62,  pg7_hole, "FLOW"],
  [87,  pg7_hole, "LEVEL"],
  [112, pg7_hole, "TEMP"],
];
gland_z  = 22;                // height of the gland centres above the floor
sma_x    = proto_at[0] + proto[0] / 2;   // antenna above the Heltec

/* ---------------- Pump box layout ---------------- */
pump_in  = [90, 62, 36];
mosfet_at = [26, 26];
pump_glands = [
  [18, pg9_hole, "12V IN"],
  [45, pg7_hole, "CTRL"],
  [72, pg9_hole, "PUMP"],
];
pump_gland_z = 17;

// =====================================================================
//  helpers
// =====================================================================
module rbox(size, r) {            // rounded-corner box (rounded in plan)
  hull() for (x = [r, size[0] - r], y = [r, size[1] - r])
    translate([x, y, 0]) cylinder(r = r, h = size[2]);
}

module outer_size(inn) { children(); }
function outside(inn) = [inn[0] + 2 * wall, inn[1] + 2 * wall, inn[2] + floor_t];

// corner boss positions (inside the walls)
function bosses(inn) = [
  [wall + boss_d / 2 - 1, wall + boss_d / 2 - 1],
  [wall + inn[0] - boss_d / 2 + 1, wall + boss_d / 2 - 1],
  [wall + boss_d / 2 - 1, wall + inn[1] - boss_d / 2 + 1],
  [wall + inn[0] - boss_d / 2 + 1, wall + inn[1] - boss_d / 2 + 1]];

// a cradle: low rim around a module plus two cable-tie slots through the floor
module cradle(size, at) {
  rim = 1.6; h = 4;
  translate([wall + at[0], wall + at[1], floor_t]) difference() {
    translate([-rim - 0.4, -rim - 0.4, 0]) cube([size[0] + 2 * rim + 0.8, size[1] + 2 * rim + 0.8, h]);
    translate([-0.4, -0.4, -1]) cube([size[0] + 0.8, size[1] + 0.8, h + 2]);
    // gaps in the rim so wires and solder joints clear
    translate([size[0] * 0.3, -rim - 1, 1.5]) cube([size[0] * 0.4, size[1] + 2 * rim + 2, h]);
  }
}
// cable-tie slots under a cradle (cut from the floor)
module tie_slots(size, at) {
  for (fx = [0.2, 0.8])
    translate([wall + at[0] + size[0] * fx - 1.75, wall + at[1] - 3, -1]) {
      cube([3.5, 2, floor_t + 2]);
      translate([0, size[1] + 4, 0]) cube([3.5, 2, floor_t + 2]);
    }
}

module standoffs(at) {
  for (x = [proto_hole_inset, proto[0] - proto_hole_inset], y = [proto_hole_inset, proto[1] - proto_hole_inset])
    translate([wall + at[0] + x, wall + at[1] + y, floor_t]) difference() {
      cylinder(d = 6, h = standoff_h);
      cylinder(d = proto_hole_d * 0.85, h = standoff_h + 1);   // M2 self-tapping
    }
}

// mounting tabs on the back (floor) plane, top and bottom
module tabs(inn) {
  o = outside(inn);
  for (sy = [-1, 1]) {
    y0 = sy < 0 ? -tab_len : o[1];
    translate([o[0] / 2 - 22, y0, 0]) difference() {
      hull() {
        translate([0, sy < 0 ? tab_len - 1 : 0, 0]) cube([44, 1, 4]);
        translate([6, sy < 0 ? 4 : tab_len - 10, 0]) cylinder(r = 6, h = 4);
        translate([38, sy < 0 ? 4 : tab_len - 10, 0]) cylinder(r = 6, h = 4);
      }
      // screw slot and two cable-tie slots
      translate([22, sy < 0 ? 6 : tab_len - 6, -1]) hull() {
        translate([0, -tab_slot[1] / 2 + tab_slot[0] / 2, 0]) cylinder(d = tab_slot[0], h = 6);
        translate([0,  tab_slot[1] / 2 - tab_slot[0] / 2, 0]) cylinder(d = tab_slot[0], h = 6);
      }
      for (x = [6, 38]) translate([x - 2, (sy < 0 ? 6 : tab_len - 6) - 1.5, -1]) cube([4, 3, 6]);
    }
  }
}

// embossed label on the outside of the bottom wall (y = 0 face)
module wall_label(x, z, txt) {
  translate([x, 0.01, z]) rotate([90, 0, 0])
    linear_extrude(0.7) text(txt, size = 4.2, halign = "center", valign = "center",
                             font = "Liberation Sans:style=Bold");
}

// =====================================================================
//  generic box and lid
// =====================================================================
module box(inn, glands, gz) {
  o = outside(inn);
  difference() {
    union() {
      difference() {
        rbox(o, corner_r);
        translate([wall, wall, floor_t]) rbox([inn[0], inn[1], inn[2] + 1], max(corner_r - wall, 0.5));
        // gasket groove in the rim
        translate([0, 0, o[2] - gasket_h]) difference() {
          translate([wall / 2 - gasket_w / 2, wall / 2 - gasket_w / 2, 0])
            rbox([o[0] - wall + gasket_w, o[1] - wall + gasket_w, gasket_h + 1], corner_r - wall / 2 + gasket_w / 2);
          translate([wall / 2 + gasket_w / 2, wall / 2 + gasket_w / 2, -1])
            rbox([o[0] - wall - gasket_w, o[1] - wall - gasket_w, gasket_h + 3], corner_r - wall / 2 - gasket_w / 2);
        }
      }
      // corner bosses
      for (b = bosses(inn)) translate([b[0], b[1], 0]) cylinder(d = boss_d, h = o[2] - gasket_h - 0.2);
      // reinforcement pads round the glands (inside)
      for (g = glands) translate([wall + g[0], wall - 0.01, floor_t + gz]) rotate([-90, 0, 0])
        cylinder(d = g[1] + 9, h = 1.2, center = false);
      tabs(inn);
      // labels
      for (g = glands) wall_label(wall + g[0], floor_t + gz + g[1] / 2 + 6.5, g[2]);
    }
    // insert holes
    for (b = bosses(inn)) translate([b[0], b[1], o[2] - gasket_h - insert_depth]) cylinder(d = insert_d, h = insert_depth + 5);
    // gland holes through the bottom wall
    for (g = glands) translate([wall + g[0], wall + 2, floor_t + gz]) rotate([90, 0, 0])
      cylinder(d = g[1], h = wall + 6);
    // drain hole at the lowest point (between the first two glands)
    translate([wall + (glands[0][0] + glands[1][0]) / 2, wall + 1, floor_t + 1.2]) rotate([90, 0, 0])
      cylinder(d = 2.2, h = wall + 4);
  }
}

module lid(inn, window = undef, window_at = undef) {
  o = outside(inn);
  difference() {
    union() {
      rbox([o[0], o[1], lid_t], corner_r);
      // tongue that sits in the gasket groove (pressing the cord)
      translate([0, 0, -tongue_h]) difference() {
        translate([wall / 2 - tongue_w / 2, wall / 2 - tongue_w / 2, 0])
          rbox([o[0] - wall + tongue_w, o[1] - wall + tongue_w, tongue_h + 0.01], corner_r - wall / 2 + tongue_w / 2);
        translate([wall / 2 + tongue_w / 2, wall / 2 + tongue_w / 2, -1])
          rbox([o[0] - wall - tongue_w, o[1] - wall - tongue_w, tongue_h + 3], corner_r - wall / 2 - tongue_w / 2);
      }
    }
    // screw holes + counterbores
    for (b = bosses(inn)) translate([b[0], b[1], -tongue_h - 1]) {
      cylinder(d = lid_screw_d, h = lid_t + tongue_h + 3);
      translate([0, 0, tongue_h + 1 + lid_t - 1.6]) cylinder(d = lid_head_d, h = 3);
    }
    // OLED window: through hole, and a 1.2 mm recess inside for a clear
    // acrylic/PETG pane (window + 8 mm), glued in with clear silicone
    if (window != undef) translate([window_at[0], window_at[1], 0]) {
      translate([-window[0] / 2, -window[1] / 2, -tongue_h - 1]) cube([window[0], window[1], lid_t + tongue_h + 2]);
      translate([-window[0] / 2 - 4, -window[1] / 2 - 4, -tongue_h - 1]) cube([window[0] + 8, window[1] + 8, tongue_h + 1 + 1.2]);
    }
    // name on the lid
    translate([o[0] - 8, 7, lid_t - 0.6]) linear_extrude(1)
      text("WATERSHED", size = 5, halign = "right", font = "Liberation Sans:style=Bold");
  }
}

// =====================================================================
//  tank module box
// =====================================================================
module tank_box() {
  o = outside(tank_in);
  difference() {
    union() {
      box(tank_in, tank_glands, gland_z);
      standoffs(proto_at);
      cradle(buck, buck_at);
      cradle(jsn_board, jsn_at);
      // pad round the antenna hole (inside)
      translate([wall + sma_x, o[1] - wall + 0.01, floor_t + 30]) rotate([90, 0, 0]) cylinder(d = 14, h = 1.2);
    }
    tie_slots(buck, buck_at);
    tie_slots(jsn_board, jsn_at);
    // SMA antenna bulkhead in the top wall (D-shaped hole)
    translate([wall + sma_x, o[1] - wall - 2, floor_t + 30]) rotate([-90, 0, 0])
      intersection() {
        cylinder(d = sma_hole, h = wall + 6);
        translate([-sma_hole / 2, -sma_flat / 2, 0]) cube([sma_hole, sma_flat + 1, wall + 6]);
      }
  }
}

// lid window centred on the Heltec (which is centred on the proto board).
// The lid is modelled the way it sits on the box; the STL is flipped for printing.
function tank_window_at() = [wall + proto_at[0] + proto[0] / 2, wall + proto_at[1] + proto[1] / 2];

module tank_lid() { lid(tank_in, oled_win, tank_window_at()); }

// =====================================================================
//  pump switch box
// =====================================================================
module pump_box() {
  difference() {
    union() {
      box(pump_in, pump_glands, pump_gland_z);
      cradle(mosfet, mosfet_at);
      // screw-terminal block / Wago spot for the flyback diode joint
      translate([wall + 62, wall + 34, floor_t]) cube([20, 2, 4]);
    }
    tie_slots(mosfet, mosfet_at);
  }
}
module pump_lid() { lid(pump_in); }

// =====================================================================
//  stand-ins for the assembly view
// =====================================================================
module ghosts() {
  color("seagreen", 0.85) translate([wall + proto_at[0], wall + proto_at[1], floor_t + standoff_h]) cube([proto[0], proto[1], proto[2]]);
  color("whitesmoke", 0.9) translate([wall + proto_at[0] + (proto[0] - heltec[0]) / 2, wall + proto_at[1] + (proto[1] - heltec[1]) / 2, floor_t + standoff_h + 10])
    cube([heltec[0], heltec[1], 11]);
  color("royalblue", 0.85) translate([wall + buck_at[0], wall + buck_at[1], floor_t + 1]) cube([buck[0], buck[1], 12]);
  color("steelblue", 0.85) translate([wall + jsn_at[0], wall + jsn_at[1], floor_t + 1]) cube([jsn_board[0], jsn_board[1], 8]);
}

// lids print face-down: flip over, tongue up
module print_flip() { translate([0, 0, lid_t]) rotate([180, 0, 0]) children(); }

if (part == "tank_box") tank_box();
else if (part == "tank_lid") print_flip() tank_lid();
else if (part == "pump_box") pump_box();
else if (part == "pump_lid") print_flip() pump_lid();
else if (part == "assembly") {
  color("lightgray") tank_box();
  ghosts();
  o = outside(tank_in);
  // lid shown lifted off, flipped the way it goes on
  color("gainsboro", 0.55) translate([0, 0, o[2] + 40]) tank_lid();
  translate([o[0] + 40, 0, 0]) { color("lightgray") pump_box();
    color("orange", 0.85) translate([wall + mosfet_at[0], wall + mosfet_at[1], floor_t + 1]) cube([mosfet[0], mosfet[1], 10]); }
}
