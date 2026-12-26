# Framework CSS for the parity fixtures (`fw_*`)

Built CSS of four CSS frameworks, vendored so the compatibility suite (task 660) runs without a network. Every framework here is
MIT licensed; its licence file sits beside its CSS (`LICENSE-*.txt`). The CSS is data: nothing in this folder is run.

| Set | Files | Version | Made by |
|---|---|---|---|
| Tailwind CSS | `tailwind.css` | 4.3.5 | `@tailwindcss/cli` over the classes the `fw_tailwind_*` fixtures use |
| Tailwind CSS, wide | `tailwind-wide.css` | 4.3.5 | the same CLI, with `@source inline(...)` asking for a wide spread of utilities and variants (about 1400 rules) (colours, grid, transforms, filters, masks, `hover:`, `md:`, `has-*`, `@container` ...) |
| Open Props | `open-props.css`, `open-props-normalize.css`, `open-props-buttons.css` | 1.7.23 | copied from the `open-props` package (`open-props.min.css`, `normalize.min.css`, `buttons.min.css`) |
| Open Props, components | `open-props-components.css` | none | written for this suite: the page CSS an Open Props site writes, reading the props (not part of Open Props) |
| Pico CSS | `pico.css` | 2.1.1 | copied from the `@picocss/pico` package (`css/pico.css`, the blue theme) |
| daisyUI | `daisyui.css` | 5.8.3 | `@tailwindcss/cli` with `@plugin "daisyui"`, over the classes the `fw_daisyui_*` fixtures use (so it holds Tailwind's preflight, theme and utilities too) |
| daisyUI, full | `daisyui-full.css`, `daisyui-themes.css` | 5.8.3 | copied from the `daisyui` package (`daisyui.css`, every component, and `themes.css`) |

## How they were built

In a scratch folder, with the packages installed by `npm i --ignore-scripts tailwindcss @tailwindcss/cli daisyui open-props @picocss/pico`
(one folder each; the CSS they ship is read, not run):

```
# tw-in.css
@import "tailwindcss" source(none);
@source "<parity>/fixtures/fw_tailwind_*.html";
# daisy-in.css
@import "tailwindcss" source(none);
@plugin "daisyui";
@source "<parity>/fixtures/fw_daisyui_*.html";

tailwindcss -i tw-in.css -o fixtures/frameworks/tailwind.css
tailwindcss -i daisy-in.css -o fixtures/frameworks/daisyui.css
```

`tailwind-wide.css` came from an input of `@import "tailwindcss" source(none);`, a small `@theme` (a colour, a breakpoint, a keyframe), one
custom `@utility` and `@custom-variant`, and 26 `@source inline("...")` lines naming the classes. Rebuild the fixtures' sets after changing a
`fw_tailwind_*` or `fw_daisyui_*` fixture's classes, then refresh its Chrome reference (`node chrome_dump.mjs <name>`).

## What uses them

- `../fw_*.html`: the components (button, card, form, navbar, alert, grid) of each framework, compared with Chrome by `run.sh`
  like every other parity fixture. Each links its CSS with `<link rel="stylesheet" href="frameworks/...">`; the font is forced to the parity
  face (`font-family: Parity !important` on every element) because the frameworks name system fonts, which differ between machines.
- `../../frameworks_report.gd` and `../../frameworks_report.mjs`: load every set above into a view and list everything the engine drops,
  grouped and counted (`tests/parity/README.md`, "Framework compatibility").
