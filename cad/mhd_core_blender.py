"""Overby Industries -- MHD core starter geometry (Blender bpy script).

Builds the benchtop MHD channel as a Faraday-type generator/accelerator
duct: a rectangular insulating flow channel, segmented electrodes on the two
walls across the electrode gap, a pair of magnet pole pieces on the two
walls across the width (so the field is transverse to the flow), and a
diverging rectangular exhaust nozzle. A visual/volumetric starting point for
CAD iteration, not a manufacturing drawing.

Axis convention, shared with sim/include/opp/design_point.hpp:
  z -- flow direction, along the channel length
  y -- electrode gap (the Faraday / v x B direction)
  x -- channel width, which is also the magnetic field direction
With the flow along z and the field along x, v x B points along y, across
the electrodes. That is why the magnets sit on the x walls: coils wound
around the duct would put the field along the flow, which induces no EMF.

Channel dimensions mirror opp::benchtopCandidate() in the sim library, and a
ctest (cad/tests/test_cad_matches_design_point.py) fails if they drift. To
explore another point, change benchtopCandidate(), update the matching
constants below, and re-run both.

Usage: open Blender's Scripting workspace, paste this file's contents (or
open it directly), and run. Headless: `blender --background --python
cad/mhd_core_blender.py`.
"""

from math import sqrt

try:
    import bpy
except ImportError:  # Imported outside Blender, e.g. by the ctest above.
    bpy = None

# ---------------------------------------------------------------------------
# Channel -- must match opp::benchtopCandidate() (checked by ctest). Meters.
# ---------------------------------------------------------------------------
CHANNEL_LENGTH = 0.40   # L, along the flow (z)
CHANNEL_HEIGHT = 0.03   # h, electrode gap (y)
CHANNEL_WIDTH = 0.10    # w, across the field (x)

# ---------------------------------------------------------------------------
# Hardware around the channel -- CAD-only choices, not in the sim model.
# ---------------------------------------------------------------------------
WALL_THICKNESS = 0.01         # insulating duct wall
ELECTRODE_SEGMENTS = 8        # the sim's Hall parameter (0.5) calls for
                              # segmented electrodes; 8 pairs is a starting
                              # count, not a derived one
ELECTRODE_FILL = 0.8          # fraction of each segment pitch that is
                              # electrode; the rest is insulating gap
ELECTRODE_THICKNESS = 0.003   # electrodes are inset flush into the wall
MAGNET_THICKNESS = 0.03       # pole piece depth, outside the x walls
NOZZLE_LENGTH = 0.15
NOZZLE_AREA_RATIO = 4.0       # exit/inlet area, within the 1:3-1:7 hybrid
                              # range the whitepaper notes as a
                              # conservative starting point


def derived_dimensions():
    """Every size the build uses, computed without Blender.

    Kept separate from the bpy calls so the consistency test can check the
    geometry on a machine with no Blender installed.
    """
    pitch = CHANNEL_LENGTH / ELECTRODE_SEGMENTS
    nozzle_scale = sqrt(NOZZLE_AREA_RATIO)  # per side, so area scales by the ratio
    return {
        "channel_cross_section_m2": CHANNEL_WIDTH * CHANNEL_HEIGHT,
        "duct_outer_x": CHANNEL_WIDTH + 2 * WALL_THICKNESS,
        "duct_outer_y": CHANNEL_HEIGHT + 2 * WALL_THICKNESS,
        "electrode_pitch": pitch,
        "electrode_length": pitch * ELECTRODE_FILL,
        "electrode_y_offset": CHANNEL_HEIGHT / 2 + ELECTRODE_THICKNESS / 2,
        "magnet_x_offset": CHANNEL_WIDTH / 2 + WALL_THICKNESS + MAGNET_THICKNESS / 2,
        "nozzle_exit_x": CHANNEL_WIDTH * nozzle_scale,
        "nozzle_exit_y": CHANNEL_HEIGHT * nozzle_scale,
    }


