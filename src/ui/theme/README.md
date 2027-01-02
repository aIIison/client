# Design system

The RmlUi theme every screen, HUD element and content mod builds on. Open `gallery.rml` (in `ui_sandbox`, or the game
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
| `fonts/` | Barlow Condensed for everything, its digits made one width by `scripts/even_digits.py`; Inter for letters it hasn't got; JetBrains Mono for the console. Static TrueType, SIL OFL 1.1 |
| `icons/` | 48 px white icons on transparent, uncompressed 32-bit TGA |
| `fades/` | The dark fades behind text on a picture, from a side and from a corner, made by `scripts/fade_shapes.py` |
| `browser.rcss` | Shared filters and list layout for the mode and demo browsers, the coop lobby and the pause menu's chamber list: the list beside the fixed-width detail panel |
| `board.rcss` | The board's rows (`.board-row`), shared by the chamber panel's Board tab and the CM finish screen |
| `tool_editor.rcss` | The panel of an editor over the running game: `.track`, `.panel`, `.panel-bar`, `.panel-block`, `.controls`; the trigger editor and the viewsnap editor |
| `typed_field.rcss` | A field the client types itself: `.field-text`, `.caret`, `.placeholder`, `.marked`, and `.newest`; the console and the chat |
| `finish.rcss` | A finished attempt's panel over the paused game: the dimmed ground, the name, the status line, the times and the row of buttons (`.chamber-name`, `.result-status`, `.clock`, `.finish-foot`), shared by the CM finish screen and the panel at a workshop map's end |
| `player_card.rcss` | The player card and the profile box: `player_card.rml` is the card's content, `profile_box.rml` the box in a screen's top bar that shows the card on hover |
| `dialog.rcss` | A dialog over the menus: the overlay over the whole window and the card's colour |
| `backdrop.rcss` | The backdrop: a sharp picture behind a screen, dark where text sits (#228). The map's picture where a player picks one and while it loads, the game's own pictures everywhere else (`features/menus/game_pictures.h`) |
| `chambers/` | One 1920x1080 JPEG per chamber, `<board id>.jpg`, colour graded and with a lens's blur, made by `scripts/chamber_images.py` |
| `crosshair/` | The places in the game behind the crosshair's preview in Settings: `bright.jpg` (the large one), `metal.jpg` and `dark.jpg`, our own screenshots, with a plain wall in the middle (their maps: THIRD_PARTY_NOTICES.md). Each is as large as it shows on a 3840x2160 screen |
| `game/` | Not in the repository: the game's own pictures, enlarged and colour graded by `scripts/menu_pictures.py`. A package and an install have them; `Copy-BundledMenuPictures` (`scripts/lib/menu_pictures.ps1`) adds them to a build for `ui_sandbox` |

Each icon has one meaning everywhere (#877): `timer` challenge mode, `flag` fullgame, `target`
practice (on a row: go to what it means), `demo` demos, `sliders` settings, `play` resume or start, `restart` restart, `chambers`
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
so a 16:9 screen is always 1920dp wide (#1087). Lists, panels and content blocks have fixed widths and sit at
the edges, so a wider screen only opens the middle, where the picture shows. Settings > General >
Interface scale picks a fixed 80% to 150% instead of Auto; either way a screen keeps at least 900dp of
height. The HUD elements live in their own context at the old height / 900 (`ui_hud_dp_ratio`), so
players' HUD layouts and sizes never change, and the HUD editor's frames over them use `vh` at that
scale. Every size in the theme is in `dp`.

Every full-window screen sits in the same frame: a `.screen-header` (136dp: Back and the `.screen-title` at the
left, its controls in `.screen-actions` at the right), `.screen-body` for the content and a `.screen-footer`
(76dp) with the status on the left and the key hints on the right. All three share the 96dp gutter, 48dp
narrower than 3:2. A screen sets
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
- **Text at the edges, an open middle.** A list stands at the left (830dp), its detail panel at the right (460dp, at
  most 45% of the window), and between them the picture shows. No boxes around either: dark fades behind the text keep
  it readable. Panels over the running game (finish screens, session panel, HUD) do have the panel colour behind them.
- **A slight tilt.** In the menus the left side and the right side lean toward the middle (`.stage` with `.tilt-menu`,
  `.tilt-list`, `.tilt-panel`, `.tilt-profile`: 4 to 7 degrees). The HUD, its editor, the keymap, dialogs and every
  panel over the running game are flat.
- **The primary action is big and keyed** (Fitts): Play, Resume, Load chamber and Restart are the
  widest button in their place, always at the same spot, the panel's foot. Navigation rows are large;
  tools and secondary actions are small.
- **Few choices per view** (Hick): a screen shows one list and one panel; more lives behind tabs
  (Your runs, Board) and keys, and the footer names every key of the view.
- **At a glance vs on demand.** The PB, WR, gap and rank are on the list and the panel's head; the
  runs page (last attempts, stats, PB history) and the board are one key apart. Empty, loading and error states say what is going on
  in one or two short sentences, in the space the content would take.
- **One component per job.** The CM browser and the pause menu's Select chamber are the same table
  and the same chamber panel; the panel's board and the finish screen's board are the same rows
  and icon buttons. Header, footer, tables, cards, stats and buttons come from the theme.
- **Same keys everywhere.** Esc goes back, Enter does the primary action, arrows move, Tab moves
  to the next group, letter keys are the panel's actions (P practice, W watch, G ghost, R race against). C is the
  pre-run check wherever the badge shows it.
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
| Main menu | Get back into a chamber, or pick a mode | Resume (Enter on it) | Navigation at the left, the last chamber and its times bottom left, the player bottom right |
| Pause | Resume, restart or switch chamber fast | Resume (Esc), Restart | The main menu's navigation over the paused game |
| Challenge mode, Select chamber | Pick a chamber, check PB and gap, start | Play / Load chamber (Enter) | The chapter's chambers at the left, the chamber with its board and race settings at the right |
| CM finish | Restart, or move on | Restart (R, Enter) | One flat panel: the chapter's chambers, the run's times, the board or the splits |
| Workshop map's end | Restart, or leave | Restart (R, Enter) | A flat panel over the paused map: the time, the PB and the buttons |
| Full game, Practice, Workshop, Demos | Pick something and act on it | Play / Start (Enter) | Challenge mode's: a list and a panel |
| Coop lobby | Pick a course chamber, invite, start | Start (Enter) | The chamber list, the lobby as its panel; one compact line per friend with an Invite button |
| Settings, Session settings | Find and change a setting | The row's own control | The pages in groups at the left, the rows in the middle, what the selected row does bottom right; Session settings a flat panel beside the pause menu |

## Tokens

RCSS has no custom properties, so the tokens are the values below, used as-is in
`components.rcss` and applied in documents through the token classes in `theme.rcss`.

| Token | Value | Class | Used for |
|---|---|---|---|
| Ground | `#0B0F12` | | Screen background, where there is no picture |
| Fade | `#070A0C` | | At any alpha: the dark behind text on a picture |
| Panel | `#0D1114BD` | `.bg-surface`, `.bg-hud` | Cards, and the HUD's panels over the game |
| Popup | `#171C20` | `.bg-raised` | Dropdown lists, toasts, dialogs |
| Control | `#FFFFFF1F` | `.bg-control` | Buttons and fields |
| Track | `#FFFFFF3D` | `.bg-track` | A switch that is off, a slider's line |
| Text strong | `#F2F4F5` | `.text-strong`, `.text` | Titles, primary text and values |
| Text 2 | `#DCE1E4` | `.text-2` | Keys, icons, badges |
| Text 3 | `#C3CACF` | `.text-3` | Row labels, secondary values |
| Text 4 | `#AEB6BC` | `.text-4` | Subtitles, footer |
| Text 5 | `#9AA4AB` | `.text-5` | Quiet labels, empty values |
| Ink | `#0F1316` | `.on-accent` | Text on white and orange |
| White | `#F2F4F5` | | Behind ink: what is selected or focused |
| Quiet | `#FFFFFF26` | `.bg-accent-soft` | The current page, the player's own row |
| Blue | `#1C86E0` | `.bg-accent` | The one main action, a switch that is on |
| Ahead | `#6DBEFF` | `.accent`, `.ahead` | Ahead of pace, the one coloured text |
| Behind | `#FFA850` | `.behind` | Behind pace, warnings, a run that isn't legal |
| Robots | `#6DBEFF`, `#FFA850` | `.atlas`, `.pbody` | Atlas and P-body: names on the boards, the chat, the player pills |
| Gold | `#F2C94C` | | Golds; the run badge when unverified |
| Recording | `#FF5A52` | `.recording` | The recording dot, errors |
| Mint | `#7FD1B9` | `.success` | Good news in plain text: a mod is loaded, a file is saved |

What is selected or focused is a bar of White with Ink text, and nothing else is filled white. A field you type in has a
line of White under it. A gap in a list and the WR beside it stay neutral: blue and orange are for a run's own pace.

Lines are for dividers (`#FFFFFF12`) and a key's outline (`#FFFFFF57`). Cards, buttons and fields have none, and every
corner is square; only dots are round.

The UI is sized for a desktop at 1920x1080 and above (#1075) and still fits 1280x720 and
1024x768 through the dp scale: a screen's main action is 66dp (`.main-action`), buttons are 40dp, `.medium` 36dp and
`.small` 32dp; text fields, dropdowns, chips and segments 34 to 36dp; table rows 48dp (`.dense` 36dp, `.roomy` 66dp);
the main menu's destinations 54dp. A chamber list is a `<fit-table rows="…">`
(`ui/elements/fit_table.h`, #1113): its rows take the tallest of `.roomy`, the default and `.dense` they all fit
at in the list's measured height, and a list too long even for `.dense` scrolls.

Type: Barlow Condensed (400, 500, 600) for text and numbers; every digit has the same width, so a changing time stands
still. Sizes: 15, 16, 18, 20, 22, 24, 27, 28, 30, 32, 40, 54, 74. Classes: `.title-xl` 40, `.title-l` 32, `.title-m` 27
(a card's title), `.title-s` 24 (a section's heading), `.body-l` 22, `.body-m` and `.body-s` 20, `.caption` 18,
`.eyebrow` 16 for a quiet label. Labels are in sentence case.

## Components

| Component | Classes |
|---|---|
| Screen frame | `.screen-header` (`.screen-title`, `.screen-actions`; `.button.small.back` for Back), `.screen-body`, `.screen-footer` (also `.footer`, which the toast stack keeps clear of) |
| Menu item | `.menu-item` (`.large` for the main menu's destinations and the pause menu's entries, `.menu-title`), `.menu-tag` (`.ask`) for a row's state at its right, `.menu-link` for the quiet ones at the end. One line, no icon; what a row does goes in the footer for the focused row |
| Card | `.card` (`.compact`), `.card-head`, `.card-title`, `.card-subtitle`, `.card-section` |
| Stat | `.stat` (`.large`, `.medium`, `.small`), `.stat-label`, `.stat-value`, `.stat-line`, `.stat-line-value` |
| Button | `.button.primary`, `.button.secondary`, `.button.plain` (words with their key), `.selected` while the panel it opens is open, sizes `.main-action` (a screen's one big action), `.medium`, `.small` and `.compact` |
| Segmented control | `.segmented`, `.segment` for a value, add `.tabs` to the group for navigation between views |
| Floating tools | `.tool-panel` for controls over an editor or game viewport |
| Board place | `<rank-label data-attr-rank="…"/>` with `display::format_rank`'s text: the boards website's colour for the place, and a trophy for first, or "#1" with `trophy="none"` (`ui/elements/rank_label.h`). Every place on a board goes through it |
| Bar action | `.bar-action` (`.disabled`): a word and its key without a box, in a bar or a panel over the game (the HUD editor, the playback bar); `.filled` is as high as the bar and lights up, there with `.selected` for what is open and `.main` for the bar's one main action; its texts are spans |
| Icon button | `<icon-button class="button small icon-button" tip="…">` with an `img`; its label shows in the document's one shared `.icon-tip` on hover or keyboard focus (`ui/elements/icon_button.h`); `.ghost` for a row's actions (a 24dp square, its 16dp icon centred, no fill until hovered, muted icon, accent when hovered, focused or `.on`; only the tint changes, never the size), set in `.icon-slot` boxes in an `.icon-slots` row so a missing action keeps its place |
| Board row | One line per run, as the boards website: `.board-row` (`.you`, `.compared`, `.focused`, `.coop`), `.board-rank`, `.board-name` or `.board-players` (two `.board-player`, `.atlas`/`.pbody`, each a `.board-avatar`, name and Watch), `.board-buttons`, `.list-time` at the right; the list scrolls the whole board through a `row-window`, its rows placed in a `.board-rows` box, `.board-tool.jump` for My PB and WR (`board.rcss`) |
| Detail panel | `.card.detail` beside a `.list` in a `.main` (`browser.rcss`): 460dp, at most 45% of the window; `.tilt-panel` on a full screen |
| Toggle | `.toggle` (`.on`) with a `.toggle-knob` child, both square; `.setting` row |
| Option row | A floating panel's settings in the Settings rows' metrics (#1404): `.panel-option` (at least 37dp, no line between rows, 16dp between label and control, the control under the label when both don't fit), `.panel-option-label`, `.panel-option-heading` over its group, `.panel-option-number` (a `.stepper` each side of a `.text-field.number`, both without a fill until hovered); the HUD layout editor's element options |
| Stepper | `.button.small.stepper`: a number's `−` and `+`, 32dp square |
| Number field | `.number-field` (template `p2sr-number-field`): a `.text-field.number` between two steppers for an exact count, or after a `<number-slider>` (`.slider-track`, `.slider-fill`, `.slider-knob`) with a `.wide` field where a rough value is fine |
| Advanced row | `.setting.advanced-row` (`.open`; template `p2sr-advanced-row`): a turning chevron, Advanced and what is in it; the rows after it are `<fold-row>`s, which tween |
| Dropdown | `.dropdown`, `.dropdown-button` (`.open`), `.dropdown-list`, `.dropdown-item` (`.current`, `.highlighted`), `.dropdown-track`, `.dropdown-thumb` |
| Colour picker | `.colour-field` (a `.colour-swatch`, `.open`, with a `.colour-fill`, and a `.text-field.colour-hex`); its `.colour-popover`: `.colour-area` (saturation across, value down; `.colour-area-white`, `.colour-area-black`), `.colour-strip` `.colour-hue` (six `.colour-hue-part`s) and `.colour-alpha` (`.colour-strip-fill`), each with a `.colour-knob` (`.colour-knob-line`, `.colour-knob-fill`), `.colour-inputs` with a `.colour-preview`, `.colour-channels` (`.colour-channel`, `.colour-channel-label`), `.colour-presets` (`.colour-preset`, `.current`); `.text-field.invalid` marks text that isn't a value |
| Table row | `.table` (`.roomy`, `.dense`; `<fit-table>` picks one), `.table-head`, `.table-row` (`.dense`); columns `.col-num`, `.col-name`, `.col-time` (`.lead`), `.col-count` |
| Chapter tab | `.chapters`, `.chapter` |
| Kbd hint | `.kbd` (`.on-accent`), `.hint`, `.hints` |
| Badge | `.badge` (`.accent`, `.behind`), `.tag` (`.large`, `.hud`), `.dot` (`.off`, `.recording`), `.status` |
| Run badge | template `p2sr-run-badge` (`run_badge.rml`) in a `.run-badge-at` (`.large`, `.static`); `.tag.run-badge` (`.run-state` with `.unverified`, `.not-legal`, `.practice`, shared with the HUD status chip), `.run-badge-check` |
| HUD panel | `.hud-panel` (`.tight`, `.row`; under a `.hud-bare` body, which the UI sets for Background off, #512, no panel and shadowed text), `.hud-title`, `.hud-time` (`.hud-fraction` for the smaller part after the point), `.hud-delta`, `.hud-divider`, `.split` (`.current`, `.gold-flash`; `.split-time` with `.target` for a split not reached yet; `.split-delta` with `.gold`; `.split-label` holds `.split-name` and, beside it, the coop `.split-pills`: `.player-pill`s, `.orange`, `.muted`, with `.pill-value`, `.gold`), `.key` (`.down`, `.short`, `.mouse`), `.meter`, `.meter-fill` |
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
- **`letter-spacing` and border widths are whole pixels.** The hollow status dot uses a 1dp ring.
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
- **A `transform` on a part that clips works, with one limit.** The renderer clips tilted parts with the card's clip planes;
  a tilted part that clips can't hold another part with a tilt of its own that clips too. What C++ measures on the
  screen (dropdown lists, the keymap) stays outside a tilt.
- **Images are TGA or JPEG.** The render interface decodes them itself
  (`ui/render/ui_image.h`): TGA for icons, JPEG for the chamber pictures.

## Performance

Nothing pops (docs/style.md, UI): hover, focus and selection tween their colours in 0.12 s,
panels and overlays fade through `.reveal` and `.swap`, toasts rise in and fade out in 0.2 s, and
a screen fades as it opens or closes (a layer composited with a changing opacity). The chamber
backdrop crossfades and the main menu drifts slowly. All of these animate opacity, colour, a
transform or the toggle knob's absolute `left`, never anything that reflows, and run only while something changes, so a still screen costs nothing
per frame and static content is laid out once. HUD readouts don't transition. What the backdrop's pictures
need in contrast, colour and softness is worked into them before they show, for the same reason. Nothing is blurred as it
is drawn: that would cost a full-screen pass every frame. The pause menu stands over the paused game as it is, and the HUD fades out behind it.
