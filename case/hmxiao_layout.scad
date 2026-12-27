// hmxiao_layout.scad - everything that sits in the HmXIAO case: carrier board HmXIAO10, Seeed XIAO ESP32-C6, ELV
// HM-MOD-RPI-PCB with its original 868 MHz wire antenna, WiFi antenna (flexible board) for the lid.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Dirk Tostmann
//
// None of these parts was measured with a caliper. Where the numbers come from:
//   [data]   ELV manual of the HM-MOD-RPI-PCB, Seeed data sheets of the two WiFi antennas, data sheets of the connectors
//   [STEP]   Seeed's 3D model of the XIAO ESP32-S3, taken over for the C6
//   [PCB]    Seeed's KiCad board of the XIAO ESP32-C6 and its pinout picture: places of buttons, LEDs, U.FL, antenna
//   [photo]  photos of the ELV manual, scale from the 2.54 mm header; +-0.3 mm, heights +-0.3 mm
//   [guess]  usual value, not documented for this part
//
// Frame: origin = pin 1 of J3 on the top side of the carrier. X from the header to the radio module and its antenna,
// Y from pin 1 to pin 11, Z up. The carrier lies at Z = -1.6 ... 0.

include <board_data.scad>

lpart = "all";        // all | none | carrier | xiao | module | wire | wifi | one colour of them: xiao_pcb xiao_metal xiao_small
                      // mod_pcb mod_black mod_metal mod_cap
$fn = 48;
eps = 0.01;
module box(x0, x1, y0, y1, z0, z1) translate([x0, y0, z0]) cube([x1 - x0, y1 - y0, z1 - z0]);

// ---- carrier -----------------------------------------------------------------------------------------------------
sock_h  = 8.5;        // [data] socket PM254V-11-07-H85
hdr_h   = 2.5;        // [data] plastic of the header PZ254V-12-12P, pins 6.0 above it
pin_bot = 1.5;        // solder tips below the carrier: 3 mm tails minus 1.6 mm board [data]
function row(c, n) = [for (i = [0 : n - 1]) [c[0] + (i - (n - 1) / 2) * 2.54, c[1]]];
j12_pins = concat(row(j1_at, 7), row(j2_at, 7));
j3_pins  = [for (i = [0 : 5], s = [0, -2.54]) [s, i * 2.54]];

module carrier_board() difference() {
    translate([0, 0, -brd_t]) linear_extrude(brd_t) polygon(brd_outline);
    for (h = brd_holes) translate([h[0], h[1], -brd_t - 1]) cylinder(d = brd_hole_d, h = brd_t + 2);
}
module solder_tips() for (p = concat(j12_pins, j3_pins)) translate([p[0], p[1], -brd_t - pin_bot])
    cylinder(d1 = 0.9, d2 = 1.9, h = pin_bot + 0.05, $fn = 16);
module connectors() {                            // J4, R3, R4, C1 and C2 are not drawn: they lie below the radio module
    for (c = [j1_at, j2_at]) box(c[0] - 8.89, c[0] + 8.89, c[1] - 1.26, c[1] + 1.26, -eps, sock_h);
    box(j3_at[0] - 2.54, j3_at[0] + 2.54, j3_at[1] - 7.62, j3_at[1] + 7.62, -eps, hdr_h);
    for (c = [r1_at, r2_at]) box(c[0] - 0.4, c[0] + 0.4, c[1] - 0.8, c[1] + 0.8, -eps, 0.45);
}
module j3_gold() for (p = j3_pins) box(p[0] - 0.32, p[0] + 0.32, p[1] - 0.32, p[1] + 0.32, hdr_h - eps, hdr_h + 6.0);

