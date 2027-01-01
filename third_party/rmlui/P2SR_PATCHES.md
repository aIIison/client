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

## What isn't displayed isn't updated (#941)

`Source/Core/Element.cpp`, `Element::Update`: an element whose `display` is `none` updates its own
style and stops there; the elements in it aren't updated.

Why: a document that shows restyles every element in it whenever an inherited property or a
class above them changes, including the many that don't show: the rows a `data-if` hides, the
other pages' rows in the game options documents, closed menus. On a Settings page switch that
restyling was most of the style time (switching from Controls to Mods went from 9 to 4.8 ms).
Nothing in an element that isn't displayed is laid out or drawn, so nothing reads its style.

The elements in it keep their pending changes, which RmlUi marks on each element, so the frame
the element is displayed again they are updated before it's laid out and drawn.

## Hidden documents make their lists a few rows a frame (#946)

`Source/Core/DataViewDefault.cpp`, `DataViewFor::Update`: in a document that isn't visible, a
`data-for` makes its new rows only while the frame's time for them lasts (1.5 ms, and at least one
row a frame across all documents), and says it has more to make (`DataView::IsPending`).
`Source/Core/DataView.cpp`, `DataViews::Update`: a view with rows still to make is updated again on
every update until it has made them all. `Source/Core/Context.cpp`, `Context::Update`: each update
starts the frame's time. `Include/RmlUi/Core/Core.h`, `HiddenRowsPending`: whether the last update
left rows for later.

Why: the client loads the Settings pages ahead, while the main menu sits still, so the first visit
to a page doesn't wait for its document (Video took 450 ms in the game, Audio and Controls about
200 ms). Each game options document makes about 80 rows, about 145 ms in the game, so made at once
the menu would freeze instead. The client loads the next document only once the last one's rows
are made.

A document that shows makes all its rows at once, so it never draws a list half made: a page opened
before its rows are all made finishes them on the frame it opens.

## An element that leaves finds its views at once

`Source/Core/DataView.h` and `Source/Core/DataView.cpp`: `DataViews` keeps its views by element.
As released, `DataViews::OnElementRemove` walks every view of the data model for each element that
leaves.

Why: the client's pages share a data model and stay loaded, so closing RmlUi walked tens of thousands of
views for each of tens of thousands of elements. That took 6 to 9 seconds at the end of every game,
which a restart waited for.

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

## A change inside a layout boundary lays out only that box (#1097)

`Include/RmlUi/Core/Element.h` and `Source/Core/Element.cpp`: an element with the
`p2sr-layout-boundary` attribute is a layout boundary. `Element::DirtyLayout`: a change inside a
boundary (a text, an image, an element added or removed, a property that forces layout) marks that
boundary instead of the whole document; a change to the boundary itself, or outside every boundary,
marks the document as before. `Include/RmlUi/Core/ElementDocument.h` and
`Source/Core/ElementDocument.cpp`, `ElementDocument::UpdateLayout`: when the document isn't laid
out, each marked boundary is laid out alone, in the box the last layout gave it, and keeps its
place. `Source/Core/Layout/LayoutEngine.cpp`, `LayoutEngine::FormatElement`: takes that box.

Why: every board list scrolls through the whole board (#1097) by binding a window of rows again
as it scrolls. Each rebind changed a few texts and pictures, and laying out the chamber browser's
document for it took about 22 ms, a hitch on every window move. A board row is absolutely placed
with a fixed size, so its content can't move anything around it; laid out alone it costs a
fraction of a millisecond. The shared icon button tip (ui/icon_button.h) is one too.

Only a box whose size doesn't depend on what is in it may be a boundary: fixed width and height
(or set by its absolute place, or the room its parent has left), so laying it out alone gives what a
full layout would.

## Plugins hear class changes (#1793)

`Include/RmlUi/Core/Plugin.h`, `Source/Core/Plugin.cpp`, `Source/Core/PluginRegistry.h`,
`Source/Core/PluginRegistry.cpp` and `Source/Core/Element.cpp`, `Element::SetClass`: a plugin that
asks for `EVT_CLASS` is called with every class set on or removed from an element.

Why: every part of a screen that comes and goes is shown and hidden by one class, and
`src/ui/fold_motion.h` opens and closes the space it takes. Without the call each of them would
need an element of its own.

## An animation starts in its first frame (#1793)

`Source/Core/Element.cpp`, `Element::HandleAnimationProperty`: a keyframe animation without a delay
sets its first key's properties as it starts.

Why: an animation only moves once time has passed since it was started, so in the frame it starts
the element was drawn as if it had none. A list that fades in again with its new rows showed them
in full for that one frame, a flash before the fade.

## The last document to hide lets go of the focus (#1947)

`Source/Core/Context.cpp`, `Context::UnfocusDocument`: when the document that hides has the focus and no other one is
left to give it to, the context's root gets it.

Why: the context's root starts the list of those that had the focus, and what it leads to is the document that had it
last. So the focus stayed on the hidden document, though that was off the list. When the document showed
again, RmlUi saw no change of document and didn't put it back on that list. So the next screen that closed over it gave
the focus to nobody, and the keys of the one that showed did nothing until a click on it.

## Removed views leave the list in one walk (#2223)

`Source/Core/DataView.cpp`, `DataViews::Update`: the views of removed elements are taken out of the list of variables and
their views in one walk over it, not in one for each view.

Why: a page of Settings that needs other rows than the last one removes hundreds of views at once, and the list holds
every view of the document. Walking it for each took 5 to 9 ms of the page's one frame.

## Only the rows of a list that changed are read again (#2237)

`Include/RmlUi/Core/DataModelHandle.h` and `Source/Core/DataModel.cpp`, `DirtyRows`: marks a list dirty with which of its
rows changed. `Source/Core/DataView.cpp`, `DataViews::Update`: leaves out the views that show one row (`DataView::GetRow`,
from the expression's addresses) when it isn't one of them. Views that set attributes always run, as the element can have
changed the attribute itself: a text field whose value was refused goes back to the row's.

Why: a page of Settings has thousands of views. Dragging a slider changes one row, and every step ran all of them.
`UiListDefinition::take_rows` (src/ui/elements/ui_list.h) tells which rows changed.

## A document counts its layouts (#2297)

`Include/RmlUi/Core/ElementDocument.h` and `Source/Core/ElementDocument.cpp`, `P2srLayouts`: how often the document, or a
part of it, was laid out.

Why: a box on its way to a new size (`src/ui/size_motion.h`) has to know whether what is in it changed. Only then does it have
to be laid out in its own size again; before, it was in every frame.

## A flex box that fits its content is laid out once for its width (#2308)

`Source/Core/Layout/LayoutDetails.cpp`, `LayoutDetails::GetShrinkToFitWidth`: a flex container's width comes straight from
`FlexFormattingContext::GetMaxContentSize`.

Why: the container was formatted first and then asked for its width, which it works out with that same function, without
looking at the first pass. Every flex box in a flex box doubled the work once more. The HUD timer nests five of them, and one
layout of it took about 1 ms.

## A glyph has an empty pixel around it (#2430)

`Source/Core/FontEngineDefault/FontFaceLayer.cpp`, `Generate` and `GenerateTexture`: the box of a glyph without an effect, in
the texture and on the screen, is a pixel larger on each side than its picture.

Why: the box ended where the letter does. On a tilted panel its edge falls between the screen's pixels, so it cut the
outermost row of a letter off in steps, such as the top of an "e". Now that row fades out. Text that isn't tilted comes out
the same, pixel for pixel.
