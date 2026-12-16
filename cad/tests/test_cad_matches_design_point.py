"""Holds cad/mhd_core_blender.py to the sim library's design point.

Usage: python3 test_cad_matches_design_point.py <opp_sim_demo> <mhd_core_blender.py>

Run by ctest (see sim/CMakeLists.txt). It asks the sim demo for its channel
geometry as JSON, loads the CAD script as an ordinary module (it imports
without Blender), and checks that the two agree, plus the physics the
geometry has to respect. If the `bpy` module happens to be importable, it
also builds the scene headlessly and measures the real objects; without it
that part is skipped, so CI needs nothing beyond Python 3.

Plain asserts, no test framework, same as sim/tests.
"""

import importlib.util
import json
import math
import subprocess
import sys

TOL = 1e-9


def close(a, b, tol=TOL):
    return math.isclose(a, b, rel_tol=tol, abs_tol=tol)


def load_cad(path):
    spec = importlib.util.spec_from_file_location("mhd_core_blender", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def sim_design_point(demo):
    out = subprocess.run([demo, "--design-point-json"], check=True, capture_output=True, text=True)
    return json.loads(out.stdout)


def test_channel_matches_sim(cad, point):
    assert close(cad.CHANNEL_LENGTH, point["channelLength_m"]), (
        f"CAD channel length {cad.CHANNEL_LENGTH} != sim {point['channelLength_m']}"
    )
    assert close(cad.CHANNEL_HEIGHT, point["channelHeight_m"]), (
        f"CAD electrode gap {cad.CHANNEL_HEIGHT} != sim {point['channelHeight_m']}"
    )
    assert close(cad.CHANNEL_WIDTH, point["channelWidth_m"]), (
        f"CAD channel width {cad.CHANNEL_WIDTH} != sim {point['channelWidth_m']}"
    )
    d = cad.derived_dimensions()
    assert close(
        d["channel_cross_section_m2"], point["channelHeight_m"] * point["channelWidth_m"]
    ), "CAD flow cross-section differs from the area the sim integrates over"


def test_derived_geometry_is_consistent(cad):
    d = cad.derived_dimensions()
    # Electrode segments tile the channel length with an insulating gap.
    assert cad.ELECTRODE_SEGMENTS >= 2, "segmented electrodes need at least two pairs"
    assert 0.0 < cad.ELECTRODE_FILL < 1.0, "electrodes must leave an insulating gap"
    assert close(d["electrode_pitch"] * cad.ELECTRODE_SEGMENTS, cad.CHANNEL_LENGTH)
    assert d["electrode_length"] < d["electrode_pitch"]
    # Electrodes sit inside the wall on the y faces, not in the flow path.
    assert d["electrode_y_offset"] - cad.ELECTRODE_THICKNESS / 2 >= cad.CHANNEL_HEIGHT / 2 - TOL
    assert cad.ELECTRODE_THICKNESS <= cad.WALL_THICKNESS
    # Pole pieces sit outside the duct on the x faces.
    assert d["magnet_x_offset"] - cad.MAGNET_THICKNESS / 2 >= d["duct_outer_x"] / 2 - TOL
    # Nozzle diverges by the stated area ratio, inside the 1:3-1:7 range.
    assert 3.0 <= cad.NOZZLE_AREA_RATIO <= 7.0
    exit_area = d["nozzle_exit_x"] * d["nozzle_exit_y"]
    assert close(exit_area / d["channel_cross_section_m2"], cad.NOZZLE_AREA_RATIO)


def test_imports_without_blender(cad):
    # The module must stay importable with no Blender so the checks above can
    # run in CI; main() is the only part that needs bpy.
    if cad.bpy is None:
        try:
            cad.main()
        except RuntimeError:
            return
        raise AssertionError("main() should refuse to run without bpy")


def _world_bounds(obj):
    import mathutils  # noqa: F401  (ships with bpy)

    corners = [obj.matrix_world @ mathutils.Vector(c) for c in obj.bound_box]
    lo = [min(c[i] for c in corners) for i in range(3)]
    hi = [max(c[i] for c in corners) for i in range(3)]
    return lo, hi


def test_built_scene(cad):
    """Only with bpy: build the scene and measure the objects it made."""
    import bpy

    cad.main()
    d = cad.derived_dimensions()
    objs = {o.name: o for o in bpy.data.objects}

    # Every electrode pair and both poles, nothing left over from the cutter.
    names = set(objs)
    expected = {"MHD_Duct", "MHD_MagnetPole_N", "MHD_MagnetPole_S", "MHD_Nozzle"}
    for i in range(cad.ELECTRODE_SEGMENTS):
        expected |= {f"MHD_Anode_{i:02d}", f"MHD_Cathode_{i:02d}"}
    assert names == expected, f"unexpected objects: {sorted(names ^ expected)}"

    lo, hi = _world_bounds(objs["MHD_Duct"])
    size = [h - l for l, h in zip(lo, hi)]
    assert close(size[0], d["duct_outer_x"], 1e-6)
    assert close(size[1], d["duct_outer_y"], 1e-6)
    assert close(size[2], cad.CHANNEL_LENGTH, 1e-6)

    # The boolean really opened a channel: a ray down the axis hits nothing.
    duct = objs["MHD_Duct"]
    depsgraph = bpy.context.evaluated_depsgraph_get()
    hit, *_ = duct.evaluated_get(depsgraph).ray_cast((0, 0, -1.0), (0, 0, 1.0))
    assert not hit, "flow channel is not open along its axis"

    # Electrodes face each other across y (the v x B direction).
    lo, hi = _world_bounds(objs["MHD_Anode_00"])
    assert lo[1] >= cad.CHANNEL_HEIGHT / 2 - 1e-6
    lo, hi = _world_bounds(objs["MHD_Cathode_00"])
    assert hi[1] <= -cad.CHANNEL_HEIGHT / 2 + 1e-6

    # Poles face each other across x (the field direction).
    lo, hi = _world_bounds(objs["MHD_MagnetPole_N"])
    assert lo[0] >= d["duct_outer_x"] / 2 - 1e-6
    lo, hi = _world_bounds(objs["MHD_MagnetPole_S"])
    assert hi[0] <= -d["duct_outer_x"] / 2 + 1e-6

    # Nozzle starts at the channel exit and the wall grows outward, leaving
    # the inlet the full channel size.
    # The flow surface (the unthickened mesh) spans exactly the channel exit
    # to the nozzle exit. The outer wall, grown along the slanted normals,
    # reaches a little behind the inlet plane into the duct's end wall,
    # which is where the two parts join -- but never more than one wall
    # thickness.
    z0 = cad.CHANNEL_LENGTH / 2
    z1 = z0 + cad.NOZZLE_LENGTH
    flow_z = [v.co.z for v in objs["MHD_Nozzle"].data.vertices]
    assert close(min(flow_z), z0, 1e-6) and close(max(flow_z), z1, 1e-6)
    nozzle = objs["MHD_Nozzle"].evaluated_get(depsgraph)
    lo, hi = _world_bounds(nozzle)
    assert z0 - cad.WALL_THICKNESS <= lo[2] <= z0 + 1e-6
    assert close(hi[2], z1, 1e-6)
    hit, *_ = nozzle.ray_cast((0, 0, cad.CHANNEL_LENGTH / 2 - 0.01), (0, 0, 1.0))
    assert not hit, "nozzle blocks the flow path"
    # A ray just inside the inlet's corner: an inward-grown wall would sit
    # right across it.
    x, y = cad.CHANNEL_WIDTH / 2 * 0.99, cad.CHANNEL_HEIGHT / 2 * 0.99
    hit, *_ = nozzle.ray_cast((x, y, cad.CHANNEL_LENGTH / 2 - 0.01), (0, 0, 1.0))
    assert not hit, "nozzle wall grew inward into the flow path"


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    demo, cad_path = argv[1], argv[2]
    cad = load_cad(cad_path)
    point = sim_design_point(demo)

    test_channel_matches_sim(cad, point)
    test_derived_geometry_is_consistent(cad)
    test_imports_without_blender(cad)
    if cad.bpy is not None:
        test_built_scene(cad)
        print("CAD geometry matches the sim design point (scene built and measured).")
    else:
        print("CAD geometry matches the sim design point (bpy not installed: scene build skipped).")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
