// hmxiao_case.scad - case for the carrier board HmXIAO10 with a Seeed XIAO and the ELV HM-MOD-RPI-PCB on J3: base (floor,
// walls up to the joint at the middle of the USB socket, rests, screw domes, guide of the 868 MHz wire) and lid (flat field
// for the WiFi antenna, screw columns, slots over the buttons and LEDs of the XIAO, saddle over the upper leg of the wire).
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Dirk Tostmann
//
// Version 1.3. Checked by calculation only: nothing has been printed yet.
//
// Build:     openscad -D 'cpart="base"' -o base.stl hmxiao_case.scad        (and the same with "lid")
// Assembly:  plug XIAO and radio module into the carrier, bend the wire, lower everything into the base, press the wire
//            into its slots, glue the optional WiFi antenna into the lid and plug it, close the lid, two screws from below.
//
// Drawn for MJF nylon (PA11/PA12): walls >= 1.0, details >= 0.8, gaps 0.2 to 0.4, tolerance +-0.3.
// Frame and source of the dimensions: hmxiao_layout.scad. All dimensions in mm.

include <hmxiao_layout.scad>
lpart = "none";
cversion = "v1.3";
cpart = "base";          // base | lid | screws | plug | id_base | id_lid

// ---- shell -------------------------------------------------------------------------------------------------------
wall = 2.0;  floor_t = 2.0;  lid_t = 2.0;
x0 = -6.11;  x1 = 49.3;                          // inside; -X: 0.65 beside the XIAO, +X: room for the wire
y0 = -2.84;  y1 = 39.72;                         // 0.3 and 0.35 beside the carrier
zf = -3.8;                                       // floor inside: 0.7 below the solder tips
zt = wifi_zt;                                    // ceiling inside: 0.86 above the highest point of the radio module
zb = zf - floor_t;  ztop = zt + lid_t;
split = 13.9;                                    // joint in the middle of the USB socket: the boards drop in from above
r_out = 3.0;  r_in = 1.0;  edge_ch = 0.8;        // outer edges, inner edges, chamfer of the top and bottom edge
module rrect(a0, a1, b0, b1, r) translate([a0 + r, b0 + r]) offset(r = r) square([a1 - a0 - 2 * r, b1 - b0 - 2 * r]);
module outer2() rrect(x0 - wall, x1 + wall, y0 - wall, y1 + wall, r_out);
module inner2() rrect(x0, x1, y0, y1, r_in);
module shell(z0, z1, c0, c1) hull() {            // outer body with chamfered bottom (c0) and top (c1) edge
    translate([0, 0, z0]) linear_extrude(eps) offset(r = -c0) outer2();
    translate([0, 0, z0 + c0]) linear_extrude(z1 - z0 - c0 - c1) outer2();
    translate([0, 0, z1 - eps]) linear_extrude(eps) offset(r = -c1) outer2();
}

// ---- joint: lip on the lid in a step of the base wall: wall 2.0 = lip 0.8 + gap 0.2 + rim 1.0 -------
f_t = 0.8;  f_gap = 0.2;  f_h = 2.0;  f_gz = 0.3;  f_ch = 0.2;  f_end = 0.3;
f_z0 = split - f_h;  f_zr = f_z0 - f_gz;
usb_y = x_c[1];
usb_free = 8.0;                                  // no lip beside the USB opening: +- 8 mm
module f_mask(e) difference() {
    square(200, center = true);
    translate([x0 - wall - 1, usb_y - usb_free - e]) square([wall + 2, 2 * (usb_free + e)]);
}
module lip_step() intersection() {               // step in the base with a lead-in at the rim
    union() {
        translate([0, 0, f_zr]) linear_extrude(split - f_zr + 1) offset(r = f_t + f_gap) inner2();
        hull() {
            translate([0, 0, split - f_ch]) linear_extrude(eps) offset(r = f_t + f_gap) inner2();
            translate([0, 0, split + 0.5]) linear_extrude(eps) offset(r = f_t + f_gap + f_ch + 0.5) inner2();
        }
    }
    translate([0, 0, f_zr]) linear_extrude(split) f_mask(0);
}
module lip() intersection() {                    // chamfer 0.2 at its lower edge
    hull() {
        translate([0, 0, f_z0]) linear_extrude(eps) offset(r = f_t - f_ch) inner2();
        translate([0, 0, f_z0 + f_ch]) linear_extrude(f_h - f_ch + eps) offset(r = f_t) inner2();
    }
    translate([0, 0, f_z0 - 1]) linear_extrude(f_h + 2) f_mask(f_end);
}