// ---- Seeed XIAO ESP32-C6 in the sockets, USB towards -X ------------------------------------------------------------
x_c   = [j1_at[0] - 0.0635, (j1_at[1] + j2_at[1]) / 2];   // centre of the XIAO board [PCB]: 0.06 beside the pins
x_l   = 20.955;  x_w = 17.78;   // [STEP][PCB]
x_t   = 1.25;                   // [STEP]; the case takes 0.5 to 2.0
x_z0  = sock_h + 2.54;          // underside: plastic of the XIAO's own pin header on the socket
x_z1  = x_z0 + x_t;
usb_over = 1.54;                // [PCB] socket in front of the board edge
usb_w = 8.94;  usb_h = 3.21;  usb_l = 7.3;       // [STEP]
usb_z = x_z1 + 1.605;                            // [STEP] axis of the USB socket
x_x0  = x_c[0] - x_l / 2;                        // board edge at the USB socket
usb_x0 = x_x0 - usb_over;                        // front of the USB socket
ufl   = [x_c[0] + 9.01, x_c[1] - 4.30];          // [PCB] antenna socket
btn   = [[x_c[0] - 9.46, x_c[1] - 6.58], [x_c[0] - 9.46, x_c[1] + 6.58]];   // [PCB] RESET, BOOT
led   = [[x_c[0] - 6.13, x_c[1] - 5.87], [x_c[0] - 6.13, x_c[1] + 5.81]];   // [PCB] charge, user
function tip_h() = 1.2;                          // [guess] solder tips of the XIAO's header above its board

module x_board() translate([x_c[0], x_c[1], x_z0]) linear_extrude(x_t) offset(r = 1.9) square([x_l - 3.8, x_w - 3.8], center = true);
module x_usb() translate([usb_x0, x_c[1], usb_z]) rotate([90, 0, 90]) linear_extrude(usb_l)
    offset(r = 1.26) square([usb_w - 2.52, usb_h - 2.52], center = true);
module x_shield() box(x_c[0] - 3.77, x_c[0] + 6.83, x_c[1] - 6.3, x_c[1] + 6.3, x_z1 - eps, x_z1 + 2.0);   // [STEP]
module x_small() {
    for (b = btn) box(b[0] - 0.8, b[0] + 0.8, b[1] - 1.3, b[1] + 1.3, x_z1 - eps, x_z1 + 0.63);
    for (b = led) box(b[0] - 0.8, b[0] + 0.8, b[1] - 0.4, b[1] + 0.4, x_z1 - eps, x_z1 + 0.5);
    box(x_c[0] + 8.2, x_c[0] + 10.2, x_c[1] - 0.03, x_c[1] + 6.27, x_z1 - eps, x_z1 + 1.0);                  // chip antenna
    box(ufl[0] - 1.3, ufl[0] + 1.3, ufl[1] - 1.3, ufl[1] + 1.3, x_z1 - eps, x_z1 + 1.25);
}
module x_pins() {
    for (y = [j1_at[1], j2_at[1]]) box(j1_at[0] - 8.89, j1_at[0] + 8.89, y - 1.26, y + 1.26, sock_h, x_z0 + eps);
    for (p = j12_pins) translate([p[0], p[1], x_z1 - eps]) cylinder(d1 = 1.7, d2 = 0.8, h = tip_h(), $fn = 16);
}

