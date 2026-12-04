#include "keep_in_view.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

namespace p2sr {
	namespace {
		// a row made in this update has its place only in the next one.
		constexpr int updates_to_layout{ 2 };

		class KeepInView final : public Rml::Element {
		public:
			explicit KeepInView( const Rml::String& tag )
			    : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );
				if( changed.count( "on" ) != 0 )
					m_updates = HasAttribute( "on" ) ? updates_to_layout : 0;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );
				if( m_updates == 0 || --m_updates != 0 )
					return;

				if( Rml::Element* row = GetParentNode( ) )
					row->ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest, Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
			}

		private:
			int m_updates{ };
		};
	}

	void register_keep_in_view_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< KeepInView >;
		Rml::Factory::RegisterElementInstancer( "keep-in-view", instancer );
	}
}
