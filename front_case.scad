// ============================================
// E-Paper 2.7" HAT V2 - Front Case / Bezel
// Portrait orientation (buttons on top)
// PCB: 56mm wide × 85mm tall
// User-measured display glass position:
//   8mm from left, 3.70mm from right
//   11mm from top (buttons), 8mm from bottom
// Print face-down, no supports.
// ============================================

// --- PCB dimensions (portrait) ---
pcb_w = 56.00;     // width
pcb_h = 85.00;     // height (buttons on top)

// --- Case = same as PCB (flush fit) ---
plate_w = pcb_w;
plate_h = pcb_h;

// --- Plate thickness ---
face_t = 2.0;      // face plate thickness
lip_t = 2.0;       // lip depth behind face (holds PCB)
lip_w = 1.2;       // lip wall thickness

// --- Display window (from user measurements) ---
win_from_left   = 8.00;    // mm from left edge to display glass
win_from_right  = 3.70;    // mm from right edge to display glass
win_from_top    = 11.00;   // mm from top edge (button side) to display glass
win_from_bottom = 6.00;

win_w = plate_w - win_from_left - win_from_right;   // 44.30mm
win_h = plate_h - win_from_top - win_from_bottom;   // 74.00mm

win_x = win_from_left;
win_y = win_from_bottom;   // OpenSCAD origin = bottom-left

// --- 4 Buttons on TOP edge (rectangular cutouts) ---
// Portrait (90° CW from datasheet): button centers along 56mm top edge
// X positions from left: KEY4=8.78, KEY3=22.18, KEY2=35.98, KEY1=48.98
btn_w = 5.0;       // cutout width
btn_h = 4.0;       // cutout height (depth from top edge inward)

// User adjustment: move all buttons 0.3cm left and 0.3cm down
btn_shift_x = -3.0;   // mm (left)
btn_shift_y = -3.0;   // mm (down)

btn1_x = 48.98 - btn_w / 2 + btn_shift_x;   // KEY1
btn2_x = 35.98 - btn_w / 2 + btn_shift_x;   // KEY2
btn3_x = 22.18 - btn_w / 2 + btn_shift_x;   // KEY3
btn4_x = 8.78 - btn_w / 2 + btn_shift_x;    // KEY4

btn_y = plate_h - btn_h + btn_shift_y;

// --- Mounting holes (M2.5, both near bottom edge) ---
mount_d = 3.0;
mount1_x = 53.00;   // near bottom-right
mount1_y = 3.70;
mount2_x = 3.50;    // near bottom-left
mount2_y = 3.50;

// --- Corner radius ---
corner_r = 2.0;

// ============================================
// BUILD
// ============================================

difference() {
    union() {
        // Face plate
        linear_extrude(height = face_t)
            offset(r = corner_r)
                offset(delta = -corner_r)
                    square([plate_w, plate_h]);

        // Lip (retaining walls behind face to hold PCB)
        translate([0, 0, -lip_t])
            linear_extrude(height = lip_t)
                difference() {
                    offset(r = corner_r)
                        offset(delta = -corner_r)
                            square([plate_w, plate_h]);
                    // Inner pocket (PCB sits here)
                    translate([lip_w, lip_w])
                        square([plate_w - lip_w * 2, plate_h - lip_w * 2]);
                }
    }

    // --- Display window ---
    translate([win_x, win_y, -0.1])
        cube([win_w, win_h, face_t + 0.2]);

    // --- Button cutouts (rectangular, through face) ---
    translate([btn1_x, btn_y, -0.1])
        cube([btn_w, btn_h, face_t + 0.2]);
    translate([btn2_x, btn_y, -0.1])
        cube([btn_w, btn_h, face_t + 0.2]);
    translate([btn3_x, btn_y, -0.1])
        cube([btn_w, btn_h, face_t + 0.2]);
    translate([btn4_x, btn_y, -0.1])
        cube([btn_w, btn_h, face_t + 0.2]);

    // --- Mounting holes (through face) ---
    translate([mount1_x, mount1_y, -0.1])
        cylinder(h = face_t + 0.2, d = mount_d, $fn = 24);
    translate([mount2_x, mount2_y, -0.1])
        cylinder(h = face_t + 0.2, d = mount_d, $fn = 24);
}
