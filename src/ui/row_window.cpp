#include "row_window.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

#include <algorithm>

namespace p2sr {
	namespace {
		class RowWindow final : public Rml::Element {
		public:
			explicit RowWindow( const Rml::String& tag )
			    : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );
				if( changed.count( "serial" ) )
					m_jump = true;
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );
				auto* list = GetParentNode( );
				if( !list || ( !m_jump && list->GetScrollTop( ) == m_top && list->GetClientHeight( ) == m_height ) )
					return;

				const int count    = GetAttribute< int >( "rows", 0 );
				const int capacity = GetAttribute< int >( "capacity", 0 );
				m_height           = list->GetClientHeight( );
				if( count <= 0 || capacity <= 0 || m_height <= 0 )
					return;
				// A new data-for list and the surrounding spacers have separate
				// layout passes. An existing list can jump immediately.
				if( count != m_count ) {
					m_count = count;
					m_wait  = 3;
				}
				if( m_jump && m_wait && --m_wait )
					return;
				const float pitch = list->GetScrollHeight( ) / static_cast< float >( count );
				if( m_jump ) {
					m_jump             = false;
					const int   row    = GetAttribute< int >( "index", 0 );
					const float centre = ( static_cast< float >( row ) + 0.5f ) * pitch;
					float       target = centre - m_height * 0.5f;
					if( HasAttribute( "nearest" ) )
						target = std::clamp( list->GetScrollTop( ), centre + pitch * 0.5f - std::max( m_height, pitch ), centre - pitch * 0.5f );
					list->ScrollTo( { 0.0f, std::max( 0.0f, target ) }, Rml::ScrollBehavior::Instant );
				}
				m_top = list->GetScrollTop( );
				// Keep spare rows on both sides so ordinary wheel steps need no rebinding.
				const int first   = GetAttribute< int >( "first", 0 );
				const int visible = static_cast< int >( m_top / pitch );
				const int end     = static_cast< int >( ( m_top + m_height ) / pitch ) + 1;
				if( ( first == 0 || visible >= first + 3 ) && ( first + capacity >= count || end <= first + capacity - 3 ) )
					return;
				const int next = std::clamp( ( visible + end - capacity ) / 2, 0, std::max( 0, count - capacity ) );
				if( next != first )
					DispatchEvent( "windowchange", { { "first", Rml::Variant( next ) } } );
			}

		private:
			int   m_wait{ };
			bool  m_jump{ };
			int   m_count{ };
			float m_top{ -1 };
			float m_height{ };
		};
	}

	void register_row_window_element( ) {
		static auto* const instancer = new Rml::ElementInstancerGeneric< RowWindow >;
		Rml::Factory::RegisterElementInstancer( "row-window", instancer );
	}
}
