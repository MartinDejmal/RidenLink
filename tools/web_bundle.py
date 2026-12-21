"""Produce the same self-contained page as web/bundle.cjs."""
def render_web(root):
    def read(name):
        return (root / name).read_text(encoding="utf-8")
    scripts = ["profiles/library.js", "web/profile-bridge.js", "web/profiles.js"]
    return (read("web/index.html")
            .replace("/*@settings-js*/", read("web/settings.js"))
            .replace("/*@profiles-css*/", read("web/profiles.css"))
            .replace("<!--@profiles-html-->", read("web/profiles.html"))
            .replace("/*@profiles-js*/", "\n".join(map(read, scripts))))
