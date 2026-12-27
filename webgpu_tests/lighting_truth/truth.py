# Regenerates the path traced pictures in truth/ with Blender Cycles. Needed only when make_scene.py changes the scene:
#   blender -b --factory-startup --python truth.py -- project/scene.json truth full 1024 a_patch,a_away,b_in
#   blender -b --factory-startup --python truth.py -- project/scene.json truth direct 1024 a_patch
# (CYCLES_DEVICE=OPTIX to use the card.) Each picture is rendered at twice the stored size, box filtered down and saved as
# compressed half float: truth/truth_<mode>_<cam>.npz.
# mode: full (all bounces, sun + sky), direct (sun only, 0 bounces), b1 (1 diffuse bounce), b2
import json
import math
import os
import sys
import tempfile

import bpy
import numpy as np
from mathutils import Vector

argv = sys.argv[sys.argv.index("--") + 1 :]
S = json.load(open(argv[0]))
outdir = argv[1]
mode = argv[2]
samples = int(argv[3])
want = argv[4].split(",")
os.makedirs(outdir, exist_ok=True)
scratch = tempfile.mkdtemp()


def conv(v):
    return Vector((v[0], -v[2], v[1]))


bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
mats: dict[tuple[float, ...], bpy.types.Material] = {}


def mat(c):
    k = tuple(c)
    if k in mats:
        return mats[k]
    m = bpy.data.materials.new(f"m{len(mats)}")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    d = nt.nodes.new("ShaderNodeBsdfDiffuse")
    d.inputs["Color"].default_value = (c[0], c[1], c[2], 1.0)
    d.inputs["Roughness"].default_value = 0.0
    o = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(d.outputs[0], o.inputs[0])
    mats[k] = m
    return m


for b in S["boxes"]:
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=conv(b["center"]))
    o = bpy.context.active_object
    o.name = b["name"]
    s = b["size"]
    o.scale = (s[0], s[2], s[1])
    o.rotation_euler = (0, 0, math.radians(b["rot_y"]))
    o.data.materials.append(mat(b["color"]))
for s in S["spheres"]:
    bpy.ops.mesh.primitive_uv_sphere_add(segments=96, ring_count=48, radius=s["radius"], location=conv(s["center"]))
    o = bpy.context.active_object
    o.name = s["name"]
    bpy.ops.object.shade_smooth()
    o.data.materials.append(mat(s["color"]))
# sun
sd = bpy.data.lights.new("sun", "SUN")
sd.energy = math.pi * S["sun"]["energy"]
sd.color = S["sun"]["color"]
sd.angle = math.radians(0.1)
so = bpy.data.objects.new("sun", sd)
sc.collection.objects.link(so)
to_light = conv(S["sun"]["dir_to_light"]).normalized()
so.rotation_euler = to_light.to_track_quat(
    "Z", "Y"
).to_euler()  # the lamp shines along its -Z, so +Z points at the light
# world
w = bpy.data.worlds.new("w")
w.use_nodes = True
sc.world = w
bg = w.node_tree.nodes["Background"]
c = S["sky"]["color"]
bg.inputs[0].default_value = (c[0], c[1], c[2], 1.0)
bg.inputs[1].default_value = S["sky"]["energy"]
# camera
cd = bpy.data.cameras.new("cam")
cd.sensor_fit = "VERTICAL"
cd.angle_y = math.radians(S["vfov"])
cd.clip_start = 0.05
cd.clip_end = 100
co = bpy.data.objects.new("cam", cd)
sc.collection.objects.link(co)
sc.camera = co
sc.render.engine = "CYCLES"
cy = sc.cycles
dev = os.environ.get("CYCLES_DEVICE", "CPU")
if dev != "CPU":
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = dev
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == dev
    cy.device = "GPU"
cy.samples = samples
cy.use_adaptive_sampling = False
cy.use_denoising = False
cy.sample_clamp_direct = 0
cy.sample_clamp_indirect = 0
cy.caustics_reflective = False
cy.caustics_refractive = False
cy.pixel_filter_type = "BOX"
cy.filter_width = 1.0
nb = {"full": 32, "direct": 0, "b1": 1, "b2": 2, "skydirect": 0}[mode]
cy.max_bounces = nb
cy.diffuse_bounces = nb
cy.glossy_bounces = 0
cy.transmission_bounces = 0
cy.transparent_max_bounces = 0
if mode == "direct":
    bg.inputs[1].default_value = 0.0
if mode == "skydirect":
    sd.energy = 0.0
sc.render.resolution_x, sc.render.resolution_y = S["res"]
sc.render.resolution_percentage = 100
sc.render.image_settings.file_format = "OPEN_EXR"
sc.render.image_settings.color_depth = "32"
sc.render.image_settings.exr_codec = "ZIP"
sc.render.threads_mode = "FIXED"
sc.render.threads = int(os.environ.get("THREADS", "8"))
sc.view_settings.view_transform = "Raw"
for cam in S["cams"]:
    if cam["name"] not in want:
        continue
    eye, at = conv(cam["eye"]), conv(cam["at"])
    co.location = eye
    co.rotation_euler = (at - eye).to_track_quat("-Z", "Y").to_euler()
    exr = os.path.join(scratch, "truth.exr")
    sc.render.filepath = exr
    bpy.ops.render.render(write_still=True)
    im = bpy.data.images.load(exr)
    im.colorspace_settings.name = "Non-Color"
    w, h = im.size
    a = np.empty(w * h * 4, dtype=np.float32)
    im.pixels.foreach_get(a)
    a = a.reshape(h, w, 4)[::-1, :, :3]
    half = a.reshape(h // 2, 2, w // 2, 2, 3).mean((1, 3)).astype(np.float16)
    out = os.path.join(outdir, "truth_{}_{}.npz".format(mode, cam["name"]))
    np.savez_compressed(out, half)
    bpy.data.images.remove(im)
    os.remove(exr)
    print("TRUTH", out)
