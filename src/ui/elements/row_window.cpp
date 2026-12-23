#include "row_window.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

#include <algorithm>

namespace p2sr {
	namespace {
		class RowWindow final : public Rml::Element {
		public:
			explicit RowWindow( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( "serial" ) )
					m_jump = true;

				// a list that grew or shrank under a still view binds its
				// window again (a board's next page).
				if( changed.count( "rows" ) || changed.count( "pitch" ) ) {
					size_rows( );
					m_top = -1;
				}
			}

		private:
			// the box after this one is as tall as every row: set only when
			// the count changes, since its height lays the document out.
			void size_rows( ) {
				Rml::Element* const rows  = GetNextSibling( );
				const float         count = static_cast< float >( std::max( 0, GetAttribute< int >( "rows", 0 ) ) );

				if( rows )
					rows->SetProperty( Rml::PropertyId::Height,
					                   Rml::Property( count * GetAttribute< float >( "pitch", 0.0f ), Rml::Unit::DP ) );
			}

		protected:
			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );
				auto* list = GetParentNode( );
				if( !list || ( !m_jump && !m_chasing && list->GetScrollTop( ) == m_top &&
				               list->GetClientHeight( ) == m_height ) )
					return;

				const int count    = GetAttribute< int >( "rows", 0 );
				const int capacity = GetAttribute< int >( "capacity", 0 );

				m_height = list->GetClientHeight( );
				if( count <= 0 || capacity <= 0 || m_height <= 0 )
					return;

				// A new data-for list and the box its rows sit in have separate
				// layout passes, so the pitch is read once both are done. An
				// existing list can jump immediately.
				if( count != m_count ) {
					m_count = count;
					m_wait  = 3;
				}

				if( m_wait && --m_wait )
					return;

				const float pitch = list->GetScrollHeight( ) / static_cast< float >( count );

				if( m_jump ) {
					m_jump             = false;
					const int   row    = GetAttribute< int >( "index", 0 );
					const float centre = ( static_cast< float >( row ) + 0.5f ) * pitch;
					float       target = centre - m_height * 0.5f;

					if( HasAttribute( "nearest" ) )
						target = std::clamp( list->GetScrollTop( ), centre + pitch * 0.5f - std::max( m_height, pitch ),
						                     centre - pitch * 0.5f );

					list->ScrollTo( { 0.0f, std::max( 0.0f, target ) }, Rml::ScrollBehavior::Instant );
				}

				m_top             = list->GetScrollTop( );
				const int first   = GetAttribute< int >( "first", 0 );
				const int visible = static_cast< int >( m_top / pitch );
				const int end     = static_cast< int >( ( m_top + m_height ) / pitch ) + 1;
				const int next    = row_window_first( count, capacity, first, visible, end );

				// the window slides a few rows a frame: it keeps asking until
				// it is centred on the view.
				m_chasing = next != row_window_first( count, capacity, next, visible, end );

				if( next != first )
					DispatchEvent( "windowchange", { { "first", Rml::Variant( next ) } } );
			}

		private:
			int   m_wait{ };
			bool  m_jump{ };
			bool  m_chasing{ };
			int   m_count{ };
			float m_top{ -1 };
			float m_height{ };
		};
	}

	std::int32_t row_window_first( std::int32_t count, std::int32_t capacity, std::int32_t first, std::int32_t visible,
	                               std::int32_t end ) noexcept {
		if( count <= 0 || capacity <= 0 )
			return 0;

		const std::int32_t centred = std::clamp( ( visible + end - capacity ) / 2, 0, std::max( 0, count - capacity ) );

		// a view the window no longer covers at all (a drag of the scrollbar,
		// a jump) binds the window there at once.
		if( end <= first || visible >= first + capacity )
			return centred;

		return std::clamp( centred, first - row_window_step, first + row_window_step );
	}

	std::int32_t row_window_around( std::int32_t count, std::int32_t capacity, std::int32_t row ) noexcept {
		return std::clamp( row - capacity / 2, 0, std::max( 0, count - capacity ) );
	}

	void register_row_window_element( ) {
		static auto* const instancer = new Rml::ElementInstancerGeneric< RowWindow >;
		Rml::Factory::RegisterElementInstancer( "row-window", instancer );
	}
}
