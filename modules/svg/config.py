def can_build(env, platform):
    env.module_add_dependencies("svg", ["jpg", "webp"], True)
    return True


def get_opts(platform):
    from SCons.Variables import BoolVariable

    return [
        BoolVariable(
            "lottie",
            "Build ThorVG's Lottie loader (animated JSON, no expressions) and the classes on it; `lottie=no` leaves it out of size-sensitive builds",
            True,
        ),
    ]


def configure(env):
    pass
