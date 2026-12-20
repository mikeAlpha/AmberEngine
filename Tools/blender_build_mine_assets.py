"""
Builds starter low-poly THE DEPTHS assets directly inside Blender and exports
them using Tools/blender_export_dmesh.py to .dmesh + .dmeta.xml.

Usage:
    blender --background --python Tools/blender_build_mine_assets.py -- --out TheDepths/assets
"""

import os
import sys
import math
import bpy
import bmesh

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import blender_export_dmesh as exporter


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_mat(name, color, emissive=(0.0, 0.0, 0.0), emissive_strength=0.0, roughness=0.85):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (*color, 1.0)
        bsdf.inputs["Roughness"].default_value = roughness
        em = bsdf.inputs.get("Emission Color") or bsdf.inputs.get("Emission")
        if em:
            em.default_value = (*emissive, 1.0)
        es = bsdf.inputs.get("Emission Strength")
        if es:
            es.default_value = emissive_strength
    return mat


def add_empty(name, location):
    bpy.ops.object.empty_add(type="PLAIN_AXES", location=location)
    obj = bpy.context.active_object
    obj.name = name
    return obj


def build_ore_vein(out_dir, name="ore_vein_gold", crystal_col=(0.95, 0.72, 0.20),
                   emissive_col=(0.85, 0.58, 0.12), emissive_str=0.65, ore_value=1, max_hits=3, noise_radius=24.0):
    clear_scene()
    rock_mat = make_mat("dark_rock", (0.20, 0.20, 0.23), roughness=0.92)
    crys_mat = make_mat(f"{name}_crystal", crystal_col, emissive_col, emissive_str, roughness=0.25)

    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=1, radius=0.65, location=(0.0, 0.0, 0.52))
    rock = bpy.context.active_object
    rock.scale = (1.15, 0.95, 0.85)
    rock.name = "rock_base"
    rock.data.materials.append(rock_mat)

    crystal_offsets = [
        ((0.25, -0.35, 0.75), (0.5, 0.2, 0.1), 0.35),
        ((-0.32, -0.28, 0.65), (0.4, -0.4, 0.2), 0.28),
        ((0.05, -0.48, 0.45), (1.0, 0.1, 0.3), 0.26),
        ((0.35, 0.25, 0.82), (-0.4, 0.5, 0.0), 0.22),
    ]
    for i, (loc, rot, rad) in enumerate(crystal_offsets):
        bpy.ops.mesh.primitive_cone_add(vertices=5, radius1=rad * 0.45, radius2=0.02, depth=rad * 1.9, location=loc, rotation=rot)
        c = bpy.context.active_object
        c.name = f"crystal_{i}"
        c.data.materials.append(crys_mat)

    add_empty("hit_spark", (0.0, -0.55, 0.65))
    exporter.write_dmesh_and_xml(
        os.path.join(out_dir, f"{name}.dmesh"),
        list(bpy.context.scene.objects),
        asset_name=name,
        category="mineable",
        solid=True,
        tag="ore",
        mineable=True,
        max_hits=max_hits,
        ore_value=ore_value,
        noise_radius=noise_radius,
    )


def build_pickaxe(out_dir):
    clear_scene()
    wood = make_mat("ash_wood", (0.42, 0.27, 0.15), roughness=0.80)
    steel = make_mat("forged_steel", (0.55, 0.58, 0.62), roughness=0.35)

    bpy.ops.mesh.primitive_cylinder_add(vertices=6, radius=0.028, depth=0.78, location=(0.0, 0.0, 0.35))
    handle = bpy.context.active_object
    handle.name = "handle"
    handle.data.materials.append(wood)

    bpy.ops.mesh.primitive_cone_add(vertices=4, radius1=0.045, radius2=0.008, depth=0.34,
                                    location=(0.0, 0.14, 0.70), rotation=(math.radians(-80), 0.0, 0.0))
    head_f = bpy.context.active_object
    head_f.name = "head_front"
    head_f.data.materials.append(steel)

    bpy.ops.mesh.primitive_cube_add(size=0.075, location=(0.0, -0.04, 0.70))
    head_b = bpy.context.active_object
    head_b.scale = (0.7, 1.3, 0.9)
    head_b.name = "head_back"
    head_b.data.materials.append(steel)

    add_empty("impact_tip", (0.0, 0.31, 0.66))
    exporter.write_dmesh_and_xml(
        os.path.join(out_dir, "pickaxe.dmesh"),
        list(bpy.context.scene.objects),
        asset_name="pickaxe",
        category="viewmodel",
        solid=False,
        tag="weapon",
    )


def build_ceiling_lamp(out_dir):
    clear_scene()
    iron = make_mat("rusted_iron", (0.18, 0.16, 0.15), roughness=0.75)
    bulb = make_mat("warm_bulb", (1.0, 0.85, 0.55), (1.0, 0.72, 0.32), 2.5, roughness=0.2)

    bpy.ops.mesh.primitive_cylinder_add(vertices=6, radius=0.025, depth=0.6, location=(0.0, 0.0, -0.3))
    cord = bpy.context.active_object
    cord.data.materials.append(iron)

    bpy.ops.mesh.primitive_cone_add(vertices=6, radius1=0.24, radius2=0.08, depth=0.16, location=(0.0, 0.0, -0.62))
    shade = bpy.context.active_object
    shade.data.materials.append(iron)

    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=1, radius=0.09, location=(0.0, 0.0, -0.70))
    b = bpy.context.active_object
    b.data.materials.append(bulb)

    add_empty("light_origin", (0.0, 0.0, -0.78))
    exporter.write_dmesh_and_xml(
        os.path.join(out_dir, "ceiling_lamp.dmesh"),
        list(bpy.context.scene.objects),
        asset_name="ceiling_lamp",
        category="prop",
        solid=False,
        tag="lamp",
    )


def main():
    argv = sys.argv
    out_dir = "TheDepths/assets"
    if "--" in argv:
        args = argv[argv.index("--") + 1 :]
        if "--out" in args:
            idx = args.index("--out")
            if idx + 1 < len(args):
                out_dir = args[idx + 1]

    os.makedirs(out_dir, exist_ok=True)
    build_ore_vein(out_dir, "ore_vein_gold", (0.95, 0.72, 0.20), (0.85, 0.58, 0.12), 0.70, 1, 3, 24.0)
    build_ore_vein(out_dir, "ore_vein_crystal", (0.28, 0.90, 0.95), (0.18, 0.78, 0.95), 1.15, 2, 4, 34.0)
    build_pickaxe(out_dir)
    build_ceiling_lamp(out_dir)
    print(f"[blender_build_mine_assets] Complete -> {out_dir}")


if __name__ == "__main__":
    main()
