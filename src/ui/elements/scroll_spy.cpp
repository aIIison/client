#include "scroll_spy.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace p2sr {
	std::int32_t spied_section( const float* tops, std::size_t count, float scroll_top, float view_height,
	                            float content_height ) noexcept {
		if( !tops || count == 0 || content_height <= view_height + 1.0f )
			return -1;

		// at the end of the list the line drops to its bottom.
		const bool  end  = scroll_top + view_height >= content_height - 1.0f;
		const float line = scroll_top + ( end ? view_height - 1.0f : view_height / 3.0f );

		// the last heading above the line.
		std::int32_t shown = 0;

		for( std::size_t index = 1; index < count && tops[ index ] <= line; ++index )
			shown = static_cast< std::int32_t >( index );

		return shown;
	}

	float jump_top( float heading_top, bool row, float row_top, float row_bottom, float view_height,
	                float content_height ) noexcept {
		float top = heading_top;

		// a row below the view's bottom from there: as far as shows it,
		// keeping its own top in view.
		if( row && row_bottom > top + view_height )
			top = std::min( row_bottom - view_height, row_top );

		return std::clamp( top, 0.0f, std::max( content_height - view_height, 0.0f ) );
	}

	void ScrollSpy::jump( float target ) noexcept {
		m_jumping = true;
		m_target  = target;
		m_still   = 0;
	}

	std::int32_t ScrollSpy::update( float scroll_top, std::int32_t section ) noexcept {
		if( m_jumping ) {
			m_still = scroll_top == m_top ? m_still + 1 : 0;
			m_top   = scroll_top;

			// still on its way?
			if( std::fabs( scroll_top - m_target ) >= 0.5f && m_still < settle_updates )
				return -1;

			m_jumping  = false;
			m_reported = section;

			return -1;
		}

		m_top = scroll_top;

		// a section is reported once.
		if( section < 0 || section == m_reported )
			return -1;

		m_reported = section;
		return section;
	}

	namespace {
		// a row made in this update has its place only in the next one, and
		// a row's <keep-in-view> (2 updates) goes first, so a jump wins.
		constexpr int updates_to_layout{ 3 };

		// updates a jump waits for its list to show and hold its heading.
		constexpr int max_tries{ 120 };

		// more sections than a page has.
		constexpr std::size_t max_sections{ 64 };

		const Rml::String section_attribute{ "spy-section" };
		const Rml::String row_attribute{ "spy-row" };

		class ScrollSpyElement final : public Rml::Element {
		public:
			explicit ScrollSpyElement( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( "serial" ) != 0 ) {
					m_wait  = updates_to_layout;
					m_tries = 0;
				}
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );
				Rml::Element* list = GetParentNode( );
				if( !list )
					return;

				// a jump waits for the layout.
				if( m_wait > 0 ) {
					if( --m_wait == 0 )
						start_jump( *list );

					return;
				}

				// still: nothing to do.
				const float top = list->GetScrollTop( );
				if( !m_spy.jumping( ) && top == m_top )
					return;

				m_top = top;

				const std::int32_t section = m_spy.update( top, spied( *list ) );
				if( section >= 0 )
					DispatchEvent( "spy", { { "section", Rml::Variant( section ) } } );
			}

		private:
			// a row's top in the list's content.
			static float content_top( Rml::Element& list, Rml::Element& row ) {
				return row.GetAbsoluteOffset( Rml::BoxArea::Border ).y -
				       list.GetAbsoluteOffset( Rml::BoxArea::Padding ).y + list.GetScrollTop( );
			}

			// the section the list shows now, by its value; -1 for none.
			std::int32_t spied( Rml::Element& list ) {
				std::array< float, max_sections >        tops{ };
				std::array< std::int32_t, max_sections > sections{ };

				// every section's heading that shows, top to bottom.
				std::size_t count = 0;
				for( int index = 0; index < list.GetNumChildren( ) && count < max_sections; ++index ) {
					Rml::Element* row     = list.GetChild( index );
					const int     section = row->GetAttribute< int >( section_attribute, -1 );
					if( section < 0 || !row->IsVisible( ) )
						continue;

					tops[ count ]     = content_top( list, *row );
					sections[ count ] = section;
					++count;
				}

				// which of them the list has reached.
				const std::int32_t shown = spied_section( tops.data( ), count, list.GetScrollTop( ),
				                                          list.GetClientHeight( ), list.GetScrollHeight( ) );

				return shown < 0 ? -1 : sections[ static_cast< std::size_t >( shown ) ];
			}

			// scrolls the list to the section and row the attributes name.
			void start_jump( Rml::Element& list ) {
				const int section = GetAttribute< int >( "section", -1 );
				const int wanted  = GetAttribute< int >( "row", -1 );

				Rml::Element* heading{ };
				Rml::Element* row{ };

				// rows that don't show (another page's, in a document that
				// holds several) are passed over.
				for( int index = 0; index < list.GetNumChildren( ); ++index ) {
					Rml::Element* child = list.GetChild( index );
					if( !child->IsVisible( ) )
						continue;

					if( section >= 0 && child->GetAttribute< int >( section_attribute, -1 ) == section )
						heading = child;

					if( wanted >= 0 && child->GetAttribute< int >( row_attribute, -1 ) == wanted )
						row = child;
				}

				// a page that is still opening has no layout yet: the
				// jump waits for it, a little while at most.
				if( !heading || !list.IsVisible( true ) || heading->GetOffsetHeight( ) <= 0.0f ) {
					if( ++m_tries < max_tries )
						m_wait = 1;

					return;
				}

				// the heading at the top, or further so the row shows too.
				const float heading_top = content_top( list, *heading );
				const float row_top     = row ? content_top( list, *row ) : 0.0f;
				const float row_bottom  = row ? row_top + row->GetOffsetHeight( ) : 0.0f;
				const float target      = jump_top( heading_top, row != nullptr, row_top, row_bottom,
				                                    list.GetClientHeight( ), list.GetScrollHeight( ) );

				m_spy.jump( target );
				list.ScrollTo( { list.GetScrollLeft( ), target },
				               HasAttribute( "instant" ) ? Rml::ScrollBehavior::Instant : Rml::ScrollBehavior::Smooth );
			}

			ScrollSpy m_spy;
			float     m_top{ };    // the list's scroll top at the last update
			int       m_wait{ };   // updates until a jump starts
			int       m_tries{ };  // how often that jump found no layout yet
		};
	}

	void register_scroll_spy_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< ScrollSpyElement >;
		Rml::Factory::RegisterElementInstancer( "scroll-spy", instancer );
	}
}