// ---- USB-C opening in the wall -X, half in the base, half in the lid --------------------------------------------------
usb_op = [10.4, 6.0, 1.6];                       // width, height, radius: cut only behind the wall, from x0 to x0 + 0.5;
                                                 // the pocket below is larger, so this one limits nothing
usb_pk = [14.2, 9.0, 2.6, wall];                 // pocket for the plug body (drawn: 12.85 x 7.0) and its depth. It goes
                                                 // through the whole wall: socket and plug see 14.2 x 9.0 at every depth.
                                                 // By calculation this takes a XIAO board 0.5 to 2.0 mm thick with 0.25
                                                 // of clearance (0.3 to 2.25 touching) and any overhang of the USB socket;
                                                 // below 0.57 of overhang the ceiling limits the board to 2.05
module yz_rrect(w, h, r, xa, xb, zc = split) translate([xa, usb_y, zc]) rotate([90, 0, 90]) linear_extrude(xb - xa)
    offset(r = r) square([w - 2 * r, h - 2 * r], center = true);
module usb_cut() {
    yz_rrect(usb_op[0], usb_op[1], usb_op[2], x0 - wall - 1, x0 + 0.5);
    yz_rrect(usb_pk[0], usb_pk[1], usb_pk[2], x0 - wall - 1, x0 - wall + usb_pk[3]);
}
module plug() {                                  // plug body as drawn, fully inserted
    yz_rrect(12.85, 7.0, 2.5, usb_x0 - 20, usb_x0 - 0.08, usb_z);
    yz_rrect(8.25, 2.4, 1.1, usb_x0 - 1, usb_x0 - 0.02, usb_z);
}

// ---- screws: 2.5 x 8 (T6), self-forming for plastic, from below, heads in pockets, through the two holes of the carrier
s_pos  = brd_holes;
s_seat = -brd_t - 1.0;                           // seat of the head: 1.0 of dome between head and carrier
s_len  = 8.0;  s_d = 2.5;  s_head = [5.0, 1.75];  // head: diameter measured on one screw, height [guess]
s_pock = s_head[0] + 0.6;  s_clear = 3.0;
s_dome = s_pock + 2.0;                           // dome of the base carries the carrier
s_col  = 5.0;  s_pilot = 2.2;  s_gap = 0.2;      // column of the lid ends 0.2 above the carrier; the screw closes that gap
s_tip  = s_seat + s_len;
s_col_z = s_tip + 2.0;                           // full circle around the pilot hole, up to Z 7.4
s_flat = 2.0;  s_dir = [-90, -135];              // above it a flat 2.0 from the axis towards the radio module: column 1 -Y
                                                 // (ELV board), column 2 the corner of the radio board. That leaves 1.2 to
                                                 // the module and keeps most of the section against the torque of the screw
module col(p, a) translate([p[0], p[1], 0]) intersection() {  // column with a small cone at the ceiling, outside the WiFi field
    union() {
        translate([0, 0, s_gap]) cylinder(d = s_col, h = zt - s_gap + 0.5);
        translate([0, 0, zt - 1.0]) cylinder(d1 = s_col, d2 = s_col + 1.0, h = 1.0 + eps);
    }
    union() {
        cylinder(d = s_col + 2, h = s_col_z);
        rotate(a) translate([-10, -10, s_col_z - eps]) cube([10 + s_flat, 20, zt]);
    }
}

