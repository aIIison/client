# Changes to the vendored RmlUi

RmlUi is vendored as released. These are the only changes made to it. Apply them again when
RmlUi is updated, or drop one if upstream gains the same behaviour. Each is marked
`p2sr patch` in the source.

## Hidden documents aren't updated (#758)

`Source/Core/Element.cpp`, `Element::Update`: a document that is hidden (`visibility: hidden` or
`display: none`) and has no style change pending returns at once, skipping every element in it.

Why: `Context::Update` walks every element of every loaded document each frame, shown or not.
The client keeps a screen's document loaded, hidden, after it closes, because loading one again
takes 60 ms to 1 s. With the Settings pages loaded, that walk went from about 500 elements a frame
to about 28,700 (5.7 ms a frame), which halved the frame rate in menus and maps until restart.

Showing a document sets its visibility, which is a pending style change, so the document is
updated on the frame it opens, before it's drawn. Changes made while it was hidden (data
bindings, classes, a new stylesheet) are applied then. Since #910 a hidden document isn't laid
out either (next patch).

## Hidden documents aren't laid out (#910)

`Source/Core/Context.cpp`, `Context::Update`: a document that isn't visible is skipped when the
documents are laid out. Its layout stays dirty, so the frame it shows (a pending style change, as
above) lays it out before it's drawn.

Why: the game options pages share one data model across their documents, so a key in one page's
search changed the results of every loaded one, and each hidden document was laid out again on
every key (about 5 ms each in ui_sandbox). Nothing reads the layout of a hidden document: the UI
only places, measures and draws documents that show.

## A text that keeps its width keeps its layout (#760)

`Source/Core/ElementText.cpp`, `ElementText::SetText`: when a text that is one line, with no
white space or entity, changes into another such text of the same width, the line's text and
geometry are replaced and the document is not laid out again.

Why: every data-bound text change dirtied its document's layout. The HUD timer changes its text
on every tick, and laying its document out took 10 to 45 ms, because each nested flex box
formats its children again to measure them (one layout ran the formatter 6,419 times for about
15 elements). In a level that cost about 15% of every frame, and at a lower HUD opacity it cut
the frame rate to a third. HUD numbers use a monospaced font, so a time or a speed with the same
number of characters has the same width, and nothing around it moves.

Any other change (a different width, more lines, white space, an entity, a text transform, a text
not drawn yet) dirties the layout as before.
