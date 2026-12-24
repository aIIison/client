#include "number_slider.h"

#include "length_motion.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>

#include <algorithm>

namespace p2sr {
	namespace {
		const Rml::String fill_class{ "slider-fill" };
		const Rml::String knob_class{ "slider-knob" };

		// as long as a toggle's knob takes.
		constexpr double glide_seconds{ 0.12 };

		class NumberSlider final : public Rml::Element {
		public:
			explicit NumberSlider( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				m_changed = m_changed || changed.count( "place" ) != 0;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( m_changed )
					move( std::clamp( GetAttribute< float >( "place", 0.0f ), 0.0f, 1.0f ) );
				else if( m_at.moving( ) )
					show( );
			}

			void ProcessDefaultAction( Rml::Event& event ) override {
				Rml::Element::ProcessDefaultAction( event );

				switch( event.GetId( ) ) {
				case Rml::EventId::Mousedown:
					if( event.GetParameter< int >( "button", 0 ) == 0 )
						slide( event );

					break;

				case Rml::EventId::Dragstart:
					m_dragging = true;
					break;

				case Rml::EventId::Drag:
					slide( event );
					break;

				case Rml::EventId::Dragend:
					m_dragging = false;
					break;

				default:
					break;
				}
			}

		private:
			// the place under the mouse, 0 to 1, to the model.
			void slide( Rml::Event& event ) {
				const float width = GetClientWidth( );
				if( width <= 0.0f )
					return;

				const float along = event.GetParameter< float >( "mouse_x", 0.0f ) - GetAbsoluteLeft( );
				DispatchEvent( "slide", { { "place", Rml::Variant( std::clamp( along / width, 0.0f, 1.0f ) ) } } );
			}

			// a slider that just showed is where it belongs at once, and one that is dragged stays under the mouse.
			void move( float at ) {
				m_changed = false;

				if( m_dragging || !m_placed || !IsVisible( true ) )
					m_at.stay( at );
				else
					m_at.go( at );

				m_placed = true;
				show( );
			}

			void show( ) {
				const Rml::Property at( m_at.advance( ) * 100.0f, Rml::Unit::PERCENT );

				for( int index = 0; index < GetNumChildren( ); ++index ) {
					Rml::Element& part = *GetChild( index );

					if( part.IsClassSet( fill_class ) )
						part.SetProperty( Rml::PropertyId::Width, at );
					else if( part.IsClassSet( knob_class ) )
						part.SetProperty( Rml::PropertyId::Left, at );
				}

				if( m_at.moving( ) )
					GetContext( )->RequestNextUpdate( 0.0 );
			}

			LengthMotion m_at{ glide_seconds };  // the knob's place, 0 to 1
			bool         m_changed{ };
			bool         m_dragging{ };
			bool         m_placed{ };  // it was shown before
		};
	}

	void register_number_slider_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< NumberSlider >;
		Rml::Factory::RegisterElementInstancer( "number-slider", instancer );
	}
}
