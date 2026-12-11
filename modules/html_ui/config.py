def can_build(env, platform):
    return True


def get_opts(platform):
    from SCons.Variables import BoolVariable

    return [
        BoolVariable(
            "html_ui_fuzz",
            "Instrument the html_ui module and lexbor for libFuzzer and link its driver (tests/fuzz/README.md); needs clang",
            False,
        ),
    ]


def configure(env):
    pass


def get_doc_classes():
    return [
        "HtmlView",
        "HtmlElement",
        "HtmlEvent",
        "HtmlDocument",
        "CssStyleSheet",
        "HtmlUITester",
    ]


def get_doc_path():
    return "doc_classes"
