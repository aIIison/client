#include "fold_row.h"

#include "length_motion.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StyleTypes.h>

namespace p2sr {
	namespace {
		const Rml::String folded_attribute{ "folded" };
		const Rml::String row_attribute{ "row" };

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
				else if( m_length.moving( ) )
					advance( );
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
				m_length.stay( 0.0f );

				if( m_folded ) {
					clip( );
					SetProperty( Rml::PropertyId::Height, Rml::Property( 0.0f, Rml::Unit::PX ) );
					return;
				}

				RemoveProperty( Rml::PropertyId::Height );
				RemoveProperty( Rml::PropertyId::OverflowY );
			}

			float height_inside( ) {
				Rml::Element* const row = GetFirstChild( );
				return row ? row->GetBox( ).GetSize( Rml::BoxArea::Margin ).y : 0.0f;
			}

			// tweens to the height of the row inside.
			void move( ) {
				clip( );
				m_length.stay( GetOffsetHeight( ) );
				m_length.go( m_folded ? 0.0f : height_inside( ) );
				advance( );
			}

			// unfolded, the row's own height counts again, and what opens from it may reach out of it.
			void advance( ) {
				// a note in the row that opens or closes meanwhile changes where it goes.
				if( !m_folded )
					m_length.aim( height_inside( ) );

				SetProperty( Rml::PropertyId::Height, Rml::Property( m_length.advance( ), Rml::Unit::PX ) );

				if( m_length.moving( ) ) {
					GetContext( )->RequestNextUpdate( 0.0 );
					return;
				}

				stay( );

				// opened at the end of the list, it would be out of sight below.
				if( !m_folded )
					ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
					                  Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
			}

			void clip( ) {
				SetProperty( Rml::PropertyId::OverflowY, Rml::Property( Rml::Style::Overflow::Hidden ) );
			}

			bool         m_folded{ };
			bool         m_changed{ };
			bool         m_replaced{ };  // it holds another row now
			LengthMotion m_length;       // its height, while it folds
		};
	}

	void register_fold_row_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< FoldRow >;
		Rml::Factory::RegisterElementInstancer( "fold-row", instancer );
	}
}