// ---- guide of the 868 MHz wire ------------------------------------------------------------------------------------------
// Base: ribs from the floor with a tapered slot. The wire is pushed in from above and wedges at its height (ant_z for the
// 1.4 mm of the photos; 0.6 lower for 1.2 mm, 1.0 higher for 1.7 mm). Flanks of 9 degrees hold by friction.
g_x   = [9.5, 20.75, 32.0];                      // Y of the ribs on the wall +X
g_yx  = 39.6;                                    // X of the rib on the wall +Y; the wire ends 3.4 mm behind it (+-2)
g_t   = 2.0;                                     // rib thickness along the wire
g_top = ant_z + 1.9;  g_bot = ant_z - 1.3;
g_web = 1.0;                                     // web beside the slot at its upper end
g_a   = 9;
function g_w(z) = ant_d / cos(g_a) + 2 * tan(g_a) * (z - ant_z);   // slot width: touches the wire when its centre is at ant_z
module slot2() polygon([[-g_w(g_bot) / 2, g_bot], [g_w(g_bot) / 2, g_bot], [g_w(g_top) / 2, g_top - 0.01],
                        [g_w(g_top) / 2 + 0.5, g_top + 0.5], [-g_w(g_top) / 2 - 0.5, g_top + 0.5], [-g_w(g_top) / 2, g_top - 0.01]]);
module rib2(to_wall) difference() {              // section across the wire, wall on the +side
    translate([-g_w(g_top) / 2 - g_web, zf - 0.5]) square([g_w(g_top) / 2 + g_web + to_wall + 0.5, g_top - zf + 0.5]);
    slot2();
}
module wire_guide() {
    for (y = g_x) translate([ant_x, y + g_t / 2, 0]) rotate([90, 0, 0]) linear_extrude(g_t) rib2(x1 - ant_x);
    translate([g_yx - g_t / 2, ant_y, 0]) rotate([90, 0, 90]) linear_extrude(g_t) rib2(y1 - ant_y);
}
// Lid: saddle over the upper leg between radio board and wall; its mouth catches +-2.2 mm when the lid goes on
sd_x = [40.0, 42.0];
sd_w = ant_d + 0.6;                              // notch: 0.3 beside and above the wire
sd_roof = joint[2] + ant_d / 2 + 0.3;
sd_k = joint[2] - 0.4;  sd_c = 1.2;              // below this height the notch opens under 45 degrees by sd_c on each side
sd_z = sd_k - sd_c;
module saddle() translate([sd_x[0], joint[1], 0]) rotate([90, 0, 90]) linear_extrude(sd_x[1] - sd_x[0]) difference() {
    translate([-sd_w / 2 - sd_c - 1.0, sd_z]) square([sd_w + 2 * sd_c + 2.0, zt - sd_z + 0.5]);
    polygon([[-sd_w / 2, sd_roof], [sd_w / 2, sd_roof], [sd_w / 2, sd_k], [sd_w / 2 + sd_c + 1, sd_k - sd_c - 1],
             [-sd_w / 2 - sd_c - 1, sd_k - sd_c - 1], [-sd_w / 2, sd_k]]);
}

// ---- rests of the carrier (besides the two domes) and stops that take the force of the USB plug ------------------------
stop_gap = 0.3;
cx0 = brd_outline[0][0];  cx1 = brd_outline[1][0];  cy0 = brd_outline[0][1];  cy1 = brd_outline[4][1];
module rests() {
    for (y = [[15.2, 20.4], [26.4, 34.6]]) {                                            // wall -X, beside J3/J1 and below the USB
        box(x0 - 0.5, -2.6, y[0], y[1], zf - 0.5, -brd_t);
        box(x0 - 0.5, cx0 - stop_gap, y[0], y[1], zf - 0.5, 0);
    }
    for (x = [[5.5, 13.5], [24.0, 32.0]]) box(x[0], x[1], y0 - 0.5, cy0 + 1.4, zf - 0.5, -brd_t);   // wall -Y
    box(15.5, 26.5, cy1 - 1.8, y1 + 0.5, zf - 0.5, -brd_t);                              // wall +Y
    for (y = [[3.0, 8.0], [25.0, 30.0]]) {                                              // edge +X: rest and stop
        box(cx1 - 2.0, cx1 + stop_gap + 1.8, y[0], y[1], zf - 0.5, -brd_t);
        box(cx1 + stop_gap, cx1 + stop_gap + 1.8, y[0], y[1], zf - 0.5, 0);
    }
}

