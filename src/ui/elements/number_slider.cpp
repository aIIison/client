#include "number_slider.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/Tween.h>

#include <algorithm>

namespace p2sr {
	namespace {
		const Rml::String fill_class{ "slider-fill" };
		const Rml::String knob_class{ "slider-knob" };

		// as long as a toggle's knob takes.
		constexpr float  glide_seconds{ 0.12f };
		const Rml::Tween glide_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };

		class NumberSlider final : public Rml::Element {
		public:
			explicit NumberSlider( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				m_changed = m_changed || changed.count( "value" ) != 0 || changed.count( "minimum" ) != 0 ||
				            changed.count( "maximum" ) != 0;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( !m_changed )
					return;

				m_changed = false;
				place( share( ) );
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
			// where the value is between the ends, 0 to 1.
			float share( ) const {
				const float minimum = GetAttribute< float >( "minimum", 0.0f );
				const float maximum = GetAttribute< float >( "maximum", 1.0f );
				const float value   = GetAttribute< float >( "value", 0.0f );

				return maximum > minimum ? std::clamp( ( value - minimum ) / ( maximum - minimum ), 0.0f, 1.0f ) : 0.0f;
			}

			// the value under the mouse, to the model.
			void slide( Rml::Event& event ) {
				const float width = GetClientWidth( );
				if( width <= 0.0f )
					return;

				const float minimum = GetAttribute< float >( "minimum", 0.0f );
				const float maximum = GetAttribute< float >( "maximum", 1.0f );
				const float along   = event.GetParameter< float >( "mouse_x", 0.0f ) - GetAbsoluteLeft( );
				const float at      = std::clamp( along / width, 0.0f, 1.0f );

				DispatchEvent( "slide", { { "value", Rml::Variant( minimum + at * ( maximum - minimum ) ) } } );
			}

			void place( float at ) {
				for( int index = 0; index < GetNumChildren( ); ++index ) {
					Rml::Element& part = *GetChild( index );

					if( part.IsClassSet( fill_class ) )
						move( part, Rml::PropertyId::Width, at );
					else if( part.IsClassSet( knob_class ) )
						move( part, Rml::PropertyId::Left, at );
				}
			}

			// a slider that just showed is where it belongs at once.
			void move( Rml::Element& part, Rml::PropertyId id, float at ) {
				const Rml::Property place( at * 100.0f, Rml::Unit::PERCENT );

				if( m_dragging || !m_placed || !IsVisible( true ) )
					part.SetProperty( id, place );
				else
					part.Animate( id, place, glide_seconds, glide_tween );

				m_placed = m_placed || part.IsClassSet( knob_class );
			}

			bool m_changed{ };
			bool m_dragging{ };
			bool m_placed{ };  // the knob had a place before
		};
	}

	void register_number_slider_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< NumberSlider >;
		Rml::Factory::RegisterElementInstancer( "number-slider", instancer );
	}
}
