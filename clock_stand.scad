// Print two copies, lying flat as rendered. All dimensions are in millimeters.
// Measure the complete display assembly at the intended contact points first.
assembly_thickness = 12;  // Approximate; measure at both contact points.
slot_clearance = 1;       // Total clearance across the slot.
stand_width = 25;
base_depth = 100;
base_thickness = 5;
back_height = 65;
lip_height = 12;
lip_thickness = 6;
brace_thickness = 8;
lean_angle = 12;
slot_back = 44;           // Back of slot, measured from the front at its floor.
mount_hole_height = 3;    // Center above the assembly's bottom edge.
pilot_diameter = 2.5;     // M3 tap drill; tap before attaching the display.
pilot_depth = 8;          // Blind hole measured from the back of the slot.
access_width = 8;         // Opening in the front lip for the screw and driver.

slot_horizontal = (assembly_thickness + slot_clearance) / cos(lean_angle);
lean_per_mm = tan(lean_angle);

assert(assembly_thickness > 0 && slot_clearance >= 0);
assert(stand_width > 0 && base_thickness > 0 && base_depth > 0);
assert(lean_angle >= 0 && lean_angle < 45);
assert(back_height > base_thickness && lip_height > 0);
assert(lip_height <= back_height - base_thickness);
assert(lip_thickness > 0 && brace_thickness > 0);
assert(slot_back - slot_horizontal - lip_thickness >= 0);
assert(slot_back + (back_height - base_thickness) * lean_per_mm
       + brace_thickness <= base_depth);
assert(slot_back - slot_horizontal + lip_height * lean_per_mm < base_depth);
assert(mount_hole_height > pilot_diameter / 2 && pilot_diameter > 0);
assert(pilot_depth > 0 && access_width > pilot_diameter);
assert(access_width < stand_width && mount_hole_height < lip_height);
assert(base_thickness + mount_hole_height * cos(lean_angle)
       - pilot_depth * sin(lean_angle) > pilot_diameter / 2);

// The cross-section rests on its side during printing.
difference() {
    linear_extrude(height = stand_width, convexity = 2)
    union() {
        square([base_depth, base_thickness]);
        polygon([
            [slot_back, base_thickness - 0.1],
            [base_depth, base_thickness - 0.1],
            [slot_back + (back_height - base_thickness) * lean_per_mm
             + brace_thickness, back_height],
            [slot_back + (back_height - base_thickness) * lean_per_mm, back_height]
        ]);
        polygon([
            [slot_back - slot_horizontal - lip_thickness, base_thickness - 0.1],
            [slot_back - slot_horizontal, base_thickness - 0.1],
            [slot_back - slot_horizontal + lip_height * lean_per_mm,
             base_thickness + lip_height],
            [slot_back - slot_horizontal - lip_thickness + lip_height * lean_per_mm,
             base_thickness + lip_height]
        ]);
    }

    translate([0, base_thickness, (stand_width - access_width) / 2])
        cube([slot_back, lip_height + 1, access_width]);

    translate([slot_back + mount_hole_height * sin(lean_angle),
               base_thickness + mount_hole_height * cos(lean_angle),
               stand_width / 2])
        rotate([0, 90, -lean_angle])
            translate([0, 0, -0.2])
                cylinder(h = pilot_depth + 0.2, d = pilot_diameter, $fn = 32);
}
