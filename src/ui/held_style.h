#pragma once

#include <RmlUi/Core/Property.h>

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
		// what the element's style attribute said about one, if it did.
		struct own_t {
			Rml::PropertyId m_id;
			bool            m_set;
			Rml::Property   m_value;
		};

		std::vector< own_t > m_own;
	};
}
