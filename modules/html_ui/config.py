def can_build(env, platform):
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "HtmlView",
        "HtmlElement",
        "HtmlEvent",
        "HtmlDocument",
        "CssStyleSheet",
    ]


def get_doc_path():
    return "doc_classes"
