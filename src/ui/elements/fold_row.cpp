#include "fold_row.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StyleTypes.h>
#include <RmlUi/Core/Tween.h>

#include <cmath>

namespace p2sr {
	namespace {
		const Rml::String folded_attribute{ "folded" };
		const Rml::String row_attribute{ "row" };

		// as long as a place slot takes to open.
		constexpr float  fold_seconds{ 0.2f };
		const Rml::Tween fold_tween{ Rml::Tween::Quadratic, Rml::Tween::Out };

		// two lengths closer than this are the same.
		constexpr float settled_px{ 0.5f };

		class FoldRow final : public Rml::Element {
		public:
			explicit FoldRow( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				m_replaced = m_replaced || changed.count( row_attribute ) != 0;
				m_changed  = m_changed || m_replaced || changed.count( folded_attribute ) != 0;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( m_changed )
					follow( );
				else if( m_moving )
					settle( );
			}

		private:
			void follow( ) {
				const bool folded  = HasAttribute( folded_attribute );
				const bool instant = m_replaced || !IsVisible( true );
				const bool same    = folded == m_folded;

				m_changed  = false;
				m_replaced = false;
				m_folded   = folded;

				if( instant )
					stay( );
				else if( !same )
					move( );
			}

			// as tall as the row is, or gone, without a tween.
			void stay( ) {
				m_moving = false;

				if( m_folded ) {
					clip( );
					SetProperty( Rml::PropertyId::Height, Rml::Property( 0.0f, Rml::Unit::PX ) );
					return;
				}

				RemoveProperty( Rml::PropertyId::Height );
				RemoveProperty( Rml::PropertyId::OverflowY );
			}

			// tweens to the height of the row inside.
			void move( ) {
				Rml::Element* row    = GetFirstChild( );
				const float   height = row ? row->GetBox( ).GetSize( Rml::BoxArea::Margin ).y : 0.0f;

				m_target = m_folded ? 0.0f : height;
				m_moving = true;

				clip( );
				SetProperty( Rml::PropertyId::Height, Rml::Property( GetOffsetHeight( ), Rml::Unit::PX ) );
				Animate( Rml::PropertyId::Height, Rml::Property( m_target, Rml::Unit::PX ), fold_seconds, fold_tween );
			}

			// unfolded, the row's own height counts again, and what opens from it may reach out of it.
			void settle( ) {
				if( std::fabs( GetOffsetHeight( ) - m_target ) > settled_px )
					return;

				stay( );

				// opened at the end of the list, it would be out of sight below.
				if( !m_folded )
					ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
					                  Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
			}

			void clip( ) {
				SetProperty( Rml::PropertyId::OverflowY, Rml::Property( Rml::Style::Overflow::Hidden ) );
			}

			bool  m_folded{ };
			bool  m_changed{ };
			bool  m_replaced{ };  // it holds another row now
			bool  m_moving{ };
			float m_target{ };  // the height it tweens to
		};
	}

	void register_fold_row_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< FoldRow >;
		Rml::Factory::RegisterElementInstancer( "fold-row", instancer );
	}
}
