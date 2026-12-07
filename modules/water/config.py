def can_build(env, platform):
    return env["rendering_device"]


def configure(env):
    pass


def get_doc_classes():
    return [
        "SandMaterial3D",
        "Buoyancy3D",
        "ShipPropulsion3D",
        "Swimmer3D",
        "WaterSurface3D",
    ]


def get_doc_path():
    return "doc_classes"
