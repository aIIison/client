#include "number_slider.h"

#include "length_motion.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		const Rml::String fill_class{ "slider-fill" };
		const Rml::String knob_class{ "slider-knob" };

		// as long as a toggle's knob takes.
		constexpr double glide_seconds{ 0.12 };

		// the mouse's moves and the wheel come as events only: RmlUi has no default action for them.
		class NumberSlider final : public Rml::Element, private Rml::EventListener {
		public:
			explicit NumberSlider( const Rml::String& tag ) : Rml::Element( tag ) {
				AddEventListener( Rml::EventId::Mousemove, this );
				AddEventListener( Rml::EventId::Mouseout, this );
				AddEventListener( Rml::EventId::Mousescroll, this );
			}

		protected:
			void ProcessEvent( Rml::Event& event ) override {
				switch( event.GetId( ) ) {
				case Rml::EventId::Mousemove:
					m_pointed = true;
					break;

				case Rml::EventId::Mouseout:
					m_pointed = false;
					m_notches = 0.0f;
					break;

				case Rml::EventId::Mousescroll:
					// a page that scrolls under a still mouse scrolls on, whatever slider comes by.
					if( m_pointed )
						turn( event );

					break;

				default:
					break;
				}
			}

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

			// a step for each notch, up for away from the player. a fine wheel's parts of a notch add up to one.
			void turn( Rml::Event& event ) {
				const float turned = event.GetParameter< float >( "wheel_delta_y", 0.0f );
				if( turned == 0.0f )
					return;

				event.StopPropagation( );
				m_notches -= turned;

				const float whole = std::trunc( m_notches );
				if( whole == 0.0f )
					return;

				m_notches -= whole;
				DispatchEvent( "step",
				               { { "direction", Rml::Variant( static_cast< int >( whole ) ) },
				                 { "shift_key", Rml::Variant( event.GetParameter< bool >( "shift_key", false ) ) },
				                 { "alt_key", Rml::Variant( event.GetParameter< bool >( "alt_key", false ) ) } } );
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
			bool         m_placed{ };   // it was shown before
			bool         m_pointed{ };  // the mouse moved on it, and hasn't left
			float        m_notches{ };  // of the wheel, not a whole one yet
		};
	}

	void register_number_slider_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< NumberSlider >;
		Rml::Factory::RegisterElementInstancer( "number-slider", instancer );
	}
}
