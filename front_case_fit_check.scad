// ============================================
// E-Paper 2.7" Front Case - FIT CHECK (FAST PRINT)
// Purpose: quick alignment test before full bezel print.
// Prints a thin skeleton with:
// - outer frame reference
// - display window reference ring
// - button cutout strip
// - mounting holes strip
// ============================================

// --- Main dimensions ---
pcb_w = 56.00;
pcb_h = 85.00;
plate_w = pcb_w;
plate_h = pcb_h;

// --- Quick-print thickness ---
fit_t = 0.8;          // thin test print
outer_ring_w = 2.0;   // frame ring width
window_ring_w = 1.6;  // ring around display opening

// --- Display window (same as full case) ---
win_from_left   = 8.00;
win_from_right  = 3.70;
win_from_top    = 11.00;
win_from_bottom = 6.00;

win_w = plate_w - win_from_left - win_from_right;
win_h = plate_h - win_from_top - win_from_bottom;
win_x = win_from_left;
win_y = win_from_bottom;

// --- Button cutouts (same shifted positions as full case) ---
btn_w = 5.0;
btn_h = 4.0;
btn_shift_x = -3.0;   // left 3mm
btn_shift_y = -3.0;   // down 3mm

btn1_x = 48.98 - btn_w / 2 + btn_shift_x;
btn2_x = 35.98 - btn_w / 2 + btn_shift_x;
btn3_x = 22.18 - btn_w / 2 + btn_shift_x;
btn4_x = 8.78 - btn_w / 2 + btn_shift_x;
btn_y = plate_h - btn_h + btn_shift_y;

// --- Mount holes ---
mount_d = 3.0;
mount1_x = 53.00;
mount1_y = 3.70;
mount2_x = 3.50;
mount2_y = 3.50;

// --- Corner radius ---
corner_r = 2.0;

module rounded_plate(w, h, r) {
    offset(r = r)
        offset(delta = -r)
            square([w, h]);
}

module ring_2d(w, h, r, ring_w) {
    difference() {
        rounded_plate(w, h, r);
        translate([ring_w, ring_w])
            rounded_plate(w - 2 * ring_w, h - 2 * ring_w, max(r - ring_w, 0));
    }
}

module window_ring_2d() {
    difference() {
        translate([win_x - window_ring_w, win_y - window_ring_w])
            square([win_w + 2 * window_ring_w, win_h + 2 * window_ring_w]);
        translate([win_x, win_y])
            square([win_w, win_h]);
    }
}

module top_button_strip_2d() {
    // Thin bar near top to validate button alignment
    bar_y = plate_h - 12;
    difference() {
        translate([0, bar_y])
            square([plate_w, 12]);
        translate([btn1_x, btn_y]) square([btn_w, btn_h]);
        translate([btn2_x, btn_y]) square([btn_w, btn_h]);
        translate([btn3_x, btn_y]) square([btn_w, btn_h]);
        translate([btn4_x, btn_y]) square([btn_w, btn_h]);
    }
}

module bottom_mount_strip_2d() {
    // Thin bar near bottom to validate hole alignment
    difference() {
        square([plate_w, 10]);
        translate([mount1_x, mount1_y]) circle(d = mount_d, $fn = 24);
        translate([mount2_x, mount2_y]) circle(d = mount_d, $fn = 24);
    }
}

module left_bridge_2d() {
    // Fill gap between outer ring and window ring on left side
    bridge_x = outer_ring_w;
    bridge_w = (win_x - window_ring_w) - outer_ring_w;
    bridge_y = 10;   // above bottom strip
    bridge_h = (plate_h - 12) - 10;  // between bottom and top strips
    translate([bridge_x, bridge_y])
        square([bridge_w, bridge_h]);
}

linear_extrude(height = fit_t)
    union() {
        ring_2d(plate_w, plate_h, corner_r, outer_ring_w);
        window_ring_2d();
        top_button_strip_2d();
        bottom_mount_strip_2d();
        left_bridge_2d();
    }
