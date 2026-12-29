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

		// two lengths closer than this are the same.
		constexpr float settled_px{ 0.5f };

		bool differs( float a, float b ) noexcept {
			return std::fabs( a - b ) > settled_px;
		}

		void set_length( Rml::Element& element, Rml::PropertyId id, float pixels ) {
			element.SetProperty( id, Rml::Property( pixels, Rml::Unit::PX ) );
		}

		// how many updates after its height changed the editor is scrolled
		// into view: the slot has to be laid out there first.
		int updates_to_reveal( float wanted, float target ) noexcept {
			// grown while open: a place picked, the map search.
			if( wanted > target && target >= 0.0f )
				return 1;

			// just opened; a slot that folds away reveals nothing.
			return wanted > 0.0f ? 2 : 0;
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

				// the next update sees a new target height, whatever it is.
				m_on     = HasAttribute( on_attribute );
				m_active = true;
				m_target = -1.0f;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( !m_active )
					return;

				// without an editor in the document there is nothing to hold.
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
				fold( wanted, *body );

				// the editor lies on the open slot, or folds with the closing
				// one while it fades out.
				if( shown && ( m_on || editor->IsClassSet( "hidden" ) ) )
					hold( *editor );

				// folded away: nothing more to do until it opens again.
				const float height = GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				if( !m_on && !differs( height, 0.0f ) && !differs( m_target, 0.0f ) )
					m_active = false;
			}

		private:
			// tweens the slot to a new height; once it is there, the list scrolls until all of the editor shows.
			void fold( float wanted, Rml::Element& body ) {
				if( differs( wanted, m_target ) ) {
					m_reveal = updates_to_reveal( wanted, m_target );
					m_target = wanted;
					Animate( Rml::PropertyId::Height, Rml::Property( wanted, Rml::Unit::PX ), fold_seconds, fold_tween,
					         1, false );
				}
				else if( m_reveal > 0 && --m_reveal == 0 ) {
					body.ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
					                       Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
				}
			}

			// puts the editor on top of the slot, as wide and as tall as it is now.
			void hold( Rml::Element& editor ) {
				// where both are on the screen.
				const Rml::Vector2f at        = GetAbsoluteOffset( Rml::BoxArea::Border );
				const Rml::Vector2f size      = GetBox( ).GetSize( Rml::BoxArea::Border );
				const Rml::Vector2f editor_at = editor.GetAbsoluteOffset( Rml::BoxArea::Border );

				// only what differs is set.
				if( differs( at.y, editor_at.y ) )
					set_length( editor, Rml::PropertyId::Top, editor.GetOffsetTop( ) + at.y - editor_at.y );

				if( differs( at.x, editor_at.x ) )
					set_length( editor, Rml::PropertyId::Left, editor.GetOffsetLeft( ) + at.x - editor_at.x );

				if( differs( size.x, editor.GetBox( ).GetSize( Rml::BoxArea::Border ).x ) )
					set_length( editor, Rml::PropertyId::Width, size.x );

				if( differs( size.y, editor.GetBox( ).GetSize( Rml::BoxArea::Border ).y ) )
					set_length( editor, Rml::PropertyId::Height, size.y );
			}

			bool  m_on{ };      // the on attribute is there
			bool  m_active{ };  // something may still move
			float m_target{ };  // the height the slot tweens to; -1 until the next update sets it
			int   m_reveal{ };  // updates until the grown editor is scrolled into view
		};
	}

	void register_place_slot_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< PlaceSlot >;
		Rml::Factory::RegisterElementInstancer( "place-slot", instancer );
	}
}