// ---- ELV HM-MOD-RPI-PCB on J3 ----------------------------------------------------------------------------------------
m_bu_h = 8.5;                                    // [photo] height of its socket BU1, 8.3 to 8.6
m_z0   = hdr_h + 0.04 + m_bu_h;                  // underside of the ELV board
m_z1   = m_z0 + 1.6;                             // [photo]
m_x    = [-4.0, 22.1];  m_y = [-1.67, 14.6];     // [photo] ELV board
t_z0   = m_z1 + 2.1;  t_z1 = t_z0 + 0.9;         // [photo] radio board; 22.17 x 15.0, height with shield 2.99 [data]
t_x    = [11.3, 33.3];  t_y = [-1.2, 13.6];
t_tip  = 1.7;                                    // [photo] solder tips of the 6 pin row above the radio board
m_top  = t_z1 + t_tip;                           // highest point of the module
module m_board() box(m_x[0], m_x[1], m_y[0], m_y[1], m_z0, m_z1);
module m_black() {
    box(j3_at[0] - 2.54, j3_at[0] + 2.54, j3_at[1] - 7.62, j3_at[1] + 7.62, hdr_h + 0.04, m_z0 + eps);
    box(12.2, 14.2, 0, 12.4, m_z1 - eps, t_z0 + eps);
}
module m_cap() box(6.2, 9.4, 6.9, 12.9, m_z0 - 2.9, m_z0 + eps);                                              // [photo]
module t_board() box(t_x[0], t_x[1], t_y[0], t_y[1], t_z0, t_z1);
module t_shield() box(14.6, 33.2, -0.9, 13.3, m_z1 + 0.05, t_z0 + eps);
module m_tips() {
    for (p = j3_pins) translate([p[0], p[1], m_z1 - eps]) cylinder(d1 = 1.8, d2 = 0.7, h = 1.3, $fn = 16);
    for (i = [0 : 5]) {
        translate([13.2, 1.2 + 2 * i, t_z1 - eps]) cylinder(d1 = 1.5, d2 = 0.6, h = t_tip, $fn = 16);
        translate([13.2, 1.2 + 2 * i, m_z0 - 2.4]) cylinder(d1 = 0.6, d2 = 1.5, h = 2.4 + eps, $fn = 16);
    }
    translate([joint[0], joint[1], t_z1 - eps]) cylinder(d1 = 2.2, d2 = 1.2, h = joint[2] - t_z1, $fn = 24);
}

// ---- original wire antenna: one quarter wave wire, insulated, soldered to the radio board ---------------------------
ant_d = 1.4;                                     // [photo] 1.25 to 1.45 over the insulation
ant_l = 69;                                      // [photo] +-2, joint to end
joint = [31.7, 3.85, 16.49];                     // [photo] centre of the wire at the solder joint
ant_r = 4.0;                                     // bend radius
ant_x = 47.5;                                    // leg down and along the wall +X
ant_z = 4.5;                                     // height of that leg above the carrier: from a simulation, not measured
ant_y = 37.92;                                   // leg along the wall +Y
// corners of the sharp path; the end follows from the length: every 90 degree bend saves (2 - pi/2) r
ant_end = ant_l + 3 * (2 - PI / 2) * ant_r - (ant_x - joint[0]) - (joint[2] - ant_z) - (ant_y - joint[1]);
ant_corner = [joint, [ant_x, joint[1], joint[2]], [ant_x, joint[1], ant_z], [ant_x, ant_y, ant_z],
              [ant_x - ant_end, ant_y, ant_z]];
function unit(v) = v / norm(v);
function bend(a, b, c, r, n = 10) = let (u = unit(b - a), v = unit(c - b), m = b - u * r + v * r)
    [for (i = [0 : n]) m - v * r * cos(90 * i / n) + u * r * sin(90 * i / n)];
ant_path = concat([ant_corner[0]], bend(ant_corner[0], ant_corner[1], ant_corner[2], ant_r),
                  bend(ant_corner[1], ant_corner[2], ant_corner[3], ant_r),
                  bend(ant_corner[2], ant_corner[3], ant_corner[4], ant_r), [ant_corner[4]]);
module tube(path, d, fn = 16) for (i = [0 : len(path) - 2]) hull() for (p = [path[i], path[i + 1]])
    translate(p) sphere(d = d, $fn = fn);
module wire868() tube(ant_path, ant_d);

