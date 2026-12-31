#include "number_slider.h"

#include "commit_field.h"
#include "length_motion.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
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

		// the slider of the taken row around an element; null for none.
		Rml::Element* taken_slider( Rml::Element* element ) {
			Rml::Element* const row    = number_row( element );
			const bool          taken  = row && row->IsClassSet( "taken" );
			Rml::Element* const slider = taken ? row->QuerySelector( "number-slider" ) : nullptr;

			return slider && slider->IsVisible( true ) ? slider : nullptr;
		}

		// one listener for every document, in the capture phase: a turn it takes scrolls nothing.
		class SliderWheel final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				const Rml::Vector2f at{ event.GetParameter< float >( "mouse_x", 0.0f ),
				                        event.GetParameter< float >( "mouse_y", 0.0f ) };

				// a press: the wheel is the pressed row's from here.
				if( event.GetId( ) == Rml::EventId::Mousedown ) {
					m_scrolling = false;
					m_notches   = 0.0f;
					return;
				}

				// the middle button's scrolling.
				if( event.GetParameter< float >( "wheel_delta_y", 0.0f ) == 0.0f )
					return;

				// a page that scrolls under a still mouse scrolls on, whatever row comes by.
				Rml::Element* const slider = taken_slider( event.GetTargetElement( ) );
				if( !slider || ( m_scrolling && at == m_at ) ) {
					m_scrolling = true;
					m_at        = at;
					return;
				}

				turn( *slider, event );
			}

		private:
			// a step for each notch, up for away from the player. a fine wheel's parts of a notch add up to one.
			void turn( Rml::Element& slider, Rml::Event& event ) {
				event.StopPropagation( );
				m_scrolling = false;
				m_notches -= event.GetParameter< float >( "wheel_delta_y", 0.0f );

				const float whole = std::trunc( m_notches );
				if( whole == 0.0f )
					return;

				m_notches -= whole;
				slider.DispatchEvent(
				    "step", { { "direction", Rml::Variant( static_cast< int >( whole ) ) },
				              { "shift_key", Rml::Variant( event.GetParameter< bool >( "shift_key", false ) ) },
				              { "alt_key", Rml::Variant( event.GetParameter< bool >( "alt_key", false ) ) } } );
			}

			bool          m_scrolling{ };  // the wheel scrolls a page, with the mouse at m_at
			Rml::Vector2f m_at{ };
			float         m_notches{ };  // of the wheel, not a whole one yet
		};
	}

	void watch_slider_wheel( Rml::ElementDocument* document ) {
		static SliderWheel listener;

		if( !document )
			return;

		document->AddEventListener( Rml::EventId::Mousedown, &listener, true );
		document->AddEventListener( Rml::EventId::Mousescroll, &listener, true );
	}

	void register_number_slider_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< NumberSlider >;
		Rml::Factory::RegisterElementInstancer( "number-slider", instancer );
	}
}
