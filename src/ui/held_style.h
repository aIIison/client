#pragma once

#include <RmlUi/Core/Property.h>

#include <optional>
#include <utility>
#include <vector>

namespace Rml {
	class Element;
}

// properties a motion sets on an element for a while (fold_motion.h, size_motion.h), and what the element's own style
// attribute said about them, put back at the end.
namespace p2sr {
	class HeldStyle {
	public:
		void set( Rml::Element& element, Rml::PropertyId id, const Rml::Property& value );

		// the document's own style counts again.
		void restore( Rml::Element& element );

	private:
		std::vector< std::pair< Rml::PropertyId, std::optional< Rml::Property > > > m_own;
	};
}
