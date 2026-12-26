# Design system

The RmlUi theme every screen, HUD element and content mod builds on. It turns the mockups in
`docs/mockups/` into tokens and components. Open `gallery.rml` (in `ui_sandbox`, or the game
with `-p2sr_ui_test`) to see every component in every state.

| File | What it holds |
|---|---|
| `theme.rcss` | Fonts, base element rules, scrollbars and token classes |
| `components.rcss` | The components, with their states |
| `screen.rml` | Template for full-window screens (`p2sr-screen`) |
| `hud.rml` | Template for HUD elements (`p2sr-hud`) |
| `dropdown.rml` | Template for a choice row's dropdown (`p2sr-dropdown`), driven by `ui/elements/dropdown.h` |
| `number_field.rml` | Template for a number (`p2sr-number-field`): a slider (`ui/elements/number_slider.h`) or `−` and `+`, and always a field to type in |
| `advanced_row.rml` | Template for the row that unfolds a section's rarely needed rows (`p2sr-advanced-row`), each in a `fold-row` (`ui/elements/fold_row.h`) |
| `colour_picker.rml` | Template for a colour row (`p2sr-colour-picker`): swatch, hex field and picker popover, driven by `ui/elements/colour_picker.h` |
| `gallery.rml` | Every component in every state |
| `fonts/` | Inter and JetBrains Mono, static TrueType, SIL OFL 1.1 |
| `icons/` | 48 px white icons on transparent, uncompressed 32-bit TGA |
| `shapes/` | The toggle's track and knob, white with soft edges at 2 px a dp, made by `scripts/toggle_shapes.py` (#1404) |
| `browser.rcss` | Shared filters and list layout for the mode and demo browsers, the coop lobby and the pause menu's chamber list: the list beside the fixed-width detail panel |
| `board.rcss` | The board's rows (`.board-row`), shared by the chamber panel's Board tab and the CM finish screen |
| `tool_editor.rcss` | The panel of an editor over the running game: `.track`, `.panel`, `.panel-bar`, `.panel-block`, `.controls`; the trigger editor and the viewsnap editor |
| `typed_field.rcss` | A field the client types itself: `.field-text`, `.caret`, `.placeholder`, `.marked`, and `.newest`; the console and the chat |
| `finish.rcss` | A finished attempt's panel over the paused game: the dimmed ground, the name, the status line, the times and the row of buttons (`.chamber-name`, `.result-status`, `.clock`, `.finish-foot`), shared by the CM finish screen and the panel at a workshop map's end |
| `player_card.rcss` | The player card and the profile box: `player_card.rml` is the card's content, `profile_box.rml` the box in a screen's top bar that shows the card on hover |
| `backdrop.rcss` | The chamber backdrop: a chamber's or workshop map's picture behind a screen, fading into the ground (#228) |
| `chambers/` | One blurred 512x133 JPEG per chamber, `<board id>.jpg`, made by `scripts/chamber_images.py` |

Each icon has one meaning everywhere (#877): `timer` challenge mode, `flag` fullgame, `target`
practice (on a row: go to what it means), `demo` demos (on a run: its video), `sliders` settings, `play` resume or start, `restart` restart, `chambers`
choosing a chamber, `layout` the HUD layout editor, `trigger` the trigger editor, `swap` the coop
host swap (on a run: compare with it), `warning` something that keeps an attempt from counting, `info` something that only
keeps it from showing as verified, `reset` a setting back to its default, `friend` a Steam friend, `star` a starred (favourite) friend,
`workshop` the Workshop page, `thumb-up` and `thumb-down` a vote on a map,
`edit`, `duplicate`, `delete` (a file or an entry, for good), `remove` (a line out of what is open), `clear` (a key's binding), `export`, `folder`,
`reload` (read files again: Modpacks' Reload) and `chevron-up` / `chevron-down` (move) a row's
action; `sliders` beside a row opens that row's settings (a mod's, on Mods). A new meaning gets a new icon.

A row's plain-verb actions are ghost icon buttons (`.button.small.icon-button.ghost`, 24dp with
a 16dp icon, see the board rows) with a tip naming the action and its key; a destructive one adds
`.danger` (the danger colour on hover) and keeps its confirm step. A screen's main action keeps
its text.

## Using it

A screen links the template and fills the body:

```html
<rml>
<head>
	<link type="text/template" href="../theme/screen.rml"/>
</head>
<body template="p2sr-screen">
	<div class="menu-item selected">...</div>
</body>
</rml>
```

A HUD element does the same with `hud.rml` and `template="p2sr-hud"`; its content sits in a
`.hud-panel`. A document that doesn't want a template links `theme.rcss` and then
`components.rcss` itself.

The host sets the context's dp ratio from `ui/ui_scale.h`: 1 px per dp on a 1080-pixel-high screen,
growing with the height above it (1440p 1.33, 2160p 2) and shrinking with it below, never under 0.8,
so a 16:9 screen is always 1920dp wide (#1087). Side panels and content blocks have fixed widths
(`max-width` or a fixed `width`, never `flex-grow` across a wide screen), so an ultrawide screen
leaves room around them instead of stretching rows and spreading columns apart. Settings > General >
Interface scale picks a fixed 80% to 150% instead of Auto; either way a screen keeps at least 900dp of
height. The HUD elements live in their own context at the old height / 900 (`ui_hud_dp_ratio`), so
players' HUD layouts and sizes never change, and the HUD editor's frames over them use `vh` at that
scale. Every size in the theme is in `dp`; primary navigation (`.menu-item.large`) stays big, and
panels and tables keep the denser sizes.

Every full-window screen sits in the same frame: a `.screen-header` (64dp, the title as
`.screen-title` and `.screen-subtitle` in a `.screen-heading`, its controls in `.screen-actions`),
`.screen-body` for the content and a `.screen-footer` (48dp) with the status on the left and the
key hints on the right. All three share the 40dp gutter, 28dp narrower than 3:2. A screen sets
only its own content's layout; sizes, gutters and type come from the theme.

## Layout and UX rules (#1087)

The client is a desktop app over a game, played mostly at 1080p and up, and used between attempts,
where speed and few clicks matter. These are the principles every screen follows, taken from
Nielsen's heuristics, Fitts's and Hick's laws, the desktop density guidance of Material 3 and
Fluent, launcher and Big Picture menus, and how runners use LiveSplit between attempts.

- **One size at every resolution.** The scale follows the window's height (`ui_scale.h`), so a
  16:9 window is always 1920dp by 1080dp and a screen looks the same at 1080p, 1440p and 4K. A
  wider window (21:9, 32:9) keeps the screen at 2048dp in its middle (`screen.rml`, Settings'
  `.settings-page`); overlays (pause shade, finish screen, pre-run check, session panel) still cover
  the whole window.
- **Fill the screen, fixed side panels.** A browser's list, the Settings page and the Fullgame
  card take the width beside a fixed-width panel or navigation column: detail panels are 680dp
  (at most 40% of the window), the Settings navigation 280dp. Gaps are closed by column widths,
  not width caps: a table's name column takes the room, so the numbers stay together at its
  right. Only the 21:9 app frame (2048dp, centred) is capped. The main menu is the one composed
  block: its navigation and Continue card are fixed widths.
- **The primary action is big and keyed** (Fitts): Play, Resume, Load chamber and Restart are the
  widest button in their place, always at the same spot (the panel's foot, the card's top right),
  with their key on them. Navigation rows are large; tools and secondary actions are small.
- **Few choices per view** (Hick): a screen shows one list and one panel; more lives behind tabs
  (Your runs, Board) and keys, and the footer names every key of the view.
- **At a glance vs on demand.** The PB, WR, gap and rank are on the list and the panel's head; the
  runs page (last attempts, stats, PB history) and the board are one key apart. Empty, loading and error states say what is going on
  in one or two short sentences, in the space the content would take.
- **One component per job.** The CM browser and the pause menu's Select chamber are the same table
  and the same chamber panel; the panel's board and the finish screen's board are the same rows
  and icon buttons. Header, footer, tables, cards, stats and buttons come from the theme.
- **Same keys everywhere.** Esc goes back, Enter does the primary action, arrows move, Tab moves
  to the next group, letter keys are the panel's actions (P practice, W watch, G ghost, C compare).
- **A key acts once, where the page shows it.** A screen moves and presses with its own keys and
  marks the place (`.focused`). RmlUi has a focus too, which presses on Enter and Space and moves
  with Tab; here only text fields take it, and Tab goes from one to the next (`ui/elements/commit_field.h`).
  So nothing in the client's pages gets `tab-index: auto`. A mod's page that wants RmlUi's keys
  gives it to its own elements, with a `:focus` look.
- **A held key acts once.** Enter, Esc, Space, Del, Tab and the letters act once per press, however long
  they are held; while a text is edited, all but Enter, Esc and Ctrl+Z repeat. The arrows and the paging
  keys always do. A screen where a letter or Tab is worth holding names that key: `<body held-key="f">`
  in the playback controls, which step frame by frame, and `held-key="tab"` where Tab moves the place
  (`reaches_screens` in `ui/ui_backend_input.cpp`).

How each screen follows them:

| Screen | What the player comes to do | Primary action | Layout |
|---|---|---|---|
| Main menu | Get back into a chamber, or pick a mode | Resume (Enter on Continue) | 360dp navigation, 56dp gap, 620dp Continue card (PB at 40dp, recent PBs in fixed columns, the session grouped), centred on the height |
| Pause | Resume, restart or switch chamber fast | Resume (Esc), Restart | A 440dp column, centred on the height; the paused game stays in view |
| CM browser, Select chamber | Pick a chamber, check PB and gap, start | Play / Load chamber (Enter) | Table filling the width, 680dp chamber panel; the runs' bars and the board fill the panel's height |
| CM finish | Restart, or move on | Restart (R, Enter) | One window: level select, run summary, board (shared rows) |
| Workshop map's end | Restart, or leave | Restart (R, Enter) | A 720dp window over the paused map: the time, the PB and the buttons |
| Fullgame | Pick a category and start | Play (Enter) | 560dp categories, the category card filling the rest |
| Practice, Workshop, Demos | Pick a map or demo and act on it | Start / Play (Enter) | The browser layout: list and 680dp panel |
| Coop lobby | Pick a course chamber, invite, start | Start (Enter) | The chamber table filling the width, the lobby as a 680dp panel beside it; one compact line per friend with an Invite icon button |
| Settings, Session settings | Find and change a setting | The row's own control | 280dp navigation at the body-l size on 38dp rows, the page filling the rest; Session settings a 720dp panel beside the pause menu |

## Tokens

RCSS has no custom properties, so the tokens are the values below, used as-is in
`components.rcss` and applied in documents through the token classes in `theme.rcss`.

| Token | Value | Class | Used for |
|---|---|---|---|
| Ground | `#0E0F11` | `.bg-ground` | Screen background |
| Surface | `#15171B` | `.bg-surface` | Cards and controls |
| Raised | `#1A1D22` | `.bg-raised` | Hovered controls and dropdown lists |
| Control | `#1D2026` | `.bg-control` | Secondary buttons |
| Track | `#2C3038` | `.bg-track` | Toggle off, chart bars |
| HUD | `#0C0D0FCC` | `.bg-hud` | Panels over gameplay |
| Text strong | `#FFFFFF` | `.text-strong` | The selected menu item |
| Text | `#ECEDEF` | `.text` | Primary text and values |
| Text 2 | `#C9CDD3` | `.text-2` | Keys, icons, badges |
| Text 3 | `#B4B9C1` | `.text-3` | Row labels, secondary values |
| Text 4 | `#9BA1AB` | `.text-4` | Subtitles, footer |
| Text 5 | `#868C96` | `.text-5` | Eyebrows, stat labels, empty values |
| On accent | `#0B0C0E` | `.on-accent` | Text on accent or light fills |
| Accent / ahead | `#5B9DFF` | `.accent`, `.ahead`, `.bg-accent` | The one accent; ahead of pace |
| Accent soft | `#5B9DFF1F` | `.bg-accent-soft` | Selected backgrounds |
| Accent line | `#5B9DFF59` | | Selected borders |
| Behind | `#FF9A4D` | `.behind` | Behind pace, gaps; the run badge when not legal |
| Robots | `#5B9DFF`, `#FF9A4D` | `.atlas`, `.pbody` | Atlas and P-body: names on the boards, the chat, the player pills |
| Warning | `#F2C14E` | | The run badge when unverified |
| Recording | `#FF5C5C` | `.recording` | The recording dot, errors |
| Success | `#7FD1B9` | `.success` | Success toasts |

Lines are white at low alpha: `#FFFFFF0F` dividers, `#FFFFFF12` card borders, `#FFFFFF14`
control borders, `#FFFFFF1A` secondary buttons, `#FFFFFF1F` keys, `#FFFFFF24` kbd.

Segments, compact buttons, badges and key hints use a 4dp radius; controls, chips (the run
badge and the HUD's status chips) and input keys 6dp; cards, toasts, dialogs and HUD panels
8dp. An outline set off a surface by n dp rounds by its radius plus n, so the corners stay
concentric (the HUD editor's frame: 3dp off, 11dp). An open control and a field you type in have a 1dp accent border. Menu and table rows have square corners. The
selected row has a 3dp accent line on the left. Chapter tabs and `.tabs` use an underline.

The UI is sized for a desktop at 1920x1080 and above (#1075) and still fits 1280x720 and
1024x768 through the dp scale: buttons are 40dp, `.medium` 36dp and `.small` 32dp; text fields,
dropdowns, chips and segmented controls 36dp; table rows 40dp (`.dense` 36dp, `.roomy` 56dp); menu items at
least 40dp (`.large` 54dp, the main menu's destinations). A chamber list is a `<fit-table rows="…">`
(`ui/elements/fit_table.h`, #1113): its rows take the tallest of `.roomy`, the default and `.dense` they all fit
at in the list's measured height, and a list too long even for `.dense` scrolls.

Type: Inter (400, 500, 600, 700) for text, JetBrains Mono (500, 600) for times and numbers
(`.mono`, `.strong` for 600). Sizes: 11, 12, 13, 14, 15, 16, 18, 20, 21, 22, 24, 30, 32, 40, 56.
Classes: `.title-xl` 30, `.title-l` 24 (a large heading), `.title-m`
20 (a screen's or card's title, as `.screen-title` and `.card-title`), `.title-s` 18 (a section heading), `.body-l` 16,
`.body-m` 15, `.body-s` 14, `.caption` 13, `.eyebrow` 12 uppercase.

## Components

| Component | Classes |
|---|---|
| Screen frame | `.screen-header` (`.screen-heading`, `.screen-title`, `.screen-subtitle`, `.screen-actions`; `.button.small.back` for Back), `.screen-body`, `.screen-footer` (also `.footer`, which the toast stack keeps clear of) |
| Menu item | `.menu-item` (`.large` for primary navigation: the main menu's destinations and the pause menu's entries, `.menu-icon`, `.menu-text`, `.menu-title`, `.menu-subtitle`, `.menu-chevron`), `.menu-tag` (`.ask`) for a row's state at its right, `.menu-link`, `.menu-separator`. Menu rows have one line; what a row does goes in the footer for the focused row |
| Card | `.card` (`.compact`), `.card-head`, `.card-title`, `.card-subtitle`, `.card-section` |
| Stat | `.stat` (`.large`, `.medium`, `.small`), `.stat-label`, `.stat-value`, `.stat-line`, `.stat-line-value` |
| Button | `.button.primary`, `.button.secondary`, `.selected` while the panel it opens is open, sizes `.medium`, `.small` and `.compact` |
| Segmented control | `.segmented`, `.segment` for a value, add `.tabs` to the group for navigation between views |
| Floating tools | `.tool-panel` for controls over an editor or game viewport |
| Board place | `<rank-label data-attr-rank="…"/>` with `display::format_rank`'s text: the boards website's colour for the place, and a trophy for first, or "#1" with `trophy="none"` (`ui/elements/rank_label.h`). Every place on a board goes through it |
| Icon button | `<icon-button class="button small icon-button" tip="…">` with an `img`; its label shows in the document's one shared `.icon-tip` on hover or keyboard focus (`ui/elements/icon_button.h`); `.ghost` for a row's actions (a 24dp square, its 16dp icon centred, no fill until hovered, muted icon, accent when hovered, focused or `.on`; only the tint changes, never the size), set in `.icon-slot` boxes in an `.icon-slots` row so a missing action keeps its place |
| Board row | One line per run, as the boards website: `.board-row` (`.you`, `.compared`, `.focused`, `.coop`), `.board-rank`, `.board-name` or `.board-players` (two `.board-player`, `.atlas`/`.pbody`, each a `.board-avatar`, name and Watch), `.board-buttons`, `.list-time` at the right; the list scrolls the whole board through a `row-window`, its rows placed in a `.board-rows` box, `.board-tool.jump` for My PB and WR (`board.rcss`) |
| Detail panel | `.card.detail` beside a `.list` in a `.main` (`browser.rcss`): 680dp, at most 40% of the window; the list takes the rest |
| Toggle | `.toggle` (`.on`) with a `.toggle-knob` child; `.setting` row. Track and knob are tinted pictures (`shapes/`, `image-color`), not rounded backgrounds: RmlUi draws those with hard edges, which stepped along a pill's curves (#1404) |
| Option row | A floating panel's settings in the Settings rows' metrics (#1404): `.panel-option` (at least 44dp, 6dp above and below, a `#FFFFFF0A` line under it, 16dp between label and control, the control under the label when both don't fit), `.panel-option-label` (14dp/500), `.panel-option-heading` (an `.eyebrow`, 20dp over its group), `.panel-option-number` (a `.stepper` each side of an 80dp `.text-field.number`); the HUD layout editor's element options |
| Stepper | `.button.small.stepper`: a number's `−` and `+`, 32dp square |
| Number field | `.number-field` (template `p2sr-number-field`): a `.text-field.number` between two steppers for an exact count, or after a `<number-slider>` (`.slider-track`, `.slider-fill`, `.slider-knob`) with a `.wide` field where a rough value is fine |
| Advanced row | `.setting.advanced-row` (`.open`; template `p2sr-advanced-row`): a turning chevron, Advanced and what is in it; the rows after it are `<fold-row>`s, which tween |
| Dropdown | `.dropdown`, `.dropdown-button` (`.open`), `.dropdown-list`, `.dropdown-item` (`.current`, `.highlighted`), `.dropdown-track`, `.dropdown-thumb` |
| Colour picker | `.colour-field` (a `.colour-swatch`, `.open`, with a `.colour-fill`, and a `.text-field.colour-hex`); its `.colour-popover`: `.colour-area` (saturation across, value down; `.colour-area-white`, `.colour-area-black`), `.colour-strip` `.colour-hue` (six `.colour-hue-part`s) and `.colour-alpha` (`.colour-strip-fill`), each with a `.colour-knob` (`.colour-knob-line`, `.colour-knob-fill`), `.colour-inputs` with a `.colour-preview`, `.colour-channels` (`.colour-channel`, `.colour-channel-label`), `.colour-presets` (`.colour-preset`, `.current`); `.text-field.invalid` marks text that isn't a value |
| Table row | `.table` (`.roomy`, `.dense`; `<fit-table>` picks one), `.table-head`, `.table-row` (`.dense`); columns `.col-num`, `.col-name`, `.col-time` (`.lead`), `.col-count` |
| Chapter tab | `.chapters`, `.chapter` |
| Kbd hint | `.kbd` (`.on-accent`), `.hint`, `.hints` |
| Badge | `.badge` (`.accent`, `.behind`), `.tag` (`.large`, `.hud`), `.dot` (`.off`, `.recording`), `.status` |
| Run badge | template `p2sr-run-badge` (`run_badge.rml`) in a `.run-badge-at` (`.large`, `.static`); `.tag.run-badge` (`.run-state` with `.unverified`, `.not-legal`, `.practice`, shared with the HUD status chip), `.run-badge-check`, `.tag-chevron` |
| HUD panel | `.hud-panel` (`.compact`, `.tight`, `.row`; under a `.hud-bare` body, which the UI sets for Background off, #512, no panel and shadowed text), `.hud-title`, `.hud-time`, `.hud-delta`, `.hud-divider`, `.split` (`.current`, `.gold-flash`; `.split-time` with `.target` for a split not reached yet; `.split-delta` with `.gold`; `.split-label` holds `.split-name` and, on a line under it, the coop `.split-pills`: `.player-pill`s, `.orange`, `.muted`, with `.pill-value`, `.gold`), `.key` (`.down`, `.short`, `.mouse`), `.meter`, `.meter-fill` |
| Toast | `.toasts`, `.toast-slot`, `.toast` (`.success`, `.warning`, `.error`, `.leaving`), `.toast-mark`, `.toast-text`; the stack rises above the HUD's bottom-right elements and a screen's `.footer`, `.hints` and `.backdrop-caption` |
| Text field | `.text-field` (`.number`, `.compact` 30dp for a denser row) |
| Note | `.note` (`.problem`): a line of explanation beside a control |
| Question | `.confirm`: the box that asks before something is deleted; `.behind` for what isn't saved |
| Labelled toggle | `.labelled-toggle` (`.disabled`, `.focused`): a `.toggle` and its label in one row that takes the click |
| Empty state | `.empty-state` |
| Motion | `.reveal`, `.swap` (with `.hidden`), `.appear` |

States are the same on every interactive component: `:hover` (or `.is-hover`), `:active` (or
`.is-active`), `.selected`, and `.disabled` (or `:disabled` on form controls). The `.is-` classes
exist so the gallery can show a state without a mouse.

Color a value with `.ahead`, `.behind` or `.empty`. Bind state with data bindings, for example
`data-class-selected="index == current"` or `data-class-on="ghost"` on a toggle.

## RmlUi rules this theme follows

These differ from browsers and bite anyone porting CSS:

- **Text directly inside a flex container is dropped.** Flex layout only places elements, so
  components that hold a bare label (button, segment, chapter, kbd, hint, badge, tag, status,
  key) are inline-block and center their text with `line-height`. Wrap text in a `span` inside
  any other flex container.
- **`rgba()` alpha is 0-255, not 0-1.** All colors with alpha are written `#RRGGBBAA`.
- **An overflowing box gets a scrollbar element** that takes the whole width unless it's styled;
  `theme.rcss` styles scrollbars for every document.
- **`letter-spacing` and border widths are whole pixels.** Tracking is 1dp on uppercase labels and
  -1dp on 56dp times, and the hollow status dot uses a 1dp ring.
- **No user-agent stylesheet.** Every element is inline until a rule says otherwise;
  `theme.rcss` makes the usual block elements block.
- **The template loader searches the raw file for tags.** Keep tag names out of comments in
  `screen.rml`, `hud.rml` and `dropdown.rml`.
- **Gradients are the two-colour ones.** `horizontal-gradient( a b )` and `vertical-gradient( a b )`
  draw; `linear-gradient` and the other shader decorators don't with our renderer ("Could not
  generate decorator element data"), so a many-colour ramp is several two-colour parts side by side.
- **Images in an injected template resolve against the document that injects it**, so
  `dropdown.rml` names its icon by the `/p2sr/theme/` path.
- **The variable fonts render 500 and 600 like 400** with RmlUi's FreeType build, so the
  static instances are shipped instead.
- **`@font-face` paths are relative to the UI folder**, the parent of `theme/`, not to the
  stylesheet, so `theme.rcss` names `theme/fonts/...`. Everything else in RCSS and RML (links,
  images, templates) is relative to the file that names it.
- **`opacity` is inherited, not multiplied.** A child that sets its own opacity ignores its
  parent's, so a whole document can't be faded through `opacity`. Screens fade (#260) through
  the render interface's `p2sr_fade` filter instead, which draws the document into a layer.
  Don't put a `filter` on a screen's `body`: the fade sets it while the screen opens or closes.
- **Images are TGA or baseline JPEG.** The render interface decodes them itself
  (`ui/render/ui_image.h`): TGA for icons, baseline JPEG (no progressive scans) for the chamber pictures.

## Performance

Nothing pops (docs/style.md, UI): hover, focus and selection tween their colours in 0.12 s,
panels and overlays fade through `.reveal` and `.swap`, toasts rise in and fade out in 0.2 s, and
a screen fades as it opens or closes (a layer composited with a changing opacity). The chamber
backdrop crossfades and the main menu drifts slowly. All of these animate opacity, colour, a
transform or the toggle knob's absolute `left`, never anything that reflows, and run only while something changes, so a still screen costs nothing
per frame and static content is laid out once. HUD readouts don't transition. The backdrop's blur is
baked into its pictures for the same reason. The HUD panels are translucent but have no backdrop blur: a blur would cost a
full-screen pass every frame. The pause menu's blurred game frame (`decorator: image( /p2sr/backdrop
fill )`, #246) is blurred once when a screen opens, at a quarter of the screen's size, and then
drawn as one textured quad; it shows nothing when the copy fails. The ground grid is a decorator,
built into geometry once.
