"""
Modern Showcase Hall — Procedural Blender 5.x Scene Generator for Prism (D3D12).

Builds an architectural gallery specifically designed to test both:
  1. Traditional raster passes: Shadow Maps, SSAO, Cube Map Reflections, Bloom, Alpha Blending.
  2. Ray-tracing passes: Soft Shadows, RTAO, Reflections, Refractions, Colored Transmission, GI.

Usage (CLI):
  blender --background --python tools/generate_showcase_scene.py
  blender --background --python tools/generate_showcase_scene.py -- --gltf   # also export separate .gltf+.bin+.png

Usage (Blender UI):
  Open in Scripting workspace and click Run Script.
"""

import math
import os
import sys
import bpy
import bmesh
import numpy as np
from mathutils import Euler, Matrix, Vector

# ==============================================================================
# Configuration
# ==============================================================================

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
PROJECT_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..")) if os.path.basename(SCRIPT_DIR) in ("tools", "assets") else SCRIPT_DIR
OUT_DIR = os.path.join(PROJECT_ROOT, "assets")
TEX_DIR = os.path.join(OUT_DIR, "textures")
SCENE_NAME = "modern_showcase_hall"

EXPORT_SEPARATE_GLTF = "--gltf" in sys.argv
RENDER_PREVIEW = "--preview" in sys.argv


# ==============================================================================
# Scene & Collection Utilities
# ==============================================================================

def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = 1.0
    # Configure Cycles / EEVEE nicely if user opens the .blend file
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 128
    scene.cycles.max_bounces = 12
    scene.cycles.transmission_bounces = 12
    scene.cycles.transparent_max_bounces = 12
    # World background: subtle architectural twilight sky so skylight & reflections look rich
    world = bpy.data.worlds.new("ShowcaseWorld")
    scene.world = world
    if world.node_tree is None:
        world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Color"].default_value = (0.32, 0.46, 0.70, 1.0)
    bg.inputs["Strength"].default_value = 1.8
    out = nt.nodes.new("ShaderNodeOutputWorld")
    nt.links.new(bg.outputs["Background"], out.inputs["Surface"])


def make_collection(name):
    col = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(col)
    return col


def link_object(obj, col):
    col.objects.link(obj)
    return obj


# ==============================================================================
# Procedural Texture Generators (NumPy -> Packed Blender Images)
# ==============================================================================

def _value_noise_2d(h, w, freq, seed=0):
    rng = np.random.default_rng(seed)
    grid = rng.random((freq, freq), dtype=np.float32)
    y = np.linspace(0, freq, h, endpoint=False)
    x = np.linspace(0, freq, w, endpoint=False)
    yi = np.floor(y).astype(np.int32)
    xi = np.floor(x).astype(np.int32)
    yf = (y - yi)[:, None]
    xf = (x - xi)[None, :]
    # Smoothstep
    u = xf * xf * (3.0 - 2.0 * xf)
    v = yf * yf * (3.0 - 2.0 * yf)
    y0, y1 = yi % freq, (yi + 1) % freq
    x0, x1 = xi % freq, (xi + 1) % freq
    n00 = grid[np.ix_(y0, x0)]
    n10 = grid[np.ix_(y0, x1)]
    n01 = grid[np.ix_(y1, x0)]
    n11 = grid[np.ix_(y1, x1)]
    nx0 = n00 * (1.0 - u) + n10 * u
    nx1 = n01 * (1.0 - u) + n11 * u
    return nx0 * (1.0 - v) + nx1 * v


def _fbm_2d(h, w, base_freq=4, octaves=5, seed=0):
    acc = np.zeros((h, w), dtype=np.float32)
    amp = 0.5
    norm = 0.0
    for i in range(octaves):
        acc += amp * _value_noise_2d(h, w, base_freq * (2 ** i), seed=seed + i * 17)
        norm += amp
        amp *= 0.5
    return acc / norm


def _height_to_normal(height, strength=2.0):
    # Central differences with periodic wrap (tileable)
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * strength
    nx = -dx
    ny = -dy
    nz = np.ones_like(height)
    length = np.sqrt(nx * nx + ny * ny + nz * nz) + 1e-8
    rgb = np.stack([(nx / length) * 0.5 + 0.5, (ny / length) * 0.5 + 0.5, (nz / length) * 0.5 + 0.5], axis=-1)
    return np.clip(rgb, 0.0, 1.0)


def _create_image(name, rgba, colorspace='sRGB', save_path=None):
    h, w, _ = rgba.shape
    img = bpy.data.images.new(name=name, width=w, height=h, alpha=True)
    # Must set colorspace BEFORE writing pixels — changing colorspace resets generated image buffers in Blender 5.x!
    img.colorspace_settings.name = colorspace
    img.pixels.foreach_set(np.ascontiguousarray(rgba, dtype=np.float32).ravel())
    img.update()
    if save_path is not None:
        os.makedirs(os.path.dirname(save_path), exist_ok=True)
        img.filepath_raw = save_path
        img.file_format = 'PNG'
        img.save()
    img.pack()
    return img


def _load_pbr_image(sub_dir, map_name, colorspace='sRGB'):
    """Loads a downloaded CC0 PBR texture from assets/textures/<sub_dir>/<map_name>.(jpg|png) and packs it."""
    for ext in ("jpg", "png", "jpeg"):
        p = os.path.join(TEX_DIR, sub_dir, f"{map_name}.{ext}")
        if os.path.isfile(p):
            img = bpy.data.images.load(p, check_existing=True)
            img.name = f"Tex_{sub_dir}_{map_name}"
            img.colorspace_settings.name = colorspace
            img.pack()
            return img
    return None


def load_pbr_sets():
    """Loads all downloaded Poly Haven CC0 PBR texture sets (Diffuse, nor_gl, Rough, AO, Metal)."""
    sets = {}
    for name in ("marble", "concrete", "wood", "metal", "plaster", "dark_stone"):
        sets[name] = {
            "diff":  _load_pbr_image(name, "Diffuse", 'sRGB'),
            "nrm":   _load_pbr_image(name, "nor_gl",  'Non-Color'),
            "rough": _load_pbr_image(name, "Rough",   'Non-Color'),
            "ao":    _load_pbr_image(name, "AO",      'Non-Color'),
            "metal": _load_pbr_image(name, "Metal",   'Non-Color'),
        }
    return sets


