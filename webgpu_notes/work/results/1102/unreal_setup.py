# Builds the maps and level sequences of the matched captures from the JSON the Godot side draws. Headless (-nullrhi).
import json
import math
import os
import traceback

import unreal

W = os.environ["W"]
D = W + "/data/"


def log(*a):
    unreal.log("CAP " + " ".join(str(x) for x in a))


AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
MP = unreal.MaterialProperty


def lin(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def L(rgb):
    return unreal.LinearColor(lin(rgb[0]), lin(rgb[1]), lin(rgb[2]), 1)


def V(v):
    return unreal.Vector(v[0] * 100, v[2] * 100, v[1] * 100)  # Godot (x, y up, z) m -> Unreal (x, y, z up) cm


def imp(path, normal=False):
    t = unreal.AssetImportTask()
    t.filename = path
    t.destination_path = "/Game/Tex"
    t.automated = True
    t.replace_existing = True
    t.save = True
    AT.import_asset_tasks([t])
    a = unreal.load_asset("/Game/Tex/" + os.path.basename(path).split(".")[0])
    if normal:
        a.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        a.set_editor_property("srgb", False)
        a.set_editor_property("flip_green_channel", True)
    a.set_editor_property("never_stream", True)
    EAL.save_loaded_asset(a)
    return a


def new_mat(name):
    return AT.create_asset(name, "/Game/Mat", unreal.Material, unreal.MaterialFactoryNew())


def node(m, cls, y, **props):
    n = MEL.create_material_expression(m, cls, -400, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n


def c3(m, col, y):
    return node(m, unreal.MaterialExpressionConstant3Vector, y, constant=col)


def c1(m, v, y):
    return node(m, unreal.MaterialExpressionConstant, y, r=v)


def done(m):
    # A null-RHI commandlet cannot compile materials: the editor compiles them when the map loads.
    try:
        MEL.recompile_material(m)
    except RuntimeError:
        pass
    EAL.save_loaded_asset(m)
    return m


def unlit(name, col):
    m = new_mat(name)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    MEL.connect_material_property(c3(m, col, 0), "", MP.MP_EMISSIVE_COLOR)
    return done(m)


def lit(name, col, rough, metal=0.0, normal=None, tiling=None):
    m = new_mat(name)
    MEL.connect_material_property(c3(m, col, 0), "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(c1(m, rough, 100), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(c1(m, metal, 200), "", MP.MP_METALLIC)
    if normal:
        uv = node(m, unreal.MaterialExpressionTextureCoordinate, 300, u_tiling=tiling[0], v_tiling=tiling[1])
        s = node(
            m,
            unreal.MaterialExpressionTextureSample,
            400,
            texture=normal,
            sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
        )
        MEL.connect_material_expressions(uv, "", s, "UVs")
        MEL.connect_material_property(s, "RGB", MP.MP_NORMAL)
    return done(m)


def leaf_mat(tex):
    m = new_mat("M_leaf")
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property("opacity_mask_clip_value", 0.5)
    s = node(m, unreal.MaterialExpressionTextureSample, 0, texture=tex)
    MEL.connect_material_property(s, "RGB", MP.MP_BASE_COLOR)
    MEL.connect_material_property(s, "A", MP.MP_OPACITY_MASK)
    MEL.connect_material_property(c1(m, 0.45, 200), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(c3(m, L([0.25, 0.4, 0.1]), 300), "", MP.MP_SUBSURFACE_COLOR)
    return done(m)


def sky_mat():
    m = new_mat("M_sky")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)
    top, hor, ground = [lin(x) for x in (0.35, 0.42, 0.55)], lin(0.62), [lin(x) for x in (0.18, 0.16, 0.14)]
    code = (
        "float3 d = -Parameters.CameraVector; float e = d.z;\n"
        "float a = saturate(abs(asin(clamp(e,-1.0,1.0))) / 1.5708);\n"
        f"float3 hor = float3({hor:f},{hor:f},{hor:f});\n"
        + "if (e >= 0) return lerp(hor, float3({:f},{:f},{:f}), saturate(1.0 - pow(1.0 - a, 1.0/0.15)));\n".format(
            *tuple(top)
        )
        + "return lerp(hor, float3({:f},{:f},{:f}), saturate(1.0 - pow(1.0 - a, 1.0/0.02)));".format(*tuple(ground))
    )
    c = node(
        m,
        unreal.MaterialExpressionCustom,
        0,
        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
        code=code,
        inputs=[],
    )
    MEL.connect_material_property(c, "", MP.MP_EMISSIVE_COLOR)
    return done(m)


SHAPE = {
    "cube": "/Engine/BasicShapes/Cube",
    "sphere": "/Engine/BasicShapes/Sphere",
    "cylinder": "/Engine/BasicShapes/Cylinder",
    "plane": "/Engine/BasicShapes/Plane",
}


def spawn(es, mesh, mat, o, movable):
    b = o["basis"]
    size = [math.sqrt(sum(x * x for x in col)) for col in b]
    ax = [unreal.Vector(col[0] / s, col[2] / s, col[1] / s) for col, s in zip(b, size)]
    # Unreal X = Godot x, Unreal Y = Godot z, Unreal Z = Godot y (all swapped into Unreal space).
    rot = unreal.MathLibrary.make_rotation_from_axes(ax[0], ax[2], ax[1])
    a = es.spawn_actor_from_class(unreal.StaticMeshActor, V(o["pos"]), rot)
    c = a.static_mesh_component
    if movable:
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
    c.set_static_mesh(mesh)
    c.set_material(0, mat)
    a.set_actor_scale3d(unreal.Vector(size[0], size[2], size[1]))
    return a


def post(es):
    ppv = es.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0))
    ppv.set_actor_label("ppv")
    ppv.set_editor_property("unbound", True)
    return ppv


def ppv_set(ppv, d):
    s = ppv.get_editor_property("settings")
    for k, v in d.items():
        s.set_editor_property("override_" + k, True)
        s.set_editor_property(k, v)
    ppv.set_editor_property("settings", s)


BASE = {
    "auto_exposure_method": unreal.AutoExposureMethod.AEM_MANUAL,
    "auto_exposure_apply_physical_camera_exposure": False,
    "auto_exposure_bias": 0.0,
    "bloom_intensity": 0.0,
    "vignette_intensity": 0.0,
    "film_grain_intensity": 0.0,
    "scene_fringe_intensity": 0.0,
    "motion_blur_amount": 0.0,
    "ambient_occlusion_intensity": 0.0,
    "local_exposure_highlight_contrast_scale": 1.0,
    "local_exposure_shadow_contrast_scale": 1.0,
}
LINEAR = {"film_slope": 0.88, "tone_curve_amount": 0.0, "expand_gamut": 0.0, "blue_correction": 0.0}


def camera(es, vfov):
    cam = es.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(0, 0, 0))
    cam.set_actor_label("cam")
    cc = cam.get_cine_camera_component()
    fb = cc.get_editor_property("filmback")
    fb.set_editor_property("sensor_width", 24.0 * 16 / 9)
    fb.set_editor_property("sensor_height", 24.0)
    cc.set_editor_property("filmback", fb)
    lens = cc.get_editor_property("lens_settings")
    lens.set_editor_property("min_focal_length", 4.0)
    lens.set_editor_property("max_focal_length", 1000.0)
    lens.set_editor_property("min_f_stop", 1.4)
    lens.set_editor_property("max_f_stop", 22.0)
    lens.set_editor_property("diaphragm_blade_count", 7)
    cc.set_editor_property("lens_settings", lens)
    cc.set_editor_property("current_focal_length", 12.0 / math.tan(math.radians(vfov) / 2))
    cc.set_editor_property("current_aperture", 1.4)
    f = cc.get_editor_property("focus_settings")
    f.set_editor_property("focus_method", unreal.CameraFocusMethod.DISABLE)
    cc.set_editor_property("focus_settings", f)
    return cam


