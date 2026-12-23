#include "label_tween.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/Tween.h>

namespace p2sr {
	namespace {
		// the theme's fast motion (theme/components.rcss).
		constexpr float motion_seconds{ 0.12f };

		// a text set in this update has its width only in the next one.
		constexpr int updates_to_layout{ 2 };

		const Rml::String text_attribute{ "text" };

		class LabelTween final : public Rml::Element {
		public:
			explicit LabelTween( const Rml::String& tag ) : Rml::Element( tag ) {
				// the label is as wide as its text, unless a tween holds it;
				// the text is measured by its font.
				SetProperty( Rml::PropertyId::Display, Rml::Property( Rml::Style::Display::InlineBlock ) );
				SetProperty( Rml::PropertyId::WhiteSpace, Rml::Property( Rml::Style::WhiteSpace::Nowrap ) );
				SetProperty( Rml::PropertyId::OverflowX, Rml::Property( Rml::Style::Overflow::Hidden ) );
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( text_attribute ) == 0 )
					return;

				const Rml::String text = GetAttribute< Rml::String >( text_attribute, "" );
				if( text == m_text )
					return;

				// the width the old text had, held while the new one is laid out.
				const bool  had_text = !m_text.empty( ) && m_label;
				const float width    = had_text ? GetBox( ).GetSize( Rml::BoxArea::Content ).x : 0.0f;
				m_text               = text;

				if( !m_label ) {
					m_label = AppendChild( GetOwnerDocument( )->CreateElement( "span" ) );
					m_label->SetProperty( Rml::PropertyId::Display, Rml::Property( Rml::Style::Display::InlineBlock ) );
				}

				m_label->SetInnerRML( Rml::StringUtilities::EncodeRml( text ) );

				// a label still fading from the last change just shows.
				if( !m_label->Animate( "opacity", Rml::Property( 1.0f, Rml::Unit::NUMBER ), motion_seconds,
				                       Rml::Tween{ Rml::Tween::Quadratic, Rml::Tween::Out }, 1, false, 0.0f,
				                       &zero_opacity ) )
					m_label->SetProperty( Rml::PropertyId::Opacity, Rml::Property( 1.0f, Rml::Unit::NUMBER ) );

				if( had_text ) {
					SetProperty( Rml::PropertyId::Width, Rml::Property( width, Rml::Unit::PX ) );
					m_updates = updates_to_layout;
				}
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( m_updates == 0 || --m_updates != 0 || !m_label )
					return;

				// the new text's own width: the label tweens there.
				const float target = static_cast< float >( Rml::ElementUtilities::GetStringWidth( m_label, m_text ) );
				const Rml::Property width{ target, Rml::Unit::PX };
				if( !Animate( "width", width, motion_seconds, Rml::Tween{ Rml::Tween::Quadratic, Rml::Tween::Out } ) )
					SetProperty( Rml::PropertyId::Width, width );
			}

		private:
			inline static const Rml::Property zero_opacity{ 0.0f, Rml::Unit::NUMBER };

			Rml::String   m_text;
			Rml::Element* m_label{ };
			int           m_updates{ };
		};
	}

	void register_label_tween_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< LabelTween >;
		Rml::Factory::RegisterElementInstancer( "label-tween", instancer );
	}
}
