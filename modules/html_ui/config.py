def can_build(env, platform):
    # <lottie> calls modules/svg's LottieRenderer and dotLottie reads zip archives: list them so their libraries link after
    # this one, which a single-pass linker (GNU ld for the Switch, mingw) needs.
    env.module_add_dependencies("html_ui", ["svg", "zip"], True)
    return True


def get_opts(platform):
    from SCons.Variables import BoolVariable

    return [
        BoolVariable(
            "html_ui_fuzz",
            "Instrument the html_ui module and lexbor for libFuzzer and link its driver (tests/fuzz/README.md); needs clang",
            False,
        ),
        BoolVariable(
            "html_ui_input_glyphs",
            "Bundle the vector button and key glyphs <godot-input> draws (Kenney's Input Prompts, CC0; 24 KB gzipped on the web). "
            'Off, a prompt is text ("Enter", "Cross") unless the project supplies its own glyph set',
            True,
        ),
        BoolVariable(
            "html_ui_size_opt",
            "Compile html_ui for size (-Oz instead of the web template's -Os) in the web release template: about 0.9 MB less WebAssembly code and a "
            "first update that compiles less. No effect on any other build",
            True,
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
        "CssStyleSheet",
        "HtmlAnimation",
        "HtmlComponent",
        "HtmlCss",
        "HtmlDataTransfer",
        "HtmlDocument",
        "HtmlElement",
        "HtmlEvent",
        "HtmlGlyphFx",
        "HtmlInputGlyphs",
        "HtmlPointer3D",
        "HtmlScreenStack",
        "HtmlSoundTheme",
        "HtmlTextEffect",
        "HtmlUITester",
        "HtmlView",
        "HtmlView3D",
        "HtmlViewTransition",
        "LottieTexture",
        "StyleBoxCss",
        "EditorHtmlLanguage",
        "HtmlBreadcrumbBar",
        "HtmlBreadcrumbs",
        "HtmlCodeColors",
        "HtmlCodeEditor",
        "HtmlCodeHighlighter",
        "HtmlCodeHover",
        "HtmlCodeNavigation",
        "HtmlCodeProblems",
        "HtmlGoToDialog",
        "HtmlOutlineProvider",
        "HtmlRenameDialog",
        "HtmlUsagesPanel",
        "ThemeVariantPreview",
    ]


def get_doc_path():
    return "doc_classes"
