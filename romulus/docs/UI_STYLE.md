# Victor Metamorph — UI style guide

Every page follows this guide. A new page or screen reuses the helpers in
`ui/app.c` named below rather than drawing its own variant.

## Display and fonts

- 128 × 64 pixels, one bit per pixel (SH1106). Lit = `INK_SET`, dark =
  `INK_CLEAR`; `INK_INVERT` only for markers drawn over fills (e.g. the
  modulation tick inside a popup bar).
- Three fonts, all upper case:

| Font | Height | Use |
|---|---|---|
| `font_small` | 5 px | units, footnotes, axis marks, group names in popups, hints |
| `font_body` | 7 px | titles, tabs, list labels and values, menus |
| `font_large` | 13 px | big numbers only: the value popup, the tuner note, the boot animation |

- Text is drawn at its baseline (`gfx_text(font, x, baseline, …)`).

## Spacing (the one hard rule)

**At least one clear pixel between any two elements**: text, bars, boxes,
graph strokes and borders never touch. Between a label and a slider or a
slider and a value, keep **4 px or more**. When something does not fit, drop
the decoration (slider, unit, `*`), never the clearance.

## Screen layout

```
y 0-8    title bar (inverted)
y 10-63  six list rows of 9 px (ROW_Y(r) = 10 + 9 r)
         or: graph strip y 10-27, then four rows from y 29
x 2      labels start
x 125    values end (right-aligned)
x 127    scroll bar (only when the list is longer than the rows)
```

## Title bar

- Page titles use `draw_page_title(suffix)`: the page icon (7 × 7 at x 2), the
  pages of the page's LED group as **tabs** (the current one a clear box with
  dark text), an optional small suffix (e.g. SCOPE's view `WAV`), the unsaved
  `*` when it fits, and six **group dots** at the right (the current group a
  3 × 3 square).
- Sub-screens (route editor, step editor, morph, copy / move, rename) use
  `draw_title(text)`: icon, text, group dots.
- Tab names are three or four letters (`FLT`, `CHR`, `DLY`, `VRB`); full names
  appear only in the page overview's footer (`page_names[]`). A group of five
  tabs that would reach the dots is drawn compact: the other tabs in
  `font_small` and no group dots (the LED shows the group). If even that is too wide (the
  six FX tabs), the strip slides so the current tab shows whole and tabs cut
  by either edge are left out.

## List rows

- One row per item, drawn with `draw_row` (plain) or `draw_param_row`
  (parameters). Label left (`font_body`, x 2), value right-aligned at x 125.
- **Focused** row: the whole row inverted. **Editing**: only the value is
  boxed (inverted), the row is not.
- **Units** go in `font_small` next to the number (`split_unit()` knows `%`,
  ms, s, Hz, st, ct, deg, oct). Menu values (`LADDER`, `PING-PONG`) stay whole.
- **Sliders** (`draw_slider`, continuous parameters only — `bar_wanted()`):
  between label and value at mid-row, at most 40 px wide, dotted track,
  solid fill, filled from the centre for bipolar ranges, and a 5 px tick at
  the live modulated value when the parameter has a route. Dropped when there
  is less than 10 px room.
- A routed parameter shows `~` after its label.
- Rows that do nothing in the current mode are **hidden**, not greyed (e.g.
  filter SPREAD outside FORMANT / COMB / PHASER, delay TIME while SYNC is on,
  SEQ rows per mode).
- A parameter whose meaning depends on a mode gets its **name** from that mode
  (delay MOD → WOW, SWING, CHANCE…; filter SPREAD → DAMPING on COMB).

## Graph strips

- y 10–27 under the title, full width, with the list moved to four rows from
  y 29 (`list_rows = 4; list_y0 = 29`).
- Show the live state (modulated values from `engine_get_status`), not just
  the base values. A strip for an effect that is off shows a baseline and
  `OFF` in `font_small`, centred.
- Strokes are 1 px; filled areas only where they carry meaning (the playing
  SEQ step, envelope segments).

## Overlays

| Overlay | Helper | Shape |
|---|---|---|
| Actions / list menus | `draw_menu` | box 108 px wide, centred, title in `font_small`, up to 5 rows, `^` / `v` when it scrolls |
| Assign | `draw_assign` | the actions menu's box, full height: target in the title, source as the focused row, consequences and keys in `font_small` |
| Confirm | `draw_menu` (MENU_CONFIRM) | box with the question in `font_body`, `SAVE = YES   FREQ = NO` |
| Value popup | `draw_popup` | double border, name (`font_small`) and route source top, value in `font_large` with the unit small, bar with a 1 px gap inside its border |
| Page overview | `draw_overview` | one column per LED group, icons only, full name in the footer |
| Message | `say()` | inverted strip at the bottom, about 1.5 s |

Overlays clear their area first (`gfx_fill … INK_CLEAR`) and keep 1 px clear
inside their border.

## Words

- Upper case throughout. Labels at most 10 characters for list rows (the
  value needs the rest); menu items at most 16.
- Use the established names: TIMBRE / COLOR / X / Y keep the model's own names
  (`model_param_name`), MIX for dry / wet of an effect, AMOUNT only for the
  reverb, LEVEL for gains, RATE for speeds, TIME for durations.
- Verbs in menus: SAVE, COPY TO…, MOVE TO…, SWAP WITH…, RESET TO DEFAULT; `…`
  when another screen follows.

## Icons

7 × 7, drawn from `page_icons[]` ('#' = lit). One per page; a new page adds
its icon in the same table and style: simple strokes, no fills larger than
2 × 2, readable both lit-on-dark (lists) and dark-on-lit (title bar).

## Controls (never vary per page)

| Control | Meaning everywhere |
|---|---|
| DATA | move the focus; while editing, change the value (accelerates) |
| SAVE | select / edit / confirm |
| SAVE held | actions menu (patch commands first) |
| FREQ | back / cancel, one level at a time; at a page's top, to PLAY |
| FREQ held | page overview (turn DATA, release to go) |
| X/MOD, Y/MOD | next / previous page (also from inside an edit) |
| X/MOD held | MOD grid, at the focused parameter's column |
| Y/MOD held | the focused parameter's routes: ASSIGN…, REMOVE <source>, CLEAR ALL HERE, UNDO (straight to ASSIGN when it has none) |
| Y/MOD held on MOD | TIDY ROUTES menu (opens at 0.6 s; Y/MOD + DATA turned sooner moves rows) |

A page may give X/MOD and Y/MOD a local meaning only inside a sub-screen that
says so on screen (rename: move the cursor; step editor: on/off and tie).

## Adding a page — checklist

1. Add it to `page_id`, `page_titles`, `page_names`, `page_led` (its LED group
   and colour) and `page_icons`, in signal or group order.
2. Build its rows with `build_items`; parameters go through
   `draw_param_row`. Hide rows that do nothing; name mode-dependent rows.
3. If it has a picture, use a graph strip with the four-row list.
4. Add its parameters to the MOD grid order (`grid_init`), the browser
   editor's pages and grid order, morph (`morphable`) where they are sound
   parameters, and the factory presets where they suit a preset's intent.
5. Render it with the screen renderer and check the spacing rule on every
   state (focused, editing, popup, long values).
6. Document it in `ARCHITECTURE.md`.

