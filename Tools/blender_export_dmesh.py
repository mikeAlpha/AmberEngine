bl_info = {
    "name": "THE DEPTHS Binary Mesh (.dmesh) Exporter",
    "author": "THE DEPTHS Engine Team",
    "version": (1, 0, 0),
    "blender": (3, 0, 0),
    "location": "File > Export > THE DEPTHS (.dmesh)",
    "description": "Exports low-poly meshes to binary .dmesh v1 format with sidecar .dmeta.xml metadata.",
    "category": "Import-Export",
}

import math
import os
import struct
import sys
import xml.etree.ElementTree as ET
from xml.dom import minidom

try:
    import bpy
    import bmesh
    from mathutils import Vector
except ImportError:
    bpy = None

MAGIC = b"DMSH"
VERSION = 1

FLAG_HAS_NORMALS = 1 << 0
FLAG_HAS_UVS = 1 << 1
FLAG_HAS_COLORS = 1 << 2
FLAG_FLAT_SHADED = 1 << 3

VERTEX_STRIDE = 44  # 3f pos + 3f norm + 2f uv + 3f color

SOCKET_GENERIC = 0
SOCKET_LIGHT = 1
SOCKET_SPAWN = 2
SOCKET_COLLIDER = 3
SOCKET_INTERACTION = 4
SOCKET_PATROL = 5

SOCKET_TAG_NAMES = {
    SOCKET_GENERIC: "generic",
    SOCKET_LIGHT: "light",
    SOCKET_SPAWN: "spawn",
    SOCKET_COLLIDER: "collider",
    SOCKET_INTERACTION: "interaction",
    SOCKET_PATROL: "patrol",
}


def b2e_vec3(v):
    """Convert Blender Z-up right-handed coords to Engine Y-up right-handed."""
    return (float(v[0]), float(v[2]), float(-v[1]))


def pack_fixed_str(s, size=32):
    encoded = s.encode("utf-8", errors="ignore")[: size - 1]
    return encoded + b"\x00" * (size - len(encoded))


def infer_socket_tag(name):
    low = name.lower()
    if low.startswith(("light", "lamp", "beacon")):
        return SOCKET_LIGHT
    if low.startswith(("spawn", "player", "ore_spawn")):
        return SOCKET_SPAWN
    if low.startswith(("col", "collider", "box")):
        return SOCKET_COLLIDER
    if low.startswith(("hit", "interact", "lever", "button", "door")):
        return SOCKET_INTERACTION
    if low.startswith(("patrol", "node", "waypoint")):
        return SOCKET_PATROL
    return SOCKET_GENERIC


def extract_material_info(mat):
    name = mat.name if mat else "default"
    color = (0.65, 0.65, 0.65)
    emissive = (0.0, 0.0, 0.0)
    emissive_strength = 0.0
    roughness = 0.85

    if mat and mat.use_nodes and mat.node_tree:
        for node in mat.node_tree.nodes:
            if node.type == "BSDF_PRINCIPLED":
                bc = node.inputs.get("Base Color")
                if bc:
                    color = tuple(float(c) for c in bc.default_value[:3])
                em = node.inputs.get("Emission Color") or node.inputs.get("Emission")
                if em:
                    emissive = tuple(float(c) for c in em.default_value[:3])
                es = node.inputs.get("Emission Strength")
                if es:
                    emissive_strength = float(es.default_value)
                rg = node.inputs.get("Roughness")
                if rg:
                    roughness = float(rg.default_value)
                break
    elif mat:
        color = tuple(float(c) for c in mat.diffuse_color[:3])

    return {
        "name": name,
        "color": color,
        "emissive": emissive,
        "emissiveStrength": emissive_strength,
        "roughness": roughness,
    }


