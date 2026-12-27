def can_build(env, platform):
    # Native and web. The wetness term lives in the Forward+ scene shader and, on the web, is compiled in only for a
    # project that uses the weather (RendererRD::SceneFeatureTextures::WEATHER); the rain, lens drops and spray are
    # ordinary spatial shaders and particles (webgpu_notes/TASKS.md section 2.88).
    return env["rendering_device"]


def configure(env):
    pass


def get_doc_classes():
    return [
        "Weather3D",
        "WeatherExclusion3D",
        "WeatherPreset",
        "VehicleSpray3D",
    ]


def get_doc_path():
    return "doc_classes"
