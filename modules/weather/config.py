def can_build(env, platform):
    # Native only. The wetness term lives in the Forward+ scene shader and the rain and lens shaders are not part of the
    # WebGPU shader tiers, so a web export leaves the module out (webgpu_notes/TASKS.md section 2.88).
    return env["rendering_device"] and platform != "web"


def configure(env):
    pass


def get_doc_classes():
    return [
        "Weather3D",
        "WeatherPreset",
        "VehicleSpray3D",
    ]


def get_doc_path():
    return "doc_classes"
