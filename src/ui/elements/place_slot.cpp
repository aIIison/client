#include "place_slot.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/Tween.h>

#include <cmath>

namespace p2sr {
	namespace {
		const Rml::String on_attribute{ "on" };
		const Rml::String editor_id{ "place-editor" };

		// as long as a toast's slot takes to open.
		constexpr float  fold_seconds{ 0.2f };
		const Rml::Tween fold_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };
		constexpr float  settled_px{ 0.5f };

		bool differs( float a, float b ) noexcept {
			return std::fabs( a - b ) > settled_px;
		}

		class PlaceSlot final : public Rml::Element {
		public:
			explicit PlaceSlot( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( on_attribute ) == 0 )
					return;

				m_on     = HasAttribute( on_attribute );
				m_active = true;
				m_target = -1.0f;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( !m_active )
					return;

				Rml::ElementDocument* const document = GetOwnerDocument( );
				Rml::Element* const         editor   = document ? document->GetElementById( editor_id ) : nullptr;

				Rml::Element* const body = editor ? editor->GetFirstChild( ) : nullptr;
				if( !body ) {
					m_active = false;
					return;
				}

				// the hidden copy of a row (a game page lists its rows twice)
				// makes no room and leaves the editor to the one shown.
				const bool  shown  = IsVisible( true );
				const float wanted = m_on && shown ? body->GetBox( ).GetSize( Rml::BoxArea::Margin ).y : 0.0f;
				if( differs( wanted, m_target ) ) {
					// grown (opened, a place picked, the map search): the list
					// scrolls until all of it shows, once it is laid out there.
					m_reveal = wanted > m_target && m_target >= 0.0f ? 1 : wanted > 0.0f ? 2 : 0;
					m_target = wanted;
					Animate( Rml::PropertyId::Height, Rml::Property( wanted, Rml::Unit::PX ), fold_seconds, fold_tween,
					         1, false );
				}
				else if( m_reveal > 0 && --m_reveal == 0 ) {
					body->ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
					                        Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
				}

				// the editor lies on the open slot, or folds with the closing
				// one while it fades out.
				const float height = GetBox( ).GetSize( Rml::BoxArea::Border ).y;

				if( shown && ( m_on || editor->IsClassSet( "hidden" ) ) ) {
					const Rml::Vector2f at    = GetAbsoluteOffset( Rml::BoxArea::Border );
					const Rml::Vector2f where = editor->GetAbsoluteOffset( Rml::BoxArea::Border );
					const float         width = GetBox( ).GetSize( Rml::BoxArea::Border ).x;

					if( differs( at.y, where.y ) )
						editor->SetProperty( Rml::PropertyId::Top,
						                     Rml::Property( editor->GetOffsetTop( ) + at.y - where.y, Rml::Unit::PX ) );

					if( differs( at.x, where.x ) )
						editor->SetProperty(
						    Rml::PropertyId::Left,
						    Rml::Property( editor->GetOffsetLeft( ) + at.x - where.x, Rml::Unit::PX ) );

					if( differs( width, editor->GetBox( ).GetSize( Rml::BoxArea::Border ).x ) )
						editor->SetProperty( Rml::PropertyId::Width, Rml::Property( width, Rml::Unit::PX ) );

					if( differs( height, editor->GetBox( ).GetSize( Rml::BoxArea::Border ).y ) )
						editor->SetProperty( Rml::PropertyId::Height, Rml::Property( height, Rml::Unit::PX ) );
				}

				// folded away: nothing more to do until it opens again.
				if( !m_on && !differs( height, 0.0f ) && !differs( m_target, 0.0f ) )
					m_active = false;
			}

		private:
			bool  m_on{ };
			bool  m_active{ };
			float m_target{ };
			int   m_reveal{ };  // updates until the grown editor is scrolled into view
		};
	}

	void register_place_slot_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< PlaceSlot >;
		Rml::Factory::RegisterElementInstancer( "place-slot", instancer );
	}
}
