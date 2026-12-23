#include "icon_button.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>

namespace p2sr {
	namespace {
		const Rml::String tip_attribute{ "tip" };
		const Rml::String tip_id{ "p2sr-icon-tip" };

		// the tip is a wide see-through strip that ends left of its button,
		// its label right-aligned in it (components.rcss): it starts this far
		// left of the button and ends this far left of the button's right.
		constexpr float reach_dp{ 400.0f };
		constexpr float gap_dp{ 40.0f };
		constexpr float ghost_gap_dp{ 30.0f };

		class IconButton;
		IconButton*                      g_owner{ };  // the button whose tip shows
		Rml::ObserverPtr< Rml::Element > g_tip;       // the tip that shows

		// a length set only when it changes: the tip's size is its own
		// layout, and its place none.
		void set_px( Rml::Element* element, Rml::PropertyId id, float value ) {
			const Rml::Property* now = element->GetLocalProperty( id );
			if( now && now->unit == Rml::Unit::PX && now->Get< float >( ) == value )
				return;

			element->SetProperty( id, Rml::Property( value, Rml::Unit::PX ) );
		}

		void hide_tip( ) {
			if( Rml::Element* tip = g_tip.get( ) )
				tip->SetClass( "shown", false );

			g_owner = nullptr;
		}

		// keeps the shown tip beside its button while a list under it scrolls.
		class TipScroll final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override;
		};

		TipScroll g_scroll;

		class IconButton final : public Rml::Element {
		public:
			explicit IconButton( const Rml::String& tag ) : Rml::Element( tag ) {
			}

			~IconButton( ) override {
				if( g_owner == this )
					hide_tip( );
			}

			// the tip beside this button, as wide as the strip reaches.
			void place( ) {
				Rml::Element* const tip      = g_tip.get( );
				Rml::Element* const document = GetOwnerDocument( );

				Rml::Context* const context = GetContext( );
				if( !tip || !document || !context )
					return;

				// the button in its document, in pixels.
				const float         dp = context->GetDensityIndependentPixelRatio( );
				const Rml::Vector2f at = GetAbsoluteOffset( Rml::BoxArea::Padding ) -
				                         document->GetAbsoluteOffset( Rml::BoxArea::Padding );
				const Rml::Vector2f size = GetBox( ).GetSize( Rml::BoxArea::Padding );
				const float         gap  = IsClassSet( "ghost" ) ? ghost_gap_dp : gap_dp;
				set_px( tip, Rml::PropertyId::Width, size.x + ( reach_dp - gap ) * dp );
				set_px( tip, Rml::PropertyId::Height, size.y );
				set_px( tip, Rml::PropertyId::Left, at.x - reach_dp * dp );
				set_px( tip, Rml::PropertyId::Top, at.y );
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				// the keyboard came to this button, or left it.
				if( changed.count( "class" ) != 0 && IsClassSet( "is-hover" ) != m_keyboard ) {
					m_keyboard = !m_keyboard;
					update( );
				}

				// its tip changed while it shows.
				else if( changed.count( tip_attribute ) != 0 && g_owner == this ) {
					show( );
				}
			}

			void OnPseudoClassChange( const Rml::String& pseudo_class, bool activate ) override {
				Rml::Element::OnPseudoClassChange( pseudo_class, activate );

				if( pseudo_class != "hover" || activate == m_pointer )
					return;

				m_pointer = activate;
				update( );
			}

		private:
			void update( ) {
				if( m_pointer || m_keyboard )
					show( );
				else if( g_owner == this )
					hide_tip( );
			}

			// the document's tip: made the first time a button there shows it.
			Rml::Element* document_tip( ) {
				Rml::ElementDocument* const document = GetOwnerDocument( );
				if( !document )
					return nullptr;

				// has an earlier button made it?
				for( int child = 0; child < document->GetNumChildren( ); ++child ) {
					if( Rml::Element* tip = document->GetChild( child ); tip->GetId( ) == tip_id )
						return tip;
				}

				Rml::ElementPtr tip = document->CreateElement( "div" );
				tip->SetId( tip_id );
				tip->SetClass( "icon-tip", true );

				// its label's changes lay out only the tip.
				tip->SetAttribute( "p2sr-layout-boundary", 1 );

				Rml::ElementPtr label = document->CreateElement( "span" );
				label->AppendChild( document->CreateTextNode( "" ) );
				tip->AppendChild( std::move( label ) );

				// it follows its button when a list under it scrolls.
				document->AddEventListener( Rml::EventId::Scroll, &g_scroll );

				return document->AppendChild( std::move( tip ) );
			}

			void show( ) {
				Rml::Element* const tip = document_tip( );
				if( !tip )
					return;

				// another document's tip gives way to this one.
				if( g_tip.get( ) && g_tip.get( ) != tip )
					g_tip->SetClass( "shown", false );

				g_owner = this;
				g_tip   = tip->GetObserverPtr( );

				// this button's text, set only when it is another.
				const Rml::String   text  = GetAttribute< Rml::String >( tip_attribute, "" );
				Rml::Element* const label = tip->GetFirstChild( );

				auto* const shown = rmlui_dynamic_cast< Rml::ElementText* >( label ? label->GetFirstChild( )
				                                                                   : nullptr );
				if( shown && shown->GetText( ) != text )
					shown->SetText( text );

				tip->SetClass( "ghost", IsClassSet( "ghost" ) );

				// the pointer's tip waits a moment; the keyboard's shows at once.
				tip->SetClass( "at-once", m_keyboard );
				place( );
				tip->SetClass( "shown", !text.empty( ) );
			}

			// whether the pointer and the keyboard are on this button.
			bool m_pointer{ };
			bool m_keyboard{ };
		};

		void TipScroll::ProcessEvent( Rml::Event& ) {
			if( g_owner )
				g_owner->place( );
		}
	}

	void register_icon_button_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< IconButton >;
		Rml::Factory::RegisterElementInstancer( "icon-button", instancer );
	}
}
