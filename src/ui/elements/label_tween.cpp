#include "label_tween.h"

#include "keep_in_view.h"
#include "length_motion.h"

#include <RmlUi/Core/Context.h>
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
		constexpr float  motion_seconds{ 0.12f };
		const Rml::Tween motion{ Rml::Tween::Quadratic, Rml::Tween::Out };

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
				if( text != m_text )
					change_text( text );
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				// the new text's own width: the label tweens there.
				if( m_updates > 0 && --m_updates == 0 )
					m_width.go( static_cast< float >( Rml::ElementUtilities::GetStringWidth( m_label, m_text ) ) );

				if( m_width.moving( ) )
					advance( );
			}

		private:
			// at the end the text's width counts again.
			void advance( ) {
				const Rml::Property width{ m_width.advance( ), Rml::Unit::PX };

				if( !m_width.moving( ) ) {
					RemoveProperty( Rml::PropertyId::Width );
					return;
				}

				SetProperty( Rml::PropertyId::Width, width );
				GetContext( )->RequestNextUpdate( 0.0 );
			}

			void change_text( const Rml::String& text ) {
				// the width the old text had, held while the new one is laid out.
				const bool  had_text = !m_text.empty( ) && m_label;
				const float width    = had_text ? GetBox( ).GetSize( Rml::BoxArea::Content ).x : 0.0f;
				m_text               = text;

				// the first text makes the element it sits in.
				if( !m_label ) {
					m_label = AppendChild( GetOwnerDocument( )->CreateElement( "span" ) );
					m_label->SetProperty( Rml::PropertyId::Display, Rml::Property( Rml::Style::Display::InlineBlock ) );
				}

				m_label->SetInnerRML( Rml::StringUtilities::EncodeRml( text ) );

				// it fades in; a label still fading from the last change just shows.
				const Rml::Property opaque{ 1.0f, Rml::Unit::NUMBER };
				if( !m_label->Animate( "opacity", opaque, motion_seconds, motion, 1, false, 0.0f, &zero_opacity ) )
					m_label->SetProperty( Rml::PropertyId::Opacity, opaque );

				if( had_text ) {
					m_width.stay( width );
					SetProperty( Rml::PropertyId::Width, Rml::Property( width, Rml::Unit::PX ) );
					m_updates = updates_to_layout;
				}
			}

			inline static const Rml::Property zero_opacity{ 0.0f, Rml::Unit::NUMBER };

			Rml::String   m_text;
			Rml::Element* m_label{ };
			int           m_updates{ };
			LengthMotion  m_width{ motion_seconds };
		};
	}

	void register_label_tween_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< LabelTween >;
		Rml::Factory::RegisterElementInstancer( "label-tween", instancer );
	}
}