// ---- WiFi antenna in the lid (glued on later) --------------------------------------------------------------------------
wifi_type = "A-01";                              // A-01 (Seeed 318020748) | A-02 (Seeed 318020968)
wifi = wifi_type == "A-01" ? [40.0, 20.0, 80] : [37.4, 17.5, 65];   // [data] length, width, cable
wifi_t = 0.3;                                    // [data] 0.2 board, 0.1 allowance for the adhesive
wifi_zt = 18.2;                                  // ceiling of the lid (checked in hmxiao_case.scad)
wifi_at = [8.7, 19.3];                           // corner near the XIAO; the cable leaves at this short side
module wifi_fpc() box(wifi_at[0], wifi_at[0] + wifi[0], wifi_at[1], wifi_at[1] + wifi[1], wifi_zt - wifi_t, wifi_zt);
// cable 1.13 mm, drawn with its slack in a loop above the XIAO: from the plug on U.FL to the antenna
cab_c = [6.6, ufl[1] + 5.6];  cab_r = 5.6;  cab_turn = 585;
function chaikin(p, n) = n == 0 ? p : chaikin(concat([p[0]],
    [for (i = [0 : len(p) - 2], t = [0.25, 0.75]) p[i] * (1 - t) + p[i + 1] * t], [p[len(p) - 1]]), n - 1);
cab_path = chaikin(concat([[ufl[0], ufl[1], x_z1 + 1.9], [ufl[0] - 4, ufl[1], x_z1 + 2.6]],
    [for (a = [0 : 15 : cab_turn]) [cab_c[0] - cab_r * sin(a), cab_c[1] - cab_r * cos(a), x_z1 + 2.9 + 1.7 * a / cab_turn]],
    [[wifi_at[0] + 5, wifi_at[1] + wifi[1] / 2 + 1.5, wifi_zt - 0.9], [wifi_at[0] + 9, wifi_at[1] + wifi[1] / 2, wifi_zt - 0.9]]), 2);
function plen(p, i = 0) = i >= len(p) - 1 ? 0 : norm(p[i + 1] - p[i]) + plen(p, i + 1);
module wifi_cable() {
    tube(cab_path, 1.13, 10);
    translate([ufl[0], ufl[1], x_z1 + 0.6]) cylinder(d = 2.9, h = 1.9, $fn = 32);                              // [guess] plug
}

// ------------------------------------------------------------------------------------------------------------------------
module show_carrier() { color("#1d4e9e") carrier_board(); color("#222") connectors(); color("gold") { j3_gold(); } color("silver") solder_tips(); }
module show_xiao()    { color("#111") { x_board(); x_pins(); } color("silver") { x_usb(); x_shield(); } color("#caa") x_small(); }
module show_module()  { color("#2a8f3c") { m_board(); t_board(); } color("#222") m_black(); color("silver") { t_shield(); m_tips(); } color("#a65") m_cap(); }
if (lpart == "all" || lpart == "carrier") show_carrier();
if (lpart == "all" || lpart == "xiao")    show_xiao();
if (lpart == "all" || lpart == "module")  show_module();
if (lpart == "all" || lpart == "wire")    color("#333") wire868();
if (lpart == "all" || lpart == "wifi")    { color("#c98a2b") wifi_fpc(); color("#555") wifi_cable(); }
if (lpart == "xiao_pcb")   { x_board(); x_pins(); }
if (lpart == "xiao_metal") { x_usb(); x_shield(); }
if (lpart == "xiao_small") x_small();
if (lpart == "mod_pcb")    { m_board(); t_board(); }
if (lpart == "mod_black")  m_black();
if (lpart == "mod_metal")  { t_shield(); m_tips(); }
if (lpart == "mod_cap")    m_cap();
if (lpart != "none") {
    echo(str("wire: ", ant_l, " mm, bends at ", ant_x - joint[0], " / ", ant_x - joint[0] + joint[2] - ant_z, " / ",
             ant_x - joint[0] + joint[2] - ant_z + ant_y - joint[1], " mm (sharp corners), last leg ", ant_end, ", end at X ", ant_x - ant_end));
    echo(str("wifi cable drawn ", plen(cab_path), " of ", wifi[2], " mm; module top Z ", m_top, "; USB axis Z ", usb_z, ", front X ", usb_x0));
}
