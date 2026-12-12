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
        (
            "html_ui_emoji_font",
            "Build a colour emoji face into HtmlView's fallback fonts (about 10 MB, so off by default): yes (Noto Color Emoji, the bitmap build a distribution installs), a path to one, or no. html_ui/text/emoji_font and HtmlView.set_emoji_font() still win",
            "no",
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
