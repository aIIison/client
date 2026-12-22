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
		if( below_top + height <= view_height - margin )
			return below_top;

		const float above_top = anchor_top - gap - height;
		if( above_top >= margin )
			return above_top;

		return std::max( view_height - margin - height, margin );
	}

	namespace {
		// a row made in this update has its place only in the next one.
		constexpr int updates_to_layout{ 2 };

		// a popup shows a little after its on attribute: it is measured in
		// the first update it has a size, for this many.
		constexpr int updates_to_show{ 8 };

		// a popup keeps this far from the screen's edges.
		constexpr float edge_margin_dp{ 12.0f };

		const Rml::String on_attribute{ "on" };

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

				if( Rml::Element* row = GetParentNode( ) )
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

				// back under the button while it opens, measured once laid out.
				// closing leaves it where it is, so it fades out in place.
				m_updates = HasAttribute( on_attribute ) ? updates_to_show : 0;
				// unseen until it is in its place, so it never jumps there.
				if( Rml::Element* popup = GetParentNode( ); popup && m_updates != 0 ) {
					popup->RemoveProperty( Rml::PropertyId::Top );
					popup->SetProperty( Rml::PropertyId::Visibility, Rml::Property( Rml::Style::Visibility::Hidden ) );
				}
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );
				if( m_updates == 0 )
					return;

				// laid out under the button once it has a size: not before the
				// next update, the one after it shows.
				--m_updates;
				Rml::Element* const popup  = GetParentNode( );
				Rml::Element* const anchor = popup ? popup->GetParentNode( ) : nullptr;
				Rml::Context* const screen = GetContext( );
				if( !popup )
					return;

				const bool sized = popup->GetBox( ).GetSize( Rml::BoxArea::Border ).y > 0.0f;
				if( m_updates > updates_to_show - updates_to_layout || ( !sized && m_updates != 0 ) )
					return;

				// shown where it is when it never got a size in time.
				m_updates = 0;
				popup->RemoveProperty( Rml::PropertyId::Visibility );
				if( !sized || !anchor || !screen )
					return;

				const float anchor_top    = anchor->GetAbsoluteOffset( Rml::BoxArea::Border ).y;
				const float anchor_bottom = anchor_top + anchor->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				const float below_top     = popup->GetAbsoluteOffset( Rml::BoxArea::Border ).y;
				const float height        = popup->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				const float margin        = edge_margin_dp * screen->GetDensityIndependentPixelRatio( );
				const float top           = popup_top( anchor_top, below_top, below_top - anchor_bottom, height,
				                                       static_cast< float >( screen->GetDimensions( ).y ), margin );
				if( top != below_top )
					popup->SetProperty( Rml::PropertyId::Top,
					                    Rml::Property( popup->GetOffsetTop( ) + top - below_top, Rml::Unit::PX ) );
			}

		private:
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
