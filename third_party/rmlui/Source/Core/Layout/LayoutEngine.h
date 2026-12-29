#pragma once

#include "../../../Include/RmlUi/Core/Types.h"

namespace Rml {
class Box;
}

namespace Rml {

/**
    See the CSS glossary for terms used in the layout engine:
    https://www.w3.org/TR/css-display-3/#glossary
 */
class LayoutEngine {
public:
	/// Formats the contents for a root-level element, usually a document, or a replaced element with custom formatting.
	/// @param[in] element The element to lay out.
	/// @param[in] containing_block The size of the containing block.
	/// @param[in] override_initial_box p2sr patch (#1097): the box to lay the element out in, instead of one built from its style.
	static void FormatElement(Element* element, Vector2f containing_block, const Box* override_initial_box = nullptr);
};

} // namespace Rml