def generate_textures():
    tex = {}
    tex["pbr"] = load_pbr_sets()

    # 1. White Veined Marble (Floor & Hero Pedestals)
    s = 512
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32) / s
    warp = _fbm_2d(s, s, base_freq=4, octaves=5, seed=11)
    vein = np.abs(np.sin((xx * 3.0 + yy * 1.5 + warp * 2.8) * math.pi))
    vein_sharp = np.power(np.clip(1.0 - vein, 0.0, 1.0), 6.0)
    fine_grain = _fbm_2d(s, s, base_freq=16, octaves=3, seed=23)

    base = np.zeros((s, s, 4), dtype=np.float32)
    base[..., 0] = 0.90 - 0.34 * vein_sharp - 0.04 * fine_grain
    base[..., 1] = 0.89 - 0.36 * vein_sharp - 0.04 * fine_grain
    base[..., 2] = 0.87 - 0.35 * vein_sharp - 0.03 * fine_grain
    base[..., 3] = 1.0
    tex["marble_col"] = _create_image("Tex_Marble_Color", np.clip(base, 0.0, 1.0), 'sRGB')

    rough_val = np.clip(0.08 + 0.14 * vein_sharp + 0.04 * fine_grain, 0.04, 0.35)
    rough = np.stack([rough_val, rough_val, rough_val, np.ones_like(rough_val)], axis=-1)
    tex["marble_rough"] = _create_image("Tex_Marble_Rough", rough, 'Non-Color')

    nrm_rgb = _height_to_normal(0.5 * fine_grain - 0.4 * vein_sharp, strength=1.2)
    nrm = np.concatenate([nrm_rgb, np.ones((s, s, 1), dtype=np.float32)], axis=-1)
    tex["marble_nrm"] = _create_image("Tex_Marble_Normal", nrm, 'Non-Color')

    # 2. Architectural Board-Formed Concrete (Walls & Columns)
    c_noise = _fbm_2d(s, s, base_freq=8, octaves=5, seed=41)
    c_fine = _fbm_2d(s, s, base_freq=32, octaves=3, seed=53)
    # Subtle horizontal & vertical panel seams
    seam_x = np.exp(-np.minimum(xx * 2 % 1.0, 1.0 - (xx * 2 % 1.0)) * 180.0)
    seam_y = np.exp(-np.minimum(yy * 4 % 1.0, 1.0 - (yy * 4 % 1.0)) * 180.0)
    seam = np.clip(seam_x + seam_y, 0.0, 1.0)

    c_lum = np.clip(0.42 + 0.14 * (c_noise - 0.5) + 0.06 * (c_fine - 0.5) - 0.14 * seam, 0.15, 0.70)
    conc = np.stack([c_lum * 1.01, c_lum * 1.00, c_lum * 0.98, np.ones_like(c_lum)], axis=-1)
    tex["concrete_col"] = _create_image("Tex_Concrete_Color", conc, 'sRGB')

    c_rough_v = np.clip(0.72 + 0.18 * (c_fine - 0.5) + 0.15 * seam, 0.5, 0.95)
    c_rough = np.stack([c_rough_v, c_rough_v, c_rough_v, np.ones_like(c_rough_v)], axis=-1)
    tex["concrete_rough"] = _create_image("Tex_Concrete_Rough", c_rough, 'Non-Color')

    c_nrm_rgb = _height_to_normal(c_noise * 0.5 + c_fine * 0.5 - seam * 0.6, strength=3.0)
    c_nrm = np.concatenate([c_nrm_rgb, np.ones((s, s, 1), dtype=np.float32)], axis=-1)
    tex["concrete_nrm"] = _create_image("Tex_Concrete_Normal", c_nrm, 'Non-Color')

    # 3. Dark Walnut Wood (Benches & Acoustic Slats)
    w_noise = _fbm_2d(s, s, base_freq=4, octaves=4, seed=71)
    rings = 0.5 + 0.5 * np.sin((xx * 18.0 + w_noise * 6.5) * math.pi)
    wood = np.zeros((s, s, 4), dtype=np.float32)
    wood[..., 0] = 0.16 + 0.14 * rings
    wood[..., 1] = 0.08 + 0.08 * rings
    wood[..., 2] = 0.04 + 0.04 * rings
    wood[..., 3] = 1.0
    tex["wood_col"] = _create_image("Tex_Walnut_Color", np.clip(wood, 0.0, 1.0), 'sRGB')

    w_rough_v = np.clip(0.32 + 0.18 * (1.0 - rings), 0.2, 0.6)
    w_rough = np.stack([w_rough_v, w_rough_v, w_rough_v, np.ones_like(w_rough_v)], axis=-1)
    tex["wood_rough"] = _create_image("Tex_Walnut_Rough", w_rough, 'Non-Color')

    # 4. Brushed Metal Roughness Map
    b_streak = _value_noise_2d(s, s, freq=128, seed=89)
    b_streak = np.mean(np.stack([np.roll(b_streak, k, axis=1) for k in range(-6, 7)], axis=0), axis=0)
    b_val = np.clip(0.18 + 0.14 * (b_streak - 0.5), 0.08, 0.35)
    b_img = np.stack([b_val, b_val, b_val, np.ones_like(b_val)], axis=-1)
    tex["brushed_rough"] = _create_image("Tex_BrushedMetal_Rough", b_img, 'Non-Color')

    # 5. Modern Architectural Stained Glass Mosaic (RGBA: colored translucent panes + opaque dark mullions)
    sg = 512
    sg_rgba = np.zeros((sg, sg, 4), dtype=np.float32)
    sg_noise = _fbm_2d(sg, sg, base_freq=8, octaves=4, seed=103)

    # Mondrian / Bauhaus inspired grid cells: (x0, y0, x1, y1, (r, g, b, a))
    panes = [
        (0.00, 0.00, 0.30, 0.35, (0.88, 0.12, 0.18, 0.56)),  # Ruby red
        (0.30, 0.00, 0.65, 0.25, (0.95, 0.68, 0.10, 0.52)),  # Amber gold
        (0.65, 0.00, 1.00, 0.40, (0.10, 0.38, 0.90, 0.56)),  # Cobalt blue
        (0.00, 0.35, 0.22, 0.72, (0.12, 0.76, 0.52, 0.52)),  # Emerald
        (0.22, 0.25, 0.65, 0.58, (0.92, 0.95, 0.98, 0.30)),  # Pale frosted clear
        (0.22, 0.58, 0.52, 1.00, (0.62, 0.18, 0.86, 0.55)),  # Amethyst violet
        (0.52, 0.58, 0.82, 0.82, (0.96, 0.42, 0.12, 0.54)),  # Sunset orange
        (0.65, 0.40, 1.00, 0.58, (0.12, 0.80, 0.92, 0.50)),  # Cyan
        (0.82, 0.58, 1.00, 1.00, (0.88, 0.14, 0.42, 0.56)),  # Magenta-rose
        (0.00, 0.72, 0.22, 1.00, (0.95, 0.82, 0.20, 0.50)),  # Warm yellow
        (0.52, 0.82, 0.82, 1.00, (0.15, 0.55, 0.88, 0.52)),  # Cerulean
    ]
    border = 0.014
    gy, gx = np.mgrid[0:sg, 0:sg].astype(np.float32) / sg

    # Fill dark metallic lead frame everywhere first (opaque alpha = 1.0)
    sg_rgba[..., 0] = 0.04
    sg_rgba[..., 1] = 0.045
    sg_rgba[..., 2] = 0.055
    sg_rgba[..., 3] = 1.0

    for x0, y0, x1, y1, col in panes:
        mask = (gx >= x0 + border) & (gx <= x1 - border) & (gy >= y0 + border) & (gy <= y1 - border)
        tint = 0.88 + 0.24 * sg_noise
        sg_rgba[mask, 0] = np.clip(col[0] * tint[mask], 0.0, 1.0)
        sg_rgba[mask, 1] = np.clip(col[1] * tint[mask], 0.0, 1.0)
        sg_rgba[mask, 2] = np.clip(col[2] * tint[mask], 0.0, 1.0)
        sg_rgba[mask, 3] = col[3]

    sg_path = os.path.join(TEX_DIR, "stained_glass", "Mosaic.png")
    tex["stained_glass"] = _create_image("Tex_StainedGlass_Mosaic", sg_rgba, 'sRGB', save_path=sg_path)
    return tex


# ==============================================================================
# Material Factory (Blender 5.x Safe + glTF 2.0 Friendly)
# ==============================================================================

def _set_input(node, names, value):
    if isinstance(names, str):
        names = (names,)
    for n in names:
        if n in node.inputs:
            node.inputs[n].default_value = value
            return node.inputs[n]
    return None


def _get_input(node, names):
    if isinstance(names, str):
        names = (names,)
    for n in names:
        if n in node.inputs:
            return node.inputs[n]
    return None