def write_dmesh_and_xml(filepath, objects, asset_name=None, category="prop", flat_shaded=True,
                        solid=True, tag="solid", mineable=False, max_hits=3, ore_value=1,
                        noise_radius=0.0):
    os.makedirs(os.path.dirname(os.path.abspath(filepath)), exist_ok=True)
    if asset_name is None:
        asset_name = os.path.splitext(os.path.basename(filepath))[0]

    vertices = []  # list of (px,py,pz, nx,ny,nz, u,v, r,g,b)
    indices = []
    submeshes = []
    sockets = []
    materials = {}

    depsgraph = bpy.context.evaluated_depsgraph_get()

    for obj in objects:
        if obj.type == "EMPTY":
            loc = b2e_vec3(obj.matrix_world.translation)
            rot_b = obj.matrix_world.to_euler("XYZ")
            rot = (float(rot_b.x), float(rot_b.z), float(-rot_b.y))
            sc_b = obj.matrix_world.to_scale()
            scale = (float(sc_b.x), float(sc_b.z), float(sc_b.y))
            sockets.append({
                "name": obj.name,
                "position": loc,
                "rotation": rot,
                "scale": scale,
                "tag": infer_socket_tag(obj.name),
            })
            continue

        if obj.type != "MESH":
            continue

        eval_obj = obj.evaluated_get(depsgraph)
        mesh = eval_obj.to_mesh()
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.transform(bm, matrix=obj.matrix_world, verts=bm.verts)
        bmesh.ops.triangulate(bm, faces=bm.faces[:])
        bm.normal_update()

        uv_layer = bm.loops.layers.uv.active
        # Group faces by material slot index
        faces_by_mat = {}
        for f in bm.faces:
            faces_by_mat.setdefault(f.material_index, []).append(f)

        for mat_idx, faces in sorted(faces_by_mat.items()):
            mat = eval_obj.data.materials[mat_idx] if mat_idx < len(eval_obj.data.materials) else None
            mat_info = extract_material_info(mat)
            materials[mat_info["name"]] = mat_info
            base_col = mat_info["color"]

            index_offset = len(indices)
            s_min = [float("inf")] * 3
            s_max = [float("-inf")] * 3

            for f in faces:
                if len(f.verts) != 3:
                    continue
                fn = b2e_vec3(f.normal)
                for loop in f.loops:
                    v = loop.vert
                    p = b2e_vec3(v.co)
                    n = fn if flat_shaded else b2e_vec3(v.normal)
                    # Normalize safety
                    nlen = math.sqrt(n[0]*n[0] + n[1]*n[1] + n[2]*n[2])
                    if nlen > 1e-6:
                        n = (n[0]/nlen, n[1]/nlen, n[2]/nlen)
                    else:
                        n = (0.0, 1.0, 0.0)
                    uv = (float(loop[uv_layer].uv[0]), float(loop[uv_layer].uv[1])) if uv_layer else (0.0, 0.0)

                    for k in range(3):
                        s_min[k] = min(s_min[k], p[k])
                        s_max[k] = max(s_max[k], p[k])

                    vertices.append((
                        p[0], p[1], p[2],
                        n[0], n[1], n[2],
                        uv[0], uv[1],
                        base_col[0], base_col[1], base_col[2],
                    ))
                    indices.append(len(vertices) - 1)

            index_count = len(indices) - index_offset
            if index_count > 0:
                sm_name = obj.name if len(faces_by_mat) == 1 else f"{obj.name}_{mat_info['name']}"
                submeshes.append({
                    "name": sm_name[:31],
                    "materialName": mat_info["name"][:31],
                    "indexOffset": index_offset,
                    "indexCount": index_count,
                    "boundsMin": tuple(s_min),
                    "boundsMax": tuple(s_max),
                })

        bm.free()
        eval_obj.to_mesh_clear()

    # Global bounds
    if vertices:
        bmin = (
            min(v[0] for v in vertices),
            min(v[1] for v in vertices),
            min(v[2] for v in vertices),
        )
        bmax = (
            max(v[0] for v in vertices),
            max(v[1] for v in vertices),
            max(v[2] for v in vertices),
        )
    else:
        bmin = (0.0, 0.0, 0.0)
        bmax = (0.0, 0.0, 0.0)

    flags = FLAG_HAS_NORMALS | FLAG_HAS_UVS | FLAG_HAS_COLORS
    if flat_shaded:
        flags |= FLAG_FLAT_SHADED

    # Pack binary .dmesh (exact match to Engine/Assets/DMeshFormat.h)
    with open(filepath, "wb") as fp:
        fp.write(struct.pack(
            "<4sIIIIIII3f3f2I",
            MAGIC,
            VERSION,
            flags,
            len(submeshes),
            len(vertices),
            len(indices),
            len(sockets),
            VERTEX_STRIDE,
            bmin[0], bmin[1], bmin[2],
            bmax[0], bmax[1], bmax[2],
            0, 0,
        ))

        for sm in submeshes:
            fp.write(struct.pack(
                "<32s32sII3f3f",
                pack_fixed_str(sm["name"], 32),
                pack_fixed_str(sm["materialName"], 32),
                sm["indexOffset"],
                sm["indexCount"],
                sm["boundsMin"][0], sm["boundsMin"][1], sm["boundsMin"][2],
                sm["boundsMax"][0], sm["boundsMax"][1], sm["boundsMax"][2],
            ))

        for sock in sockets:
            fp.write(struct.pack(
                "<32s3f3f3fI",
                pack_fixed_str(sock["name"], 32),
                sock["position"][0], sock["position"][1], sock["position"][2],
                sock["rotation"][0], sock["rotation"][1], sock["rotation"][2],
                sock["scale"][0], sock["scale"][1], sock["scale"][2],
                sock["tag"],
            ))

        for v in vertices:
            fp.write(struct.pack("<11f", *v))

        if indices:
            fp.write(struct.pack(f"<{len(indices)}I", *indices))

    # Write sidecar .dmeta.xml
    xml_path = os.path.splitext(filepath)[0] + ".dmeta.xml"
    root = ET.Element("DepthsAsset", {"format": "dmesh", "version": str(VERSION)})
    ET.SubElement(root, "Info", {
        "name": asset_name,
        "mesh": os.path.basename(filepath),
        "category": category,
        "author": "blender_export_dmesh",
    })
    ET.SubElement(root, "Stats", {
        "vertices": str(len(vertices)),
        "triangles": str(len(indices) // 3),
        "submeshes": str(len(submeshes)),
        "sockets": str(len(sockets)),
    })
    ET.SubElement(root, "Bounds", {
        "min": f"{bmin[0]:.3f} {bmin[1]:.3f} {bmin[2]:.3f}",
        "max": f"{bmax[0]:.3f} {bmax[1]:.3f} {bmax[2]:.3f}",
    })
    ET.SubElement(root, "Physics", {
        "solid": "true" if solid else "false",
        "collider": "aabb",
        "tag": tag,
    })
    ET.SubElement(root, "Gameplay", {
        "mineable": "true" if mineable else "false",
        "maxHits": str(max_hits),
        "oreValue": str(ore_value),
        "noiseRadius": f"{noise_radius:.1f}",
    })

    mats_el = ET.SubElement(root, "Materials")
    for mat_info in materials.values():
        ET.SubElement(mats_el, "Material", {
            "name": mat_info["name"],
            "color": f"{mat_info['color'][0]:.3f} {mat_info['color'][1]:.3f} {mat_info['color'][2]:.3f}",
            "emissive": f"{mat_info['emissive'][0]:.3f} {mat_info['emissive'][1]:.3f} {mat_info['emissive'][2]:.3f}",
            "emissiveStrength": f"{mat_info['emissiveStrength']:.2f}",
            "roughness": f"{mat_info['roughness']:.2f}",
        })

    socks_el = ET.SubElement(root, "Sockets")
    for sock in sockets:
        ET.SubElement(socks_el, "Socket", {
            "name": sock["name"],
            "tag": SOCKET_TAG_NAMES.get(sock["tag"], "generic"),
            "pos": f"{sock['position'][0]:.3f} {sock['position'][1]:.3f} {sock['position'][2]:.3f}",
            "rot": f"{sock['rotation'][0]:.3f} {sock['rotation'][1]:.3f} {sock['rotation'][2]:.3f}",
            "scale": f"{sock['scale'][0]:.3f} {sock['scale'][1]:.3f} {sock['scale'][2]:.3f}",
        })

    pretty_xml = minidom.parseString(ET.tostring(root, encoding="utf-8")).toprettyxml(indent="  ", encoding="UTF-8")
    with open(xml_path, "wb") as xf:
        xf.write(pretty_xml)

    print(f"[dmesh] Exported {filepath} ({len(vertices)} verts, {len(indices)//3} tris, {len(submeshes)} submeshes, {len(sockets)} sockets)")
    print(f"[dmesh] Metadata {xml_path}")


if bpy is not None:
    from bpy.props import BoolProperty, FloatProperty, IntProperty, StringProperty
    from bpy_extras.io_utils import ExportHelper

    class EXPORT_OT_dmesh(bpy.types.Operator, ExportHelper):
        bl_idname = "export_scene.depths_dmesh"
        bl_label = "Export THE DEPTHS (.dmesh)"
        filename_ext = ".dmesh"

        filter_glob: StringProperty(default="*.dmesh", options={"HIDDEN"})
        use_selection: BoolProperty(name="Selected Only", default=True)
        flat_shaded: BoolProperty(name="Flat Normals (Low-Poly)", default=True)
        category: StringProperty(name="Category", default="prop")
        solid: BoolProperty(name="Solid Collider", default=True)
        tag: StringProperty(name="Physics Tag", default="solid")
        mineable: BoolProperty(name="Mineable", default=False)
        max_hits: IntProperty(name="Max Hits", default=3, min=1)
        ore_value: IntProperty(name="Ore Value", default=1, min=0)
        noise_radius: FloatProperty(name="Noise Radius", default=0.0, min=0.0)

        def execute(self, context):
            objs = list(context.selected_objects) if self.use_selection else list(context.scene.objects)
            write_dmesh_and_xml(
                self.filepath,
                objs,
                category=self.category,
                flat_shaded=self.flat_shaded,
                solid=self.solid,
                tag=self.tag,
                mineable=self.mineable,
                max_hits=self.max_hits,
                ore_value=self.ore_value,
                noise_radius=self.noise_radius,
            )
            return {"FINISHED"}

    def menu_func_export(self, context):
        self.layout.operator(EXPORT_OT_dmesh.bl_idname, text="THE DEPTHS Binary Mesh (.dmesh)")

    def register():
        bpy.utils.register_class(EXPORT_OT_dmesh)
        bpy.types.TOPBAR_MT_file_export.append(menu_func_export)

    def unregister():
        bpy.types.TOPBAR_MT_file_export.remove(menu_func_export)
        bpy.utils.unregister_class(EXPORT_OT_dmesh)

    def _run_cli():
        argv = sys.argv
        if "--" not in argv:
            return
        args = argv[argv.index("--") + 1 :]
        out_path = None
        category = "prop"
        mineable = False
        i = 0
        while i < len(args):
            if args[i] == "--out" and i + 1 < len(args):
                out_path = args[i + 1]
                i += 2
            elif args[i] == "--category" and i + 1 < len(args):
                category = args[i + 1]
                i += 2
            elif args[i] == "--mineable":
                mineable = True
                i += 1
            else:
                i += 1
        if out_path:
            write_dmesh_and_xml(
                out_path,
                list(bpy.context.scene.objects),
                category=category,
                mineable=mineable,
            )

    if __name__ == "__main__":
        _run_cli()