def _require_blender():
    if bpy is None:
        raise RuntimeError("Run this script inside Blender (it needs the bpy module).")


def clear_scene():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)


def add_box(name, size, location):
    """Axis-aligned box of the given (x, y, z) size, centred at location."""
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=location)
    box = bpy.context.active_object
    box.name = name
    box.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return box


def build_duct(d):
    duct = add_box(
        "MHD_Duct", (d["duct_outer_x"], d["duct_outer_y"], CHANNEL_LENGTH), (0, 0, 0)
    )
    # Slightly longer cutter so the boolean leaves both channel ends open.
    cutter = add_box(
        "MHD_ChannelCutter", (CHANNEL_WIDTH, CHANNEL_HEIGHT, CHANNEL_LENGTH * 1.1), (0, 0, 0)
    )
    mod = duct.modifiers.new(name="ChannelBoolean", type="BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.object = cutter
    bpy.context.view_layer.objects.active = duct
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(cutter, do_unlink=True)
    return duct


def build_electrodes(d):
    """Segmented electrode pairs on the +y (anode) and -y (cathode) walls."""
    electrodes = []
    for i in range(ELECTRODE_SEGMENTS):
        z = -CHANNEL_LENGTH / 2 + d["electrode_pitch"] * (i + 0.5)
        for sign, label in ((1, "Anode"), (-1, "Cathode")):
            electrodes.append(
                add_box(
                    f"MHD_{label}_{i:02d}",
                    (CHANNEL_WIDTH, ELECTRODE_THICKNESS, d["electrode_length"]),
                    (0, sign * d["electrode_y_offset"], z),
                )
            )
    return electrodes


def build_magnets(d):
    """Pole pieces on the +/-x walls: field runs along x, across the width."""
    size = (MAGNET_THICKNESS, d["duct_outer_y"], CHANNEL_LENGTH)
    north = add_box("MHD_MagnetPole_N", size, (d["magnet_x_offset"], 0, 0))
    south = add_box("MHD_MagnetPole_S", size, (-d["magnet_x_offset"], 0, 0))
    return north, south


def build_nozzle(d):
    """Diverging rectangular nozzle: an open frustum given a wall thickness."""
    z0 = CHANNEL_LENGTH / 2
    z1 = z0 + NOZZLE_LENGTH
    wx0, wy0 = CHANNEL_WIDTH / 2, CHANNEL_HEIGHT / 2
    wx1, wy1 = d["nozzle_exit_x"] / 2, d["nozzle_exit_y"] / 2
    verts = [
        (-wx0, -wy0, z0), (wx0, -wy0, z0), (wx0, wy0, z0), (-wx0, wy0, z0),
        (-wx1, -wy1, z1), (wx1, -wy1, z1), (wx1, wy1, z1), (-wx1, wy1, z1),
    ]
    # Four side walls only; both ends stay open for the flow.
    faces = [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    mesh = bpy.data.meshes.new("MHD_NozzleMesh")
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    nozzle = bpy.data.objects.new("MHD_Nozzle", mesh)
    bpy.context.collection.objects.link(nozzle)
    solidify = nozzle.modifiers.new(name="NozzleWall", type="SOLIDIFY")
    solidify.thickness = WALL_THICKNESS
    solidify.offset = 1.0  # grow the wall outward, keeping the flow path clear
    return nozzle


def main():
    _require_blender()
    bpy.context.scene.unit_settings.system = "METRIC"
    clear_scene()

    d = derived_dimensions()
    build_duct(d)
    build_electrodes(d)
    build_magnets(d)
    build_nozzle(d)

    print(
        f"MHD core geometry built: channel {CHANNEL_WIDTH} x {CHANNEL_HEIGHT} x "
        f"{CHANNEL_LENGTH} m (w x h x L), {ELECTRODE_SEGMENTS} electrode pairs, "
        f"field across x, nozzle exit {d['nozzle_exit_x']:.3f} x {d['nozzle_exit_y']:.3f} m."
    )


if __name__ == "__main__":
    main()