// ---- marking inside: H = HmXIAO, B = base, L = lid, below it the version ----------------------------------------------
id_font = "Liberation Sans:style=Bold";  id_h = 0.8;
id_base_at = [25.5, 27.5];
id_lid_at  = [3.4, 5.4];
module id2d(code, size) offset(r = 0.3, $fn = 32) offset(r = -0.3, $fn = 32) offset(delta = 0.1) {
    translate([0, 0.6]) text(code, size = size, font = id_font, spacing = 1.3, halign = "center", valign = "bottom");
    translate([0, -0.6]) text(cversion, size = size, font = id_font, spacing = 1.3, halign = "center", valign = "top");
}
module id_base3() translate([id_base_at[0], id_base_at[1], zf - 0.2]) linear_extrude(id_h + 0.2) id2d("HB", 5.5);
// lid: over the ELV board, beside the radio board, where 4 mm are free; turned by 90 degrees, mirrored to read from below
module id_lid3() translate([id_lid_at[0], id_lid_at[1], zt - id_h]) linear_extrude(id_h + 0.2) rotate(90) mirror([1, 0, 0])
    id2d("HL", 4.8);

// ---- base -----------------------------------------------------------------------------------------------------------
module base() difference() {
    union() {
        difference() {
            shell(zb, split, edge_ch, 0);
            translate([0, 0, zf]) linear_extrude(split - zf + 1) inner2();
            lip_step();
        }
        for (p = s_pos) translate([p[0], p[1], zf - 0.5]) cylinder(d = s_dome, h = -brd_t - zf + 0.5);
        rests();
        wire_guide();
        id_base3();
    }
    usb_cut();
    for (p = s_pos) translate([p[0], p[1], zb - 1]) {
        cylinder(d = s_pock, h = s_seat - zb + 1);
        cylinder(d = s_clear, h = 20, $fn = 32);
    }
}

// ---- lid ------------------------------------------------------------------------------------------------------------
btn_slot = [3.4, x_c[0] - 10.9, x_c[0] - 5.0, 6.2];   // width, X from, X to, distance from the middle of the USB socket;
                                                     // over the buttons and LEDs of the XIAO ESP32-C6
module lid() difference() {
    union() {
        difference() {
            union() {
                shell(split, ztop, 0, edge_ch);
                lip();
            }
            translate([0, 0, f_z0 - 1]) linear_extrude(zt - f_z0 + 1) inner2();
        }
        for (i = [0 : len(s_pos) - 1]) col(s_pos[i], s_dir[i]);
        saddle();
        id_lid3();
    }
    usb_cut();
    for (s = [-1, 1]) hull() for (x = [btn_slot[1] + btn_slot[0] / 2, btn_slot[2] - btn_slot[0] / 2])   // RESET and charge LED,
        translate([x, usb_y + s * btn_slot[3], zt - 1]) cylinder(d = btn_slot[0], h = lid_t + 2);       // BOOT and user LED
    for (p = s_pos) translate([p[0], p[1], 0]) cylinder(d = s_pilot, h = s_tip + 1.0, $fn = 24);
}

module screws() for (p = s_pos) translate([p[0], p[1], 0]) {
    translate([0, 0, s_seat - s_head[1]]) cylinder(d = s_head[0], h = s_head[1]);
    translate([0, 0, s_seat - eps]) cylinder(d = s_pilot - 0.1, h = s_len + eps, $fn = 24);    // core of the thread
}

if (cpart == "base")    base();
if (cpart == "lid")     lid();
if (cpart == "screws")  screws();
if (cpart == "plug")    plug();
if (cpart == "id_base") id_base3();
if (cpart == "id_lid")  id_lid3();
// main numbers
echo(str("CHECK inner ", [x0, x1, y0, y1, zf, zt], " outer_z ", [zb, ztop], " split ", split, " wall ", wall));
echo(str("CHECK screws ", s_pos, " seat ", s_seat, " tip ", s_tip, " col_z ", s_gap, " usb_y ", usb_y, " usb_z ", usb_z));
echo(str("case ", cversion, ": inside ", x1 - x0, " x ", y1 - y0, " x ", zt - zf, ", outside ", x1 - x0 + 2 * wall, " x ",
         y1 - y0 + 2 * wall, " x ", ztop - zb, " mm; joint Z ", split, "; screw tip Z ", s_tip, ", thread ", s_tip - s_gap, " mm"));
