#include "rank_label.h"

#include "rank_colour.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StringUtilities.h>

#include <cstdlib>

namespace p2sr {
	namespace {
		const Rml::String rank_attribute{ "rank" };
		const Rml::String white_attribute{ "on-white" };

		// as every screen names the theme's files, from its own folder.
		const Rml::String trophy{ "<img src=\"../../theme/icons/trophy.tga\"/>" };

		// the place in "#12"; 0 for any other text.
		int place_in( const Rml::String& text ) {
			return !text.empty( ) && text[ 0 ] == '#' ? std::atoi( text.c_str( ) + 1 ) : 0;
		}

		class RankLabel final : public Rml::Element {
		public:
			explicit RankLabel( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( rank_attribute ) == 0 && changed.count( white_attribute ) == 0 )
					return;

				const Rml::String text     = GetAttribute< Rml::String >( rank_attribute, "" );
				const bool        on_white = HasAttribute( white_attribute );
				if( text != m_text || on_white != m_on_white )
					show( text, on_white );
			}

		private:
			void show( const Rml::String& text, bool on_white ) {
				m_text     = text;
				m_on_white = on_white;

				const int  place = place_in( text );
				const bool first = place == 1 && GetAttribute< Rml::String >( "trophy", "" ) != "none";
				SetInnerRML( first ? trophy : Rml::StringUtilities::EncodeRml( text ) );

				if( place <= 0 ) {
					RemoveProperty( Rml::PropertyId::Color );
					return;
				}

				// the text's colour, or the trophy's.
				const rgba_t        colour = rank_colour( place, on_white );
				const Rml::Property tint{ Rml::Colourb( colour.m_r, colour.m_g, colour.m_b ), Rml::Unit::COLOUR };
				SetProperty( Rml::PropertyId::Color, tint );

				if( first )
					GetFirstChild( )->SetProperty( Rml::PropertyId::ImageColor, tint );
			}

			Rml::String m_text;
			bool        m_on_white{ };
		};
	}

	void register_rank_label_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< RankLabel >;
		Rml::Factory::RegisterElementInstancer( "rank-label", instancer );
	}
}