SHOTS = json.load(open(D + "shots.json"))


def sequence(name, cam, shot, groups):
    s = SHOTS[shot]
    N = len(s["cam"])
    seq = AT.create_asset(name, "/Game/Seq", unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
    seq.set_display_rate(unreal.FrameRate(60, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(N)
    interp = (
        unreal.MovieSceneKeyInterpolation.LINEAR
        if shot in ("fan", "pan")
        else unreal.MovieSceneKeyInterpolation.CONSTANT
    )

    def track(actor, frames):
        b = seq.add_possessable(actor)
        sec = b.add_track(unreal.MovieScene3DTransformTrack).add_section()
        sec.set_range(-4, N + 4)
        ch = sec.get_all_channels()
        sc = actor.get_actor_scale3d()
        for i, v in enumerate((sc.x, sc.y, sc.z)):
            ch[6 + i].set_default(v)
        # One key before and after the range, carried on linearly, so the first and last frames move like the others.
        ext = [(-1, [2 * a - b_ for a, b_ in zip(frames[0], frames[min(1, len(frames) - 1)])])] + list(
            enumerate(frames)
        )
        ext += [(N, [2 * a - b_ for a, b_ in zip(frames[-1], frames[max(-2, -len(frames))])])]
        for f, vals in ext:
            for i, v in enumerate(vals):
                ch[i].add_key(unreal.FrameNumber(f), v, 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interp)
        return b

    rows = []
    for x, y, z, pitch, yaw in s["cam"]:
        p = V((x, y, z))
        rows.append([p.x, p.y, p.z, 0.0, pitch, -90.0 - yaw])
    cb = track(cam, rows)
    if "spin" in s and "fan" in groups:
        p = groups["fan"].get_actor_location()
        track(groups["fan"], [[p.x, p.y, p.z, 0.0, a, 0.0] for a in s["spin"]])
    if "pole" in s and "pole" in groups:
        a = groups["pole"]
        r = a.get_actor_rotation()
        track(a, [[V(p).x, V(p).y, V(p).z, r.roll, r.pitch, r.yaw] for p in s["pole"]])
    cs = seq.add_track(unreal.MovieSceneCameraCutTrack).add_section()
    cs.set_range(-4, N + 4)
    cs.set_camera_binding_id(seq.get_binding_id(cb))
    EAL.save_loaded_asset(seq)
    log(
        "sequence",
        name,
        N,
        [
            (
                str(b.get_display_name()),
                [
                    o.get_name()
                    for o in unreal.LevelSequenceEditorBlueprintLibrary.get_bound_objects(seq.get_binding_id(b))
                ]
                if False
                else b.get_possessed_object_class().get_name(),
            )
            for b in seq.get_bindings()
        ],
        "first key",
        [
            c.get_keys()[1].get_value()
            for c in seq.get_bindings()[0].get_tracks()[0].get_sections()[0].get_all_channels()[:6]
        ],
    )


def build(name, data, vfov, mats, fan_centre=None):
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    es = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    meshes = {k: unreal.load_asset(v) for k, v in SHAPE.items()}
    groups = {}
    hub = None
    if fan_centre:
        hub = es.spawn_actor_from_class(unreal.StaticMeshActor, V(fan_centre))
        hub.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        hub.set_actor_label("hub")
        groups["fan"] = hub
    for o in data["objects"]:
        g = o.get("group", "")
        a = spawn(es, meshes[o["mesh"]], mats[o["mat"]], o, bool(g))
        if g == "fan":
            a.attach_to_actor(
                hub,
                "",
                unreal.AttachmentRule.KEEP_WORLD,
                unreal.AttachmentRule.KEEP_WORLD,
                unreal.AttachmentRule.KEEP_WORLD,
                False,
            )
        elif g:
            a.set_actor_label(g)
            groups[g] = a
    ppv = post(es)
    cam = camera(es, vfov)
    return world, es, ppv, cam, groups


def found():
    es = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    by = {a.get_actor_label(): a for a in es.get_all_level_actors()}
    groups = {}
    if "hub" in by:
        groups["fan"] = by["hub"]
    if "pole" in by:
        groups["pole"] = by["pole"]
    return by["cam"], groups


def main():
    # ---- the thin-detail scene
    data = json.load(open(D + "torture.json"))
    leaf = imp(D + "leaf.png")
    bump = imp(D + "bump_n.png", True)
    mats = {
        "ground": lit("M_ground", L([0.3, 0.28, 0.25]), 0.9),
        "wire": lit("M_wire", L([0.05] * 3), 0.4),
        "bar": lit("M_bar", L([0.75, 0.75, 0.72]), 0.35, 1.0),
        "metal": lit("M_metal", L([0.9, 0.75, 0.5]), 0.14, 1.0, bump, (7, 7)),
        "metal2": lit("M_metal2", L([0.6, 0.62, 0.66]), 0.14, 1.0, bump, (10, 90)),
        "pole": lit("M_pole", L([0.8, 0.15, 0.1]), 1.0),
        "leaf": leaf_mat(leaf),
    }
    world, es, ppv, cam, groups = build("Torture", data, 40.0, mats)
    # 0.8 stops up: brings the frame's brightness near Godot's, so flicker in 8-bit levels means the same.
    s = dict(BASE)
    s["auto_exposure_bias"] = 0.8
    ppv_set(ppv, s)
    sky = es.spawn_actor_from_class(unreal.StaticMeshActor, V((20, 1, 0)))
    c = sky.static_mesh_component
    c.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Sphere"))
    c.set_material(0, sky_mat())
    sky.set_actor_scale3d(unreal.Vector(4000, 4000, 4000))
    sky.set_actor_label("skydome")
    c.set_editor_property("cast_shadow", False)
    p, y = math.radians(-38), math.radians(35)
    d = (-math.sin(y) * math.cos(p), math.sin(p), -math.cos(y) * math.cos(p))
    sun = es.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0, 0, 500),
        unreal.MathLibrary.make_rot_from_x(unreal.Vector(d[0], d[2], d[1])),
    )
    sc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    sc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    sc.set_intensity(math.pi * 2.5)
    sc.set_light_color(L([1.0, 0.96, 0.9]), True)
    sc.set_editor_property("atmosphere_sun_light", False)
    sc.set_editor_property("light_source_angle", 0.0)
    pl = es.spawn_actor_from_class(unreal.PointLight, V((18, 2, 4)))
    pc = pl.get_component_by_class(unreal.PointLightComponent)
    pc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    pc.set_editor_property("use_inverse_squared_falloff", False)
    pc.set_editor_property("light_falloff_exponent", 1.0)
    pc.set_attenuation_radius(600.0)
    pc.set_intensity(math.pi * 0.25)
    pc.set_light_color(L([0.8, 0.88, 1.0]), True)
    pc.set_editor_property("cast_shadows", False)
    sl = es.spawn_actor_from_class(unreal.SkyLight, V((20, 6, 0)))
    sl.set_actor_label("skylight")
    k = sl.get_component_by_class(unreal.SkyLightComponent)
    k.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    k.set_editor_property("lower_hemisphere_is_black", False)
    k.set_intensity(0.7)
    # A sky light capturing the dome came out black in the movie render (nothing recaptures it): a cubemap of the same gradient.
    k.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    k.set_cubemap(imp(D + "sky.hdr"))
    # The map is saved first: a binding made in an unsaved map points at its temporary name and drives nothing.
    log("save", unreal.EditorLoadingAndSavingUtils.save_map(world, "/Game/Torture"))
    world = unreal.EditorLoadingAndSavingUtils.load_map("/Game/Torture")
    cam, groups = found()
    sequence("Seq_aa", cam, "aa", groups)
    sequence("Seq_aaref", cam, "aaref", groups)
    # ---- depth of field and motion blur: unlit, linear tone curve
    for name, shots, vfov in (
        ("Dof", ["dof"], 2 * math.degrees(math.atan(12 / 50))),
        ("Dof4", ["dof"], 2 * math.degrees(math.atan(12 / 50))),
        ("Mb", ["fan", "pan"], 2 * math.degrees(math.atan(12 / 50))),
    ):
        data = json.load(open(D + name.rstrip("4").lower() + ".json"))
        mats = {k: unlit(f"M_{name}_{k}", unreal.LinearColor(v[0], v[1], v[2], 1)) for k, v in data["mats"].items()}
        world, es, ppv, cam, groups = build(name, data, vfov, mats, SHOTS["fan_centre"] if name == "Mb" else None)
        s = dict(BASE)
        s.update(LINEAR)
        if name == "Mb":
            s.update({"motion_blur_amount": 1.0, "motion_blur_max": 5.0, "motion_blur_target_fps": 0})
        ppv_set(ppv, s)
        if name.startswith("Dof"):
            cc = cam.get_cine_camera_component()
            cc.set_editor_property("current_aperture", 4.0 if name == "Dof4" else 1.4)
            f = cc.get_editor_property("focus_settings")
            f.set_editor_property("focus_method", unreal.CameraFocusMethod.MANUAL)
            f.set_editor_property("manual_focus_distance", 200.0)
            cc.set_editor_property("focus_settings", f)
        log("save", unreal.EditorLoadingAndSavingUtils.save_map(world, "/Game/" + name))
        world = unreal.EditorLoadingAndSavingUtils.load_map("/Game/" + name)
        cam, groups = found()
        for sh in shots:
            sequence("Seq_" + sh + ("4" if name == "Dof4" else ""), cam, sh, groups)
    log("done")


try:
    main()
except Exception:
    log("ERR", traceback.format_exc())
