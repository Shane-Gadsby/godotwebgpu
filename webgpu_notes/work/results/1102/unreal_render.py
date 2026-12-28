# Renders the jobs named in JOBS through the Movie Render Queue, then quits.
import os
import traceback

import unreal

W = os.environ["W"]
OUT = W + "/out/unreal/"


def log(*a):
    unreal.log("CAP " + " ".join(str(x) for x in a))


NONE, FXAA, TAA, TSR = 0, 1, 2, 4


def aa(method, pct=100, extra=()):
    return {
        "cvars": [("r.AntiAliasingMethod", method), ("r.ScreenPercentage", pct), ("r.MotionBlurQuality", 0)]
        + list(extra),
        "spatial": 1,
        "temporal": 1,
        "none": False,
    }


def ref(spatial=32, temporal=1):
    return {
        "cvars": [("r.ScreenPercentage", 100), ("r.MotionBlurQuality", 0)],
        "spatial": spatial,
        "temporal": temporal,
        "none": True,
    }


def mb():
    return {
        "cvars": [("r.AntiAliasingMethod", TSR), ("r.ScreenPercentage", 100), ("r.MotionBlurQuality", 4)],
        "spatial": 1,
        "temporal": 1,
        "none": False,
    }


JOBS = {
    "aa_ref": ("Torture", "Seq_aaref", ref()),
    "aa_tsr100": ("Torture", "Seq_aa", aa(TSR)),
    "aa_tsr73": ("Torture", "Seq_aa", aa(TSR, 73)),
    "aa_taa": ("Torture", "Seq_aa", aa(TAA)),
    "aa_fxaa": ("Torture", "Seq_aa", aa(FXAA)),
    "aa_none": ("Torture", "Seq_aa", aa(NONE)),
    "dof14": ("Dof", "Seq_dof", aa(TSR)),
    "dof4": ("Dof4", "Seq_dof4", aa(TSR)),
    "fan_rt": ("Mb", "Seq_fan", mb()),
    "pan_rt": ("Mb", "Seq_pan", mb()),
    "fan_ref": ("Mb", "Seq_fan", ref(1, 32)),
    "pan_ref": ("Mb", "Seq_pan", ref(1, 32)),
}
COMMON = [("r.TextureStreaming", 0), ("r.AmbientOcclusionLevels", 0), ("r.Tonemapper.Sharpen", 0)]


def make(q, name):
    mp, sq, d = JOBS[name]
    job = q.allocate_new_job(unreal.MoviePipelineExecutorJob)
    job.job_name = name
    job.map = unreal.SoftObjectPath(f"/Game/{mp}.{mp}")
    job.sequence = unreal.SoftObjectPath(f"/Game/Seq/{sq}.{sq}")
    cfg = job.get_configuration()
    cfg.find_or_add_setting_by_class(unreal.MoviePipelineDeferredPassBase)
    cfg.find_or_add_setting_by_class(unreal.MoviePipelineImageSequenceOutput_PNG)
    o = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    o.set_editor_property("output_directory", unreal.DirectoryPath(OUT + name))
    o.set_editor_property("output_resolution", unreal.IntPoint(1920, 1080))
    o.set_editor_property("file_name_format", "f.{frame_number}")
    o.set_editor_property("override_existing_output", True)
    a = cfg.find_or_add_setting_by_class(unreal.MoviePipelineAntiAliasingSetting)
    a.set_editor_property("spatial_sample_count", d["spatial"])
    a.set_editor_property("temporal_sample_count", d["temporal"])
    a.set_editor_property("override_anti_aliasing", d["none"])
    if d["none"]:
        a.set_editor_property("anti_aliasing_method", unreal.AntiAliasingMethod.AAM_NONE)
    a.set_editor_property("engine_warm_up_count", 32)
    a.set_editor_property("render_warm_up_count", 32)
    c = cfg.find_or_add_setting_by_class(unreal.MoviePipelineConsoleVariableSetting)
    for k, v in COMMON + d["cvars"]:
        c.add_or_update_console_variable(k, float(v))


state = {"wait": 90, "exec": None, "done": False, "h": None}


def finished(executor, success):
    log("finished", success)
    state["done"] = True


def tick(dt):
    try:
        if state["wait"] > 0:
            state["wait"] -= 1
            return
        if state["done"]:
            unreal.unregister_slate_post_tick_callback(state["h"])
            unreal.SystemLibrary.quit_editor()
            return
        if state["exec"] is None:
            sub = unreal.get_editor_subsystem(unreal.MoviePipelineQueueSubsystem)
            q = sub.get_queue()
            for j in list(q.get_jobs()):
                q.delete_job(j)
            for n in os.environ["JOBS"].split(","):
                make(q, n)
            state["exec"] = sub.render_queue_with_executor(unreal.MoviePipelinePIEExecutor)
            state["exec"].on_executor_finished_delegate.add_callable_unique(finished)
            log("started", os.environ["JOBS"])
    except Exception:
        log("ERR", traceback.format_exc())
        unreal.unregister_slate_post_tick_callback(state["h"])
        unreal.SystemLibrary.quit_editor()


state["h"] = unreal.register_slate_post_tick_callback(tick)
