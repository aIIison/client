#include "keep_in_view.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>

#include <algorithm>

namespace p2sr {
	float popup_top( float anchor_top, float below_top, float gap, float height, float view_height,
	                 float margin ) noexcept {
		// under the button.
		if( below_top + height <= view_height - margin )
			return below_top;

		// above the button.
		const float above_top = anchor_top - gap - height;
		if( above_top >= margin )
			return above_top;

		// neither: over it.
		return std::max( view_height - margin - height, margin );
	}

	float popup_left( float x, float width, float view_width, float margin ) noexcept {
		return std::max( std::min( x, view_width - margin - width ), margin );
	}

	namespace {
		// a popup shows a little after its on attribute: it is measured in
		// the first update it has a size, for this many.
		constexpr int updates_to_show{ 8 };

		// a popup keeps this far from the screen's edges.
		constexpr float edge_margin_dp{ 12.0f };

		const Rml::String on_attribute{ "on" };
		const Rml::String x_attribute{ "x" };

		class KeepInView final : public Rml::Element {
		public:
			explicit KeepInView( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( on_attribute ) != 0 )
					m_updates = HasAttribute( on_attribute ) ? updates_to_layout : 0;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( m_updates == 0 || --m_updates != 0 )
					return;

				// in a table it sits in a cell, which is less than the row.
				Rml::Element* row = Closest( ".table-row" );
				if( !row )
					row = GetParentNode( );

				if( row )
					row->ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
					                       Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
			}

		private:
			int m_updates{ };
		};

		class KeepOnScreen final : public Rml::Element {
		public:
			explicit KeepOnScreen( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( on_attribute ) == 0 )
					return;

				// opening waits for the layout; closing leaves the popup where it
				// is, so it fades out in place.
				m_updates = HasAttribute( on_attribute ) ? updates_to_show : 0;

				// back under the button to be measured there, and unseen until
				// it is in its place, so it never jumps.
				if( Rml::Element* popup = GetParentNode( ); popup && m_updates != 0 ) {
					popup->RemoveProperty( Rml::PropertyId::Top );
					popup->RemoveProperty( Rml::PropertyId::Left );
					popup->SetProperty( Rml::PropertyId::Visibility, Rml::Property( Rml::Style::Visibility::Hidden ) );
				}
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( m_updates == 0 )
					return;

				--m_updates;

				Rml::Element* const popup = GetParentNode( );
				if( !popup )
					return;

				// it has no size before the next update; the one after that shows it.
				const bool sized = popup->GetBox( ).GetSize( Rml::BoxArea::Border ).y > 0.0f;
				if( m_updates > updates_to_show - updates_to_layout || ( !sized && m_updates != 0 ) )
					return;

				// shown where it is when it never got a size in time.
				m_updates = 0;
				popup->RemoveProperty( Rml::PropertyId::Visibility );

				if( sized )
					place( *popup );
			}

		private:
			// moves the popup, laid out under its button, to where it fits.
			void place( Rml::Element& popup ) {
				Rml::Element* const anchor = popup.GetParentNode( );
				Rml::Context* const screen = GetContext( );
				if( !anchor || !screen )
					return;

				// both on the screen, in pixels.
				const float anchor_top    = anchor->GetAbsoluteOffset( Rml::BoxArea::Border ).y;
				const float anchor_bottom = anchor_top + anchor->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				const float below_top     = popup.GetAbsoluteOffset( Rml::BoxArea::Border ).y;
				const float height        = popup.GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				const float view_height   = static_cast< float >( screen->GetDimensions( ).y );
				const float margin        = edge_margin_dp * screen->GetDensityIndependentPixelRatio( );

				// set only when it moves.
				const float top = popup_top( anchor_top, below_top, below_top - anchor_bottom, height, view_height,
				                             margin );
				if( top != below_top )
					popup.SetProperty( Rml::PropertyId::Top,
					                   Rml::Property( popup.GetOffsetTop( ) + top - below_top, Rml::Unit::PX ) );

				// across, where it was opened.
				const float x = GetAttribute< float >( x_attribute, -1.0f );
				if( x < 0.0f )
					return;

				const float width = popup.GetBox( ).GetSize( Rml::BoxArea::Border ).x;
				const float left  = popup_left( x, width, static_cast< float >( screen->GetDimensions( ).x ), margin );
				const float shift = left - popup.GetAbsoluteOffset( Rml::BoxArea::Border ).x;
				popup.SetProperty( Rml::PropertyId::Left,
				                   Rml::Property( popup.GetOffsetLeft( ) + shift, Rml::Unit::PX ) );
			}

			int m_updates{ };
		};
	}

	void register_keep_in_view_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< KeepInView >;
		static auto* const on_screen = new Rml::ElementInstancerGeneric< KeepOnScreen >;
		Rml::Factory::RegisterElementInstancer( "keep-in-view", instancer );
		Rml::Factory::RegisterElementInstancer( "keep-on-screen", on_screen );
	}
}
