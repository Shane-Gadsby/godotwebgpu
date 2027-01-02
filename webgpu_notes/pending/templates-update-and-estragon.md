# Export templates update themselves; the fork is called Estragon (2 January 2027)

- **Release tags.** The releases of 23 December and 2 January were published as `untagged-...` instead of `main-<sha>`, so no editor saw them
  and **Manage Export Templates** got a 404. The cause is not known. Both tags were put back by hand on 2 January.
  `.github/workflows/release_tag.yml` repairs it from now on (once it is on `main`), and the editor falls back to a commit in the release's name.
- **`ExportTemplateUpdater`**: templates from another build are found by the editor's commit inside the binary (background scan, cached in
  `export_template_builds.cfg`) and replaced from the editor's own release. Editor start, export dialog, `--update-export-templates`.
- **Tested:** 11 `[EngineUpdateLabel]`/`[ExportTemplateUpdater]` cases, the two new ones shown to fail with planted bugs. Live against the 2 January release,
  with a copy of the editor whose commit was replaced: start prompt, **Update**, **Update and Export**, **Cancel**, the command line, and "no release for this
  commit". Not run: macOS, Windows, the **Automatic** setting, offline mode, **Export All**, the empty new version folder (unit test only).
- **Name:** visible names and icons only. `GODOT_VERSION_NAME` goes into generated shader code and to graphics drivers, so it stays.
- **To watch:** `TemplateDownloader` keeps archive offsets in an `int`, which ends at 2 GB. The `.tpz` went from 855 MB to 1,439 MB in one release.
