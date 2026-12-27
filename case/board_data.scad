// board_data.scad - dimensions of the carrier board, as in eagle/HmXIAO10.brd
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 Dirk Tostmann
// Frame: origin = pin 1 of J3 on the top of the board, X towards the radio module, Y towards pin 11
brd_name = "HmXIAO V1.0";
brd_t = 1.6;
brd_outline = [[-5.08, -2.54], [42.42, -2.54], [42.42, 35.56], [27.94, 35.56], [27.94, 39.37], [-5.08, 39.37]];
brd_holes = [[5.08, 17.78], [35.56, 15.875]];
brd_hole_d = 3.0;
brd_keep = [2.8, 4.1];   // radius free of parts around the holes, top and bottom
j1_at = [5.08, 22.86];   // centre of the socket D0 to D6
j2_at = [5.08, 38.1];   // centre of the socket 5V to D7
j3_at = [-1.27, 6.35];   // centre of the 2x6 header
r1_at = [-2.54, 17.78];
r2_at = [0.0, 17.78];
