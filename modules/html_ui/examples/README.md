# html_ui examples

Each folder is a Godot project: open it with the fork's editor, or run it with `godot --path modules/html_ui/examples/<name>`.
Every page of every example passes `godot --headless --path <folder> --html-check --size=1280x720 --size=390x844` with no error and no
warning, so they are safe to copy from. The game UI kit (`../kits/game_ui`) is a bigger example and has its own README.

| Folder | What it shows | Look at |
| --- | --- | --- |
| `data_binding` | A screen that only says what it shows: `bind:text`, `bind:class`, `bind:style.width.%`, `bind:for` with `bind:key`, `bind:value` and `bind:checked` (two way), `on:click="select(item.id)"`, and a script that changes data and calls `notify_changed(path)`. | `ui.html`, `game_model.gd`, `main.gd` |
| `inventory_rows` | A list that is a plain Array and Dictionary model: arguments to handlers (`remove_at($index)`), `{{ }}` in text and attributes, `bind:value` on a row, `bind:html` (sanitised). `-- --demo` drives it. | `ui.html`, `main.gd` |
| `context_menu` | Popovers with anchors: a right click, a long press, the Menu key, and the pad's Y all open one `role="menu"` (arrow keys, type-ahead, submenu with `popovertarget`), plus a tooltip that flips when there is no room. | `menu.html`, `backpack.gd`, `theme.css` |
| `drag_drop` | Drag and drop between slots and onto a Godot Control, a reorderable list, pinch to zoom, and a captured pointer to pan; the same handlers serve mouse, touch, and gamepad. | `inventory.html`, `demo.gd` |
| `jam_ui` | A small game's whole UI: menu, HUD, inventory, options and leaderboard, one `HtmlView` scene each, over a 3D scene. The HUD, options, and inventory bind to their script (`model = self`); the leaderboard is a `bind:virtual` list; the inventory cell is a component with exported variables set from `bind:attr.*`. | `screens/`, `components/inventory-slot.*`, `main.gd` |
| `pause_menu` | A pause menu and a settings screen on an `HtmlScreenStack`: Escape, the pad's B, and Android back all go back one step; hold-to-confirm; a dialog; focus that wraps. Has its own tests with `HtmlUITester` and a golden picture. | `screens/`, `theme.css`, `tests/README.md` |
| `style_variables` | One custom property (`--accent`) changed at run time reaches native Controls, the page, 2D sprites, particles, a 3D material, and a light in one call. | `main.gd`, `style.css` |
| `theme_stylesheet` | The same style sheet as the project theme (`theme.tres`) and as the page's, so native Controls and HTML look alike; `var(--theme-Button-font_color)` reads the theme back into CSS. | `style.css`, `page.html`, `theme.tres` |
| `theme_variants` | Theme variants (`data-theme`, `prefers-color-scheme`, a root font size) that change native Controls and the page together. | `style.css`, `page.html` |

Which one to read first: `data_binding` for how a page and its model talk, then `jam_ui` for how a whole game's screens fit together, then
the kit for what a finished set of screens looks like.

The rules every one of them follows are in `../docs/HTML-UI-Agent-Guide.md`: bindings and `on:` handlers instead of hand-built DOM, `bind:virtual`
for long lists, popovers for anything that pops up, roles on tabs and menus, text colours that pass the contrast check, and targets of at
least 24 px (44 px for a pad or a finger).
