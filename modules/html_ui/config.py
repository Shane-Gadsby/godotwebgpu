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
        BoolVariable(
            "html_ui_tester",
            "Build HtmlUITester, the class that drives a view the way a player does for a game's own tests. Off in an export template, a "
            "script that names HtmlUITester fails to parse (editor builds ignore this)",
            True,
        ),
        BoolVariable(
            "html_ui_3d",
            "Build HtmlView3D and HtmlPointer3D, a page on a quad in the 3D world. Off in an export template, a scene that holds one "
            "loads it as a missing node (a game with no world panels needs neither; editor builds ignore this)",
            True,
        ),
        BoolVariable(
            "html_ui_video_controls",
            "Build the control bar of <video controls> (Chrome's, drawn from parts). Off, a video with `controls` plays and draws its picture "
            "with no bar, and the view says so once in the console (editor builds ignore this)",
            True,
        ),
        BoolVariable(
            "html_ui_hyphenation",
            "Bundle the built-in English hyphenation patterns that `hyphens: auto` uses (about 0.1 MB of data). Off, `hyphens: auto` "
            "breaks no word unless the project registers patterns for the page's language, and the view says so once (editor builds "
            "ignore this)",
            True,
        ),
        BoolVariable(
            "html_ui_device_devtools",
            "Build the game's half of Chrome DevTools into the debug export template (template_debug only, never a release template): a debug "
            "export made with the export option html_ui/devtools/enable lets the editor of the project open DevTools on its pages from a desktop "
            "and write the HTML and CSS files from what is changed there. Off, a debug template has none of it (the editor build always does)",
            True,
        ),
        BoolVariable(
            "html_ui_release_devtools",
            "Build the game's half of Chrome DevTools into the release export template (template_release, with modules/websocket): a release "
            "export made with the export option html_ui/devtools/enable_in_release connects out to the editor of the project over one WebSocket "
            "(a release template has no remote debugger) and lets it open DevTools on its pages. Off by default in every export: with the option off "
            "the game reads nothing but one lookup of a file in its pack and opens no socket. Off here, a release template has none of the code "
            "(the web template is about 430 KB smaller, 150 KB gzipped)",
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
        "HtmlDrawContext",
        "HtmlElement",
        "HtmlEvent",
        "HtmlGlyphFx",
        "HtmlInputGlyphs",
        "HtmlMod",
        "HtmlModel",
        "HtmlMods",
        "HtmlPointer3D",
        "HtmlScreenStack",
        "HtmlSoundTheme",
        "HtmlTextEffect",
        "HtmlUIGallery",
        "HtmlUIRecorder",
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
        "HtmlSceneConverter",
        "HtmlUsagesPanel",
        "ThemeVariantPreview",
    ]


def get_doc_path():
    return "doc_classes"
