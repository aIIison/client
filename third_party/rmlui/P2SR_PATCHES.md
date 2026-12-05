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
bindings, classes, a new stylesheet) are applied then. Layout still runs for a hidden document
whose layout is dirty, as before.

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