def _make_bsdf_material(name):
    mat = bpy.data.materials.new(name=name)
    if mat.node_tree is None:
        mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next((n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if bsdf is None:
        nt.nodes.clear()
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        out = nt.nodes.new("ShaderNodeOutputMaterial")
        nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return mat, nt, bsdf


def _link_image(nt, img, target_socket, use_alpha_socket=None):
    tex_node = nt.nodes.new("ShaderNodeTexImage")
    tex_node.image = img
    nt.links.new(tex_node.outputs["Color"], target_socket)
    if use_alpha_socket is not None:
        nt.links.new(tex_node.outputs["Alpha"], use_alpha_socket)
    return tex_node


def _link_normal_map(nt, img, bsdf, strength=1.0):
    tex_node = nt.nodes.new("ShaderNodeTexImage")
    tex_node.image = img
    nrm_node = nt.nodes.new("ShaderNodeNormalMap")
    nrm_node.inputs["Strength"].default_value = strength
    nt.links.new(tex_node.outputs["Color"], nrm_node.inputs["Color"])
    nt.links.new(nrm_node.outputs["Normal"], _get_input(bsdf, "Normal"))


def _get_or_create_gltf_output_group():
    """Official glTF-Blender-IO convention for exporting occlusionTexture (AO map)."""
    grp_name = "glTF Material Output"
    if grp_name in bpy.data.node_groups:
        return bpy.data.node_groups[grp_name]
    grp = bpy.data.node_groups.new(grp_name, 'ShaderNodeTree')
    if hasattr(grp, "interface"):
        grp.interface.new_socket(name="Occlusion", in_out='INPUT', socket_type='NodeSocketFloat')
    else:
        grp.inputs.new('NodeSocketFloat', "Occlusion")
    return grp


def _link_gltf_ao(nt, ao_img):
    if ao_img is None:
        return
    tex_node = nt.nodes.new("ShaderNodeTexImage")
    tex_node.image = ao_img
    grp_node = nt.nodes.new("ShaderNodeGroup")
    grp_node.node_tree = _get_or_create_gltf_output_group()
    nt.links.new(tex_node.outputs["Color"], grp_node.inputs["Occlusion"])


def _wire_pbr_set(nt, bsdf, pbr_set, fallback_col=None, fallback_rough=None, fallback_nrm=None,
                  normal_strength=1.0, tint_color=None):
    """Connects downloaded CC0 PBR maps (Diffuse, Rough, Metal, Normal, AO), falling back cleanly."""
    diff = pbr_set.get("diff") or fallback_col
    rough = pbr_set.get("rough") or fallback_rough
    nrm = pbr_set.get("nrm") or fallback_nrm
    metal = pbr_set.get("metal")
    ao = pbr_set.get("ao")

    if diff is not None:
        if tint_color is not None:
            tex_node = nt.nodes.new("ShaderNodeTexImage")
            tex_node.image = diff
            mix = nt.nodes.new("ShaderNodeMix")
            mix.data_type = 'RGBA'
            mix.blend_type = 'MULTIPLY'
            mix.inputs["Factor"].default_value = 1.0
            mix.inputs[7].default_value = tint_color  # B socket
            nt.links.new(tex_node.outputs["Color"], mix.inputs[6])  # A socket
            nt.links.new(mix.outputs[2], _get_input(bsdf, "Base Color"))  # Result
        else:
            _link_image(nt, diff, _get_input(bsdf, "Base Color"))
    if rough is not None:
        _link_image(nt, rough, _get_input(bsdf, "Roughness"))
    if metal is not None:
        _link_image(nt, metal, _get_input(bsdf, "Metallic"))
    if nrm is not None:
        _link_normal_map(nt, nrm, bsdf, strength=normal_strength)
    if ao is not None:
        _link_gltf_ao(nt, ao)


def create_materials(tex):
    mats = {}
    pbr = tex.get("pbr", {})

    # --- 1. Opaque Architectural Materials (Real CC0 Poly Haven PBR Maps + Procedural Fallback) ---
    m, nt, bsdf = _make_bsdf_material("Mat_Marble_Floor")
    _wire_pbr_set(nt, bsdf, pbr.get("marble", {}), tex["marble_col"], tex["marble_rough"], tex["marble_nrm"], normal_strength=0.45)
    _set_input(bsdf, ("Coat Weight", "Coat"), 0.35)
    _set_input(bsdf, ("Coat Roughness",), 0.05)
    mats["marble"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_DarkMarble_Pedestal")
    _wire_pbr_set(nt, bsdf, pbr.get("dark_stone", {}), normal_strength=0.55, tint_color=(0.35, 0.37, 0.42, 1.0))
    _set_input(bsdf, ("Coat Weight", "Coat"), 0.30)
    _set_input(bsdf, ("Coat Roughness",), 0.08)
    mats["dark_marble"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Concrete_Wall")
    _wire_pbr_set(nt, bsdf, pbr.get("concrete", {}), tex["concrete_col"], tex["concrete_rough"], tex["concrete_nrm"], normal_strength=0.80)
    mats["concrete"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Walnut_Wood")
    _wire_pbr_set(nt, bsdf, pbr.get("wood", {}), tex["wood_col"], tex["wood_rough"], normal_strength=0.65)
    mats["wood"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Matte_Plaster")
    _wire_pbr_set(nt, bsdf, pbr.get("plaster", {}), normal_strength=0.50)
    mats["plaster"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Terracotta_Ceramic")
    _wire_pbr_set(nt, bsdf, pbr.get("plaster", {}), normal_strength=0.45, tint_color=(0.76, 0.28, 0.16, 1.0))
    mats["terracotta"] = m

    # --- 2. Metals (Cube Map & Ray-Traced Reflection Benchmarks) ---
    m, nt, bsdf = _make_bsdf_material("Mat_Mirror_Chrome")
    _set_input(bsdf, "Base Color", (0.96, 0.97, 0.98, 1.0))
    _set_input(bsdf, "Metallic", 1.0)
    _set_input(bsdf, "Roughness", 0.02)
    mats["chrome"] = m

    metal_pbr = pbr.get("metal", {})
    m, nt, bsdf = _make_bsdf_material("Mat_Brushed_Gold")
    _set_input(bsdf, "Base Color", (0.95, 0.72, 0.28, 1.0))
    _set_input(bsdf, "Metallic", 1.0)
    _link_image(nt, metal_pbr.get("rough") or tex["brushed_rough"], _get_input(bsdf, "Roughness"))
    if metal_pbr.get("nrm") is not None:
        _link_normal_map(nt, metal_pbr["nrm"], bsdf, strength=0.20)
    mats["gold"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Satin_Copper")
    _set_input(bsdf, "Base Color", (0.90, 0.45, 0.30, 1.0))
    _set_input(bsdf, "Metallic", 1.0)
    _link_image(nt, metal_pbr.get("rough") or tex["brushed_rough"], _get_input(bsdf, "Roughness"))
    if metal_pbr.get("nrm") is not None:
        _link_normal_map(nt, metal_pbr["nrm"], bsdf, strength=0.15)
    mats["copper"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Dark_Titanium")
    _wire_pbr_set(nt, bsdf, metal_pbr, normal_strength=0.45, tint_color=(0.28, 0.30, 0.34, 1.0))
    if metal_pbr.get("metal") is None:
        _set_input(bsdf, "Metallic", 0.92)
    mats["dark_metal"] = m

    # --- 3. Half-Transparent Materials (Stained Glass / Tinted Acrylic / Frosted) ---
    # Exports glTF alphaMode=BLEND (for raster) + KHR_materials_transmission + IOR (for ray tracing)
    m, nt, bsdf = _make_bsdf_material("Mat_StainedGlass_Mosaic")
    _link_image(nt, tex["stained_glass"], _get_input(bsdf, "Base Color"), _get_input(bsdf, "Alpha"))
    _set_input(bsdf, "Roughness", 0.08)
    _set_input(bsdf, ("Transmission Weight", "Transmission"), 0.70)
    _set_input(bsdf, "IOR", 1.52)
    if hasattr(m, "surface_render_method"):
        m.surface_render_method = 'BLENDED'
    mats["stained_glass"] = m

    for key, label, rgba, rough in [
        ("tinted_amber", "Mat_TintedGlass_Amber", (0.96, 0.58, 0.12, 1.0), 0.06),
        ("tinted_cyan",  "Mat_TintedGlass_Cyan",  (0.10, 0.80, 0.92, 1.0), 0.06),
        ("tinted_rose",  "Mat_TintedGlass_Rose",  (0.92, 0.16, 0.42, 1.0), 0.06),
    ]:
        m, nt, bsdf = _make_bsdf_material(label)
        _set_input(bsdf, "Base Color", rgba)
        _set_input(bsdf, "Alpha", 0.48)
        _set_input(bsdf, "Roughness", rough)
        _set_input(bsdf, ("Transmission Weight", "Transmission"), 0.78)
        _set_input(bsdf, "IOR", 1.50)
        if hasattr(m, "surface_render_method"):
            m.surface_render_method = 'BLENDED'
        mats[key] = m

    m, nt, bsdf = _make_bsdf_material("Mat_FrostedGlass")
    _set_input(bsdf, "Base Color", (0.88, 0.93, 0.97, 1.0))
    _set_input(bsdf, "Alpha", 0.55)
    _set_input(bsdf, "Roughness", 0.35)
    _set_input(bsdf, ("Transmission Weight", "Transmission"), 0.85)
    _set_input(bsdf, "IOR", 1.50)
    if hasattr(m, "surface_render_method"):
        m.surface_render_method = 'BLENDED'
    mats["frosted_glass"] = m

    # --- 4. Full-Transparent Materials (Clear Optical Glass & High-IOR Crystal Prism) ---
    # Standard glTF PBR transmission (alpha=1.0, transmissionFactor=1.0, IOR=1.52 / 1.75)
    m, nt, bsdf = _make_bsdf_material("Mat_ClearGlass_Optical")
    _set_input(bsdf, "Base Color", (0.98, 0.995, 1.0, 1.0))
    _set_input(bsdf, "Roughness", 0.015)
    _set_input(bsdf, ("Transmission Weight", "Transmission"), 1.0)
    _set_input(bsdf, "IOR", 1.52)
    mats["clear_glass"] = m

    m, nt, bsdf = _make_bsdf_material("Mat_Crystal_Prism")
    _set_input(bsdf, "Base Color", (0.96, 0.98, 1.0, 1.0))
    _set_input(bsdf, "Roughness", 0.01)
    _set_input(bsdf, ("Transmission Weight", "Transmission"), 1.0)
    _set_input(bsdf, "IOR", 1.75)  # High IOR flint/crystal glass for strong refraction
    mats["crystal_prism"] = m

    # --- 5. Emissive Materials (HDR Bloom Triggers via KHR_materials_emissive_strength) ---
    for key, label, col, strength in [
        ("emit_warm",    "Mat_Emissive_WarmWhite", (1.0, 0.88, 0.70, 1.0), 8.0),
        ("emit_cyan",    "Mat_Emissive_NeonCyan",  (0.15, 0.88, 1.0, 1.0), 12.0),
        ("emit_magenta", "Mat_Emissive_NeonPink",  (1.0, 0.18, 0.58, 1.0), 12.0),
        ("emit_amber",   "Mat_Emissive_CoreGold",  (1.0, 0.62, 0.15, 1.0), 16.0),
    ]:
        m, nt, bsdf = _make_bsdf_material(label)
        _set_input(bsdf, "Base Color", col)
        _set_input(bsdf, ("Emission Color", "Emission"), col)
        _set_input(bsdf, "Emission Strength", strength)
        _set_input(bsdf, "Roughness", 0.2)
        mats[key] = m

    return mats


# ==============================================================================
# BMesh Geometry Builders (Clean Topology, Outward Normals, Proper UVs)
# ==============================================================================

def _apply_box_uv(bm, uv_scale=0.5):
    uv_layer = bm.loops.layers.uv.verify()
    for face in bm.faces:
        n = face.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in face.loops:
            co = loop.vert.co
            if az >= ax and az >= ay:
                u, v = co.x, co.y
            elif ax >= ay and ax >= az:
                u, v = co.y, co.z
            else:
                u, v = co.x, co.z
            loop[uv_layer].uv = (u * uv_scale, v * uv_scale)


def _finalize_mesh(name, bm, loc, rot, mat, col, smooth=False, box_uv_scale=None):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ngons = [f for f in bm.faces if len(f.verts) > 4]
    if ngons:
        bmesh.ops.triangulate(bm, faces=ngons)
    if box_uv_scale is not None:
        _apply_box_uv(bm, box_uv_scale)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    if smooth and len(mesh.polygons) > 0:
        mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))
    if mat is not None:
        mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    obj.location = Vector(loc)
    obj.rotation_euler = Euler(rot, 'XYZ')
    link_object(obj, col)
    return obj


def add_box(name, size, loc, mat, col, rot=(0, 0, 0), bevel=0.015, uv_scale=0.35, face_uv=False):
    bm = bmesh.new()
    sx, sy, sz = size
    bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Diagonal((sx, sy, sz, 1.0)))
    if bevel > 0.0:
        min_dim = min(sx, sy, sz)
        w = min(bevel, min_dim * 0.25)
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=w, segments=2, affect='EDGES', clamp_overlap=True)
    if face_uv:
        # Map 0..1 cleanly across the largest faces (ideal for stained glass panels)
        bm.normal_update()
        uv_layer = bm.loops.layers.uv.verify()
        for face in bm.faces:
            n = face.normal
            ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
            for loop in face.loops:
                co = loop.vert.co
                if ax >= ay and ax >= az:
                    u = (co.y / sy) + 0.5
                    v = (co.z / sz) + 0.5
                elif ay >= ax and ay >= az:
                    u = (co.x / sx) + 0.5
                    v = (co.z / sz) + 0.5
                else:
                    u = (co.x / sx) + 0.5
                    v = (co.y / sy) + 0.5
                loop[uv_layer].uv = (u, v)
        return _finalize_mesh(name, bm, loc, rot, mat, col, smooth=False, box_uv_scale=None)
    return _finalize_mesh(name, bm, loc, rot, mat, col, smooth=False, box_uv_scale=uv_scale)


def add_cylinder(name, radius, depth, loc, mat, col, segments=48, rot=(0, 0, 0), smooth=True, bevel=0.0):
    bm = bmesh.new()
    bmesh.ops.create_cone(
        bm, cap_ends=True, cap_tris=False, segments=segments,
        radius1=radius, radius2=radius, depth=depth
    )
    if bevel > 0.0:
        rim_edges = [e for e in bm.edges if abs(e.verts[0].co.z - e.verts[1].co.z) < 1e-4]
        bmesh.ops.bevel(bm, geom=rim_edges, offset=bevel, segments=2, affect='EDGES', clamp_overlap=True)
    return _finalize_mesh(name, bm, loc, rot, mat, col, smooth=smooth, box_uv_scale=0.5)


def add_sphere(name, radius, loc, mat, col, u_seg=48, v_seg=32):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=u_seg, v_segments=v_seg, radius=radius)
    uv_layer = bm.loops.layers.uv.verify()
    for face in bm.faces:
        for loop in face.loops:
            p = loop.vert.co.normalized()
            u = 0.5 + math.atan2(p.y, p.x) / (2.0 * math.pi)
            v = 0.5 + math.asin(max(-1.0, min(1.0, p.z))) / math.pi
            loop[uv_layer].uv = (u, v)
    return _finalize_mesh(name, bm, loc, (0, 0, 0), mat, col, smooth=True)


def add_prism(name, radius, height, sides, loc, mat, col, rot=(0, 0, 0), bevel=0.012):
    bm = bmesh.new()
    bmesh.ops.create_cone(
        bm, cap_ends=True, cap_tris=False, segments=sides,
        radius1=radius, radius2=radius, depth=height
    )
    if bevel > 0.0:
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bevel, segments=2, affect='EDGES', clamp_overlap=True)
    return _finalize_mesh(name, bm, loc, rot, mat, col, smooth=False, box_uv_scale=0.6)


def add_torus(name, major_r, minor_r, loc, mat, col, major_seg=64, minor_seg=28, rot=(0, 0, 0)):
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()
    rings = []
    for i in range(major_seg):
        theta = 2.0 * math.pi * i / major_seg
        ct, st = math.cos(theta), math.sin(theta)
        ring = []
        for j in range(minor_seg):
            phi = 2.0 * math.pi * j / minor_seg
            cp, sp = math.cos(phi), math.sin(phi)
            r = major_r + minor_r * cp
            ring.append(bm.verts.new((r * ct, r * st, minor_r * sp)))
        rings.append(ring)
    for i in range(major_seg):
        i_next = (i + 1) % major_seg
        for j in range(minor_seg):
            j_next = (j + 1) % minor_seg
            f = bm.faces.new((rings[i][j], rings[i_next][j], rings[i_next][j_next], rings[i][j_next]))
            uvs = [
                (i / major_seg, j / minor_seg),
                ((i + 1) / major_seg, j / minor_seg),
                ((i + 1) / major_seg, (j + 1) / minor_seg),
                (i / major_seg, (j + 1) / minor_seg),
            ]
            for loop, uv in zip(f.loops, uvs):
                loop[uv_layer].uv = uv
    return _finalize_mesh(name, bm, loc, rot, mat, col, smooth=True)


def add_torus_knot(name, loc, mat, col, p=2, q=3, major_r=0.52, minor_r=0.22, tube_r=0.085, steps=160, rad_seg=20):
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()

    def knot_pt(t):
        r = major_r + minor_r * math.cos(q * t)
        return Vector((r * math.cos(p * t), r * math.sin(p * t), minor_r * math.sin(q * t)))

    rings = []
    for i in range(steps):
        t = 2.0 * math.pi * i / steps
        c = knot_pt(t)
        tang = (knot_pt(t + 1e-3) - knot_pt(t - 1e-3)).normalized()
        up = Vector((0.0, 0.0, 1.0))
        if abs(tang.dot(up)) > 0.95:
            up = Vector((1.0, 0.0, 0.0))
        normal = tang.cross(up).normalized()
        binormal = tang.cross(normal).normalized()
        ring = []
        for j in range(rad_seg):
            phi = 2.0 * math.pi * j / rad_seg
            offset = (normal * math.cos(phi) + binormal * math.sin(phi)) * tube_r
            ring.append(bm.verts.new(c + offset))
        rings.append(ring)

    for i in range(steps):
        i_next = (i + 1) % steps
        for j in range(rad_seg):
            j_next = (j + 1) % rad_seg
            f = bm.faces.new((rings[i][j], rings[i_next][j], rings[i_next][j_next], rings[i][j_next]))
            uvs = [
                (i / steps * 4.0, j / rad_seg),
                ((i + 1) / steps * 4.0, j / rad_seg),
                ((i + 1) / steps * 4.0, (j + 1) / rad_seg),
                (i / steps * 4.0, (j + 1) / rad_seg),
            ]
            for loop, uv in zip(f.loops, uvs):
                loop[uv_layer].uv = uv
    return _finalize_mesh(name, bm, loc, (0, 0, 0), mat, col, smooth=True)


def add_lathe_vessel(name, profile, loc, mat, col, segments=56, wall_thickness=0.0):
    """Revolves a list of (radius, z) points. If wall_thickness > 0, adds an inner wall for hollow glass."""
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()

    pts = list(profile)
    if wall_thickness > 0.0:
        z_min = profile[0][1]
        inner = [(max(0.015, r - wall_thickness), max(z_min + wall_thickness, z)) for (r, z) in reversed(profile)]
        pts = pts + inner

    rings = []
    for r, z in pts:
        ring = []
        for i in range(segments):
            a = 2.0 * math.pi * i / segments
            ring.append(bm.verts.new((r * math.cos(a), r * math.sin(a), z)))
        rings.append(ring)

    n_rings = len(rings)
    for k in range(n_rings - 1):
        for i in range(segments):
            i_next = (i + 1) % segments
            f = bm.faces.new((rings[k][i], rings[k][i_next], rings[k + 1][i_next], rings[k + 1][i]))
            uvs = [
                (i / segments, k / (n_rings - 1)),
                ((i + 1) / segments, k / (n_rings - 1)),
                ((i + 1) / segments, (k + 1) / (n_rings - 1)),
                (i / segments, (k + 1) / (n_rings - 1)),
            ]
            for loop, uv in zip(f.loops, uvs):
                loop[uv_layer].uv = uv

    # Cap bottom (and top if solid; hollow vessel has open top lip & solid bottom floor)
    bm.faces.new(list(reversed(rings[0])))
    bm.faces.new(rings[-1])

    return _finalize_mesh(name, bm, loc, (0, 0, 0), mat, col, smooth=True)


def add_curved_mirror(name, radius, arc_deg, height, thickness, loc, mat, col, segments=48, rot=(0, 0, 0)):
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()
    half_arc = math.radians(arc_deg) * 0.5
    r_in = radius
    r_out = radius + thickness
    z0, z1 = 0.0, height

    in_bot, in_top, out_bot, out_top = [], [], [], []
    for i in range(segments + 1):
        t = i / segments
        a = -half_arc + t * 2.0 * half_arc
        ca, sa = math.cos(a), math.sin(a)
        in_bot.append(bm.verts.new((r_in * ca, r_in * sa, z0)))
        in_top.append(bm.verts.new((r_in * ca, r_in * sa, z1)))
        out_bot.append(bm.verts.new((r_out * ca, r_out * sa, z0)))
        out_top.append(bm.verts.new((r_out * ca, r_out * sa, z1)))

    for i in range(segments):
        # Inner concave mirror face
        f1 = bm.faces.new((in_bot[i], in_top[i], in_top[i + 1], in_bot[i + 1]))
        # Outer back face
        f2 = bm.faces.new((out_bot[i], out_bot[i + 1], out_top[i + 1], out_top[i]))
        # Top & bottom caps
        bm.faces.new((in_top[i], out_top[i], out_top[i + 1], in_top[i + 1]))
        bm.faces.new((in_bot[i], in_bot[i + 1], out_bot[i + 1], out_bot[i]))
        for f in (f1, f2):
            for loop in f.loops:
                loop[uv_layer].uv = (i / segments, loop.vert.co.z / height)

    # End caps
    bm.faces.new((in_bot[0], out_bot[0], out_top[0], in_top[0]))
    bm.faces.new((in_bot[-1], in_top[-1], out_top[-1], out_bot[-1]))
    return _finalize_mesh(name, bm, loc, rot, mat, col, smooth=True)


# ==============================================================================
# Scene Builders
# ==============================================================================

def build_architecture(mats, col):
    # Hall dimensions: X in [-8, 8] (16m), Y in [-11, 11] (22m), Z in [0, 7] (7m)
    # 1. Polished Veined Marble Floor + recessed dark border
    add_box("Floor_Main_Marble", (16.0, 22.0, 0.20), (0, 0, -0.10), mats["marble"], col, bevel=0.0, uv_scale=0.25)
    add_box("Floor_Center_Runner", (4.2, 16.0, 0.015), (0, 0, 0.0075), mats["dark_marble"], col, bevel=0.005, uv_scale=0.3)

    # 2. Outer Walls (Concrete) with architectural alcoves on the West (left) wall
    # East wall (X = +8) has a huge window opening for directional sunlight!
    add_box("Wall_North_Back", (16.4, 0.4, 7.2), (0, 11.2, 3.6), mats["concrete"], col, bevel=0.02)
    add_box("Wall_South_Front", (16.4, 0.4, 7.2), (0, -11.2, 3.6), mats["concrete"], col, bevel=0.02)
    add_box("Wall_West_Solid", (0.4, 22.4, 7.2), (-8.2, 0, 3.6), mats["concrete"], col, bevel=0.02)

    # East wall piers (leaving 3 tall daylight bays between Y = -8..+8 for crisp sun shadows)
    add_box("Wall_East_SouthPier", (0.4, 3.2, 7.2), (8.2, -9.6, 3.6), mats["concrete"], col, bevel=0.02)
    add_box("Wall_East_NorthPier", (0.4, 3.2, 7.2), (8.2, 9.6, 3.6), mats["concrete"], col, bevel=0.02)
    add_box("Wall_East_LowerSill", (0.4, 16.4, 0.8), (8.2, 0, 0.4), mats["concrete"], col, bevel=0.02)
    add_box("Wall_East_Header", (0.4, 16.4, 1.4), (8.2, 0, 6.5), mats["concrete"], col, bevel=0.02)
    for y_mullion in (-3.0, 3.0):
        add_box(f"Wall_East_Mullion_{y_mullion:+.0f}", (0.35, 0.45, 5.2), (8.15, y_mullion, 3.4), mats["dark_metal"], col, bevel=0.01)

    # 3. Ceiling with Central Skylight Opening & Shadow-Casting Louver Slats
    add_box("Ceiling_West_Slab", (5.2, 22.4, 0.35), (-5.6, 0, 7.0), mats["concrete"], col, bevel=0.02)
    add_box("Ceiling_East_Slab", (5.2, 22.4, 0.35), (5.6, 0, 7.0), mats["concrete"], col, bevel=0.02)
    add_box("Ceiling_North_Slab", (6.0, 3.4, 0.35), (0, 9.5, 7.0), mats["concrete"], col, bevel=0.02)
    add_box("Ceiling_South_Slab", (6.0, 3.4, 0.35), (0, -9.5, 7.0), mats["concrete"], col, bevel=0.02)

    # Skylight louvers (create dramatic rhythmic shadow stripes across the hall!)
    for idx, y_pos in enumerate(np.linspace(-7.4, 7.4, 17)):
        add_box(f"Skylight_Louver_{idx:02d}", (6.0, 0.14, 0.42), (0, float(y_pos), 6.95), mats["concrete"], col, bevel=0.01)

    # Coffered ceiling cross-beams (great for AO crevices)
    for idx, y_pos in enumerate((-7.5, -2.5, 2.5, 7.5)):
        add_box(f"Ceiling_Beam_W_{idx}", (5.0, 0.35, 0.45), (-5.5, y_pos, 6.6), mats["concrete"], col, bevel=0.015)
        add_box(f"Ceiling_Beam_E_{idx}", (5.0, 0.35, 0.45), (5.5, y_pos, 6.6), mats["concrete"], col, bevel=0.015)

    # 4. Fluted Colonnade Columns (Left & Right) — strong vertical shadows & AO contact
    for side_name, x_pos in (("W", -5.2), ("E", 5.2)):
        for idx, y_pos in enumerate((-7.5, -2.5, 2.5, 7.5)):
            # Square plinth + capital + cylindrical shaft
            add_box(f"Col_{side_name}{idx}_Base", (0.85, 0.85, 0.30), (x_pos, y_pos, 0.15), mats["dark_marble"], col, bevel=0.02)
            add_cylinder(f"Col_{side_name}{idx}_Shaft", 0.32, 6.1, (x_pos, y_pos, 3.35), mats["concrete"], col, segments=24)
            add_box(f"Col_{side_name}{idx}_Cap", (0.88, 0.88, 0.28), (x_pos, y_pos, 6.54), mats["dark_metal"], col, bevel=0.02)

    # 5. West Wall Acoustic Walnut Slats & Recessed Alcoves (rich AO detail)
    for i in range(18):
        y_pos = -7.6 + i * 0.28
        add_box(f"Acoustic_Slat_S_{i:02d}", (0.12, 0.12, 5.6), (-7.92, y_pos, 3.0), mats["wood"], col, bevel=0.008)
    for i in range(18):
        y_pos = 2.8 + i * 0.28
        add_box(f"Acoustic_Slat_N_{i:02d}", (0.12, 0.12, 5.6), (-7.92, y_pos, 3.0), mats["wood"], col, bevel=0.008)

    # Stepped architectural gallery bench (Walnut + Dark Titanium legs)
    add_box("Bench_Seat_W", (0.75, 3.8, 0.10), (-6.4, 0.0, 0.48), mats["wood"], col, bevel=0.015)
    add_box("Bench_Leg_W1", (0.65, 0.12, 0.44), (-6.4, -1.4, 0.22), mats["dark_metal"], col, bevel=0.01)
    add_box("Bench_Leg_W2", (0.65, 0.12, 0.44), (-6.4, 1.4, 0.22), mats["dark_metal"], col, bevel=0.01)

    # 6. North Focal Wall — Stepped Architectural Relief & Curved Mirror Niche
    add_box("North_Stage_Step1", (9.0, 4.4, 0.20), (0, 8.8, 0.10), mats["dark_marble"], col, bevel=0.015)
    add_box("North_Stage_Step2", (6.8, 3.2, 0.20), (0, 9.2, 0.30), mats["marble"], col, bevel=0.015)


def build_hero_opaque_and_metals(mats, col):
    # 1. Central Stepped Pedestals (4 hero islands along the gallery)
    pedestals = [
        ("Pedestal_Center_Prism", (0.0, 0.0), 1.45, 0.95),
        ("Pedestal_Left_Chrome",  (-2.8, -3.2), 1.05, 1.05),
        ("Pedestal_Right_Gold",   (2.8, -3.2), 1.05, 1.05),
        ("Pedestal_Left_Glass",   (-2.8, 3.2), 1.05, 1.05),
        ("Pedestal_Right_Vitrine",(2.8, 3.2), 1.15, 0.95),
        ("Pedestal_North_Hero",   (0.0, 8.6), 1.60, 0.85),
    ]
    for name, (px, py), w, h in pedestals:
        z_off = 0.40 if "North" in name else 0.0
        add_box(f"{name}_Plinth", (w + 0.22, w + 0.22, 0.10), (px, py, z_off + 0.05), mats["dark_metal"], col, bevel=0.01)
        add_box(f"{name}_Body", (w, w, h), (px, py, z_off + 0.10 + h * 0.5), mats["dark_marble"], col, bevel=0.015)
        add_box(f"{name}_Top", (w + 0.06, w + 0.06, 0.05), (px, py, z_off + 0.10 + h + 0.025), mats["marble"], col, bevel=0.008)

    # 2. Mirror Chrome Calibration Sphere (Left-Front Pedestal) — Cube Map & RT Reflection Benchmark
    add_sphere("Sculpture_Chrome_Sphere", 0.44, (-2.8, -3.2, 1.20 + 0.44), mats["chrome"], col)
    add_torus("Sculpture_Chrome_BaseRing", 0.36, 0.035, (-2.8, -3.2, 1.23), mats["dark_metal"], col)

    # 3. Brushed Gold Torus Knot (Right-Front Pedestal) — Complex Self-Reflections & Anisotropic Look
    add_torus_knot("Sculpture_Gold_TorusKnot", (2.8, -3.2, 1.20 + 0.34), mats["gold"], col)
    add_torus("Sculpture_Gold_BaseRing", 0.36, 0.035, (2.8, -3.2, 1.23), mats["dark_metal"], col)

    # 4. North Stage Hero: Concave Chrome Mirror Backdrop + Copper/Plaster Nested Sculptures
    # Concave mirror highlights the difference between cubemap reflection and true ray-traced reflection!
    add_curved_mirror(
        "Hero_Concave_ChromeMirror", radius=2.6, arc_deg=72.0, height=3.4, thickness=0.12,
        loc=(0.0, 8.0, 0.40), mat=mats["chrome"], col=col, rot=(0, 0, math.radians(90))
    )
    add_torus("Hero_Copper_Halo", 0.62, 0.09, (0.0, 8.6, 1.40 + 0.72), mats["copper"], col, rot=(math.radians(78), 0, math.radians(20)))
    add_sphere("Hero_Plaster_Orb", 0.32, (0.0, 8.6, 1.40 + 0.72), mats["plaster"], col)

    # 5. Matte Ceramic / Plaster Sculptures (AO & Diffuse GI Color-Bleed Benchmarks)
    vase_profile = [
        (0.16, 0.00), (0.24, 0.14), (0.28, 0.34), (0.20, 0.56),
        (0.11, 0.72), (0.14, 0.84), (0.12, 0.88),
    ]
    add_lathe_vessel("Sculpture_Terracotta_Vase", vase_profile, (-6.2, -5.2, 0.0), mats["terracotta"], col, wall_thickness=0.0)
    add_box("AO_Test_StackedBlock_1", (0.85, 0.85, 0.45), (-6.2, 5.2, 0.225), mats["plaster"], col, bevel=0.015)
    add_box("AO_Test_StackedBlock_2", (0.62, 0.62, 0.45), (-6.12, 5.28, 0.675), mats["plaster"], col, rot=(0, 0, math.radians(18)), bevel=0.015)
    add_box("AO_Test_StackedBlock_3", (0.42, 0.42, 0.42), (-6.24, 5.16, 1.11), mats["terracotta"], col, rot=(0, 0, math.radians(-25)), bevel=0.015)

    # 6. Gold Relic inside the Right-Back Glass Vitrine (tests glass -> opaque metal -> glass)
    add_prism("Vitrine_Gold_OctaPrism", 0.22, 0.58, 6, (2.8, 3.2, 1.10 + 0.29), mats["gold"], col, rot=(0, 0, math.radians(15)), bevel=0.015)


def build_half_transparent(mats, col):
    # 1. Grand Stained-Glass Feature Windows along East Sunlight Bays (snug between piers & mullions)
    for idx, (y_center, bay_w) in enumerate(((-5.6, 4.9), (0.0, 5.6), (5.6, 4.9))):
        add_box(
            f"StainedGlass_EastBay_{idx}", (0.04, bay_w, 5.1), (8.05, y_center, 3.35),
            mats["stained_glass"], col, bevel=0.0, face_uv=True
        )

    # 2. Freestanding Modern Stained-Glass Gallery Partition Screen (angled toward camera & sunlight)
    screen_loc = (4.2, 0.4, 1.90)
    screen_rot = (0, 0, math.radians(-62))
    add_box("StainedGlass_Partition_Pane", (0.05, 3.0, 3.4), screen_loc, mats["stained_glass"], col, rot=screen_rot, bevel=0.0, face_uv=True)
    # Dark titanium perimeter frame around the partition
    frame_m = Euler(screen_rot, 'XYZ').to_matrix()
    for dy in (-1.52, 1.52):
        p = Vector(screen_loc) + frame_m @ Vector((0, dy, 0))
        add_box(f"StainedGlass_Frame_V_{dy:+.1f}", (0.09, 0.07, 3.48), p, mats["dark_metal"], col, rot=screen_rot, bevel=0.008)
    for dz in (-1.72, 1.72):
        p = Vector(screen_loc) + frame_m @ Vector((0, 0, dz))
        add_box(f"StainedGlass_Frame_H_{dz:+.1f}", (0.09, 3.12, 0.07), p, mats["dark_metal"], col, rot=screen_rot, bevel=0.008)

    # 3. Overlapping Tinted Glass Baffles (OIT / Alpha-Sort & Multi-Bounce Colored Transmission Test!)
    baffles = [
        ("TintedBaffle_Amber", (-3.8, 0.4, 1.65),  (0, 0, math.radians(18)),  mats["tinted_amber"]),
        ("TintedBaffle_Cyan",  (-4.1, -0.4, 1.55), (0, 0, math.radians(-12)), mats["tinted_cyan"]),
        ("TintedBaffle_Rose",  (-3.5, -1.1, 1.45), (0, 0, math.radians(28)),  mats["tinted_rose"]),
    ]
    for name, loc, rot, mat in baffles:
        add_box(name, (0.04, 1.45, 2.6), loc, mat, col, rot=rot, bevel=0.006)
        add_box(f"{name}_Base", (0.28, 1.50, 0.08), (loc[0], loc[1], 0.04), mats["dark_metal"], col, rot=rot, bevel=0.008)

    # 4. Frosted Glass Divider (Rough Refraction / Translucent Blur Test)
    add_box("FrostedGlass_Divider", (2.6, 0.06, 2.5), (4.6, 5.8, 1.30), mats["frosted_glass"], col, bevel=0.008)
    add_box("FrostedGlass_Base", (2.66, 0.24, 0.08), (4.6, 5.8, 0.04), mats["dark_metal"], col, bevel=0.008)


def build_full_transparent(mats, col):
    # 1. Centerpiece Triangular Optical Crystal Prism ("Prism" engine_demo_pbr signature!)
    add_prism(
        "Hero_Crystal_Prism", radius=0.56, height=1.15, sides=3,
        loc=(0.0, 0.0, 1.10 + 0.58), mat=mats["crystal_prism"], col=col,
        rot=(0, 0, math.radians(30)), bevel=0.015
    )

    # 2. Optical Clear Glass Sphere (Left-Back Pedestal) — Classic Snell's Law Refraction Benchmark
    add_sphere("Sculpture_ClearGlass_Sphere", 0.42, (-2.8, 3.2, 1.20 + 0.42), mats["clear_glass"], col)

    # 3. Hollow Clear Glass Hourglass / Vessel (real wall thickness for enter/exit double refraction!)
    hourglass_profile = [
        (0.28, 0.00), (0.30, 0.12), (0.22, 0.34), (0.11, 0.52),
        (0.22, 0.72), (0.31, 0.96), (0.26, 1.12),
    ]
    add_lathe_vessel(
        "Sculpture_HollowGlass_Vessel", hourglass_profile, (0.0, -5.0, 0.02),
        mats["clear_glass"], col, wall_thickness=0.028
    )

    # 4. Clear Glass Display Vitrine (enclosing the Gold OctaPrism + glowing core on Right-Back Pedestal)
    vx, vy, vz_base = 2.8, 3.2, 1.10
    vw, vh, t = 0.96, 1.05, 0.022
    add_box("Vitrine_Glass_Front", (vw, t, vh), (vx, vy - vw * 0.5, vz_base + vh * 0.5), mats["clear_glass"], col, bevel=0.003)
    add_box("Vitrine_Glass_Back",  (vw, t, vh), (vx, vy + vw * 0.5, vz_base + vh * 0.5), mats["clear_glass"], col, bevel=0.003)
    add_box("Vitrine_Glass_Left",  (t, vw, vh), (vx - vw * 0.5, vy, vz_base + vh * 0.5), mats["clear_glass"], col, bevel=0.003)
    add_box("Vitrine_Glass_Right", (t, vw, vh), (vx + vw * 0.5, vy, vz_base + vh * 0.5), mats["clear_glass"], col, bevel=0.003)
    add_box("Vitrine_Glass_Top",   (vw, vw, t), (vx, vy, vz_base + vh), mats["clear_glass"], col, bevel=0.003)

    # 5. Clear Glass Gallery Balustrade Panels flanking the North Stage
    for side, x_pos in (("W", -3.4), ("E", 3.4)):
        add_box(f"ClearGlass_Balustrade_{side}", (2.2, 0.035, 1.05), (x_pos, 6.7, 0.56), mats["clear_glass"], col, bevel=0.004)
        add_box(f"Balustrade_Shoe_{side}", (2.26, 0.14, 0.08), (x_pos, 6.7, 0.04), mats["dark_metal"], col, bevel=0.006)


def build_emissive_bloom(mats, col):
    # 1. Floating Halo Chandelier Rings (HDR Warm White + Cyan accent -> strong bloom & floor reflections)
    add_torus("Bloom_Halo_Ring_Outer", 2.35, 0.055, (0.0, 0.0, 5.15), mats["emit_warm"], col)
    add_torus("Bloom_Halo_Ring_Inner", 1.35, 0.045, (0.0, 0.0, 4.85), mats["emit_cyan"], col)

    # 2. Recessed Floor Edge Neon Strips (Cyan West, Magenta East — great for cubemap & RT color bounce!)
    add_box("Bloom_FloorStrip_Cyan",    (0.06, 15.6, 0.025), (-2.18, 0.0, 0.012), mats["emit_cyan"], col, bevel=0.004)
    add_box("Bloom_FloorStrip_Magenta", (0.06, 15.6, 0.025), (2.18, 0.0, 0.012),  mats["emit_magenta"], col, bevel=0.004)

    # 3. Pedestal Underglow Strips (subtle contact bloom)
    add_box("Bloom_CenterPedestal_Glow", (1.50, 1.50, 0.03), (0.0, 0.0, 0.105), mats["emit_warm"], col, bevel=0.005)

    # 4. Glowing Energy Core inside the Glass Vitrine (tests Bloom seen *through* transparent glass!)
    add_sphere("Bloom_Vitrine_EnergyCore", 0.13, (2.8, 3.2, 1.10 + 0.78), mats["emit_amber"], col)

    # 5. Architectural Vertical Light Totems flanking the North Stage
    for side, x_pos, mat in (("W", -4.4, mats["emit_cyan"]), ("E", 4.4, mats["emit_magenta"])):
        add_box(f"Bloom_Totem_Frame_{side}", (0.24, 0.24, 4.2), (x_pos, 9.6, 2.1), mats["dark_metal"], col, bevel=0.015)
        add_box(f"Bloom_Totem_Strip_{side}", (0.08, 0.06, 3.8), (x_pos, 9.46, 2.1), mat, col, bevel=0.005)


def build_lighting_and_camera(col):
    # 1. Primary Sun Light (angled from East-South-Up so it shines through both Skylight Louvers & Stained Glass!)
    sun_data = bpy.data.lights.new(name="Light_Sun_Key", type='SUN')
    sun_data.energy = 4.5
    sun_data.color = (1.0, 0.95, 0.86)
    sun_data.angle = math.radians(1.5)
    sun_obj = bpy.data.objects.new("Light_Sun_Key", sun_data)
    sun_obj.location = (10.0, -6.0, 10.0)
    sun_dir = Vector((-0.65, 0.28, -0.70)).normalized()
    sun_obj.rotation_euler = sun_dir.to_track_quat('-Z', 'Y').to_euler()
    link_object(sun_obj, col)

    # 2. Punctual Point Lights (exported via KHR_lights_punctual for D3D12 direct lighting!)
    point_specs = [
        ("Light_Point_CenterHalo", (0.0, 0.0, 4.6),   320.0, (1.0, 0.94, 0.86), 0.35),
        ("Light_Point_NorthStage", (0.0, 7.2, 4.4),   260.0, (0.95, 0.97, 1.0), 0.30),
        ("Light_Point_CyanAccent", (-3.8, -0.5, 2.8), 110.0, (0.35, 0.88, 1.0), 0.25),
        ("Light_Point_PinkAccent", (3.8, 3.5, 2.8),   110.0, (1.0, 0.45, 0.72), 0.25),
    ]
    for name, loc, energy, color, radius in point_specs:
        ld = bpy.data.lights.new(name=name, type='POINT')
        ld.energy = energy
        ld.color = color
        ld.shadow_soft_size = radius
        lo = bpy.data.objects.new(name, ld)
        lo.location = Vector(loc)
        link_object(lo, col)

    # 3. Hero Gallery Camera (looking down the central axis past all opaque, glass, metal, and bloom features)
    cam_data = bpy.data.cameras.new(name="Camera_Hero")
    cam_data.lens = 28.0
    cam_data.clip_start = 0.05
    cam_data.clip_end = 150.0
    cam_obj = bpy.data.objects.new("Camera_Hero", cam_data)
    cam_obj.location = Vector((0.0, -9.6, 2.15))
    direction = Vector((0.0, 2.0, 1.75)) - cam_obj.location
    cam_obj.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
    link_object(cam_obj, col)
    bpy.context.scene.camera = cam_obj


# ==============================================================================
# Export (.blend + .glb / optional .gltf)
# ==============================================================================

def export_scene():
    os.makedirs(OUT_DIR, exist_ok=True)
    blend_path = os.path.join(OUT_DIR, f"{SCENE_NAME}.blend")
    glb_path = os.path.join(OUT_DIR, f"{SCENE_NAME}.glb")

    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    print(f"[Prism] Saved Blender file: {blend_path}")

    # Query supported exporter kwargs dynamically so this works cleanly across all Blender 5.x releases
    valid_props = set(bpy.ops.export_scene.gltf.get_rna_type().properties.keys())

    def _run_gltf(filepath, fmt):
        desired = {
            "filepath": filepath,
            "export_format": fmt,
            "export_yup": True,
            "export_apply": True,
            "export_texcoords": True,
            "export_normals": True,
            "export_tangents": True,
            "export_materials": 'EXPORT',
            "export_cameras": True,
            "export_lights": True,
        }
        kwargs = {k: v for k, v in desired.items() if k in valid_props}
        bpy.ops.export_scene.gltf(**kwargs)
        print(f"[Prism] Exported glTF ({fmt}): {filepath}")

    _run_gltf(glb_path, 'GLB')
    if EXPORT_SEPARATE_GLTF:
        gltf_path = os.path.join(OUT_DIR, f"{SCENE_NAME}.gltf")
        _run_gltf(gltf_path, 'GLTF_SEPARATE')

    if RENDER_PREVIEW:
        scene = bpy.context.scene
        scene.render.engine = 'CYCLES'
        scene.cycles.device = 'CPU'
        scene.cycles.samples = 32
        scene.cycles.use_denoising = True
        scene.render.resolution_x = 960
        scene.render.resolution_y = 540
        scene.render.image_settings.file_format = 'PNG'
        preview_path = os.path.join(OUT_DIR, f"{SCENE_NAME}_preview.png")
        scene.render.filepath = preview_path
        bpy.ops.render.render(write_still=True)
        print(f"[Prism] Rendered preview: {preview_path}")


# ==============================================================================
# Main Entry
# ==============================================================================

def main():
    reset_scene()
    textures = generate_textures()
    mats = create_materials(textures)

    col_arch = make_collection("01_Architecture_Opaque")
    col_hero = make_collection("02_Hero_Opaque_And_Metals")
    col_half = make_collection("03_HalfTransparent_StainedGlass")
    col_full = make_collection("04_FullTransparent_ClearGlass")
    col_emit = make_collection("05_Emissive_Bloom")
    col_lgt  = make_collection("06_Lighting_And_Camera")

    build_architecture(mats, col_arch)
    build_hero_opaque_and_metals(mats, col_hero)
    build_half_transparent(mats, col_half)
    build_full_transparent(mats, col_full)
    build_emissive_bloom(mats, col_emit)
    build_lighting_and_camera(col_lgt)

    export_scene()
    print("[Prism] Modern Showcase Hall generation complete.")


if __name__ == "__main__":
    main()
