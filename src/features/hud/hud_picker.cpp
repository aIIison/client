#include "hud_picker.h"

#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace p2sr::hud {
	namespace {
		// a before b, ignoring case; equal ones by their bytes, so the order never depends on the input's.
		bool before_without_case( const std::string& a, const std::string& b ) noexcept {
			const std::size_t length = std::min( a.size( ), b.size( ) );
			for( std::size_t at = 0; at < length; ++at ) {
				const char left  = lowercase( a[ at ] );
				const char right = lowercase( b[ at ] );
				if( left != right )
					return left < right;
			}

			return a.size( ) != b.size( ) ? a.size( ) < b.size( ) : a < b;
		}

		// the client's group first, then the mods' by name.
		bool source_before( const std::string& a, const std::string& b ) noexcept {
			const bool client_a = a == client_source;
			const bool client_b = b == client_source;
			if( client_a != client_b )
				return client_a;

			return before_without_case( a, b );
		}

		// by group, then by label.
		bool entry_before( const picker_entry_t& a, const picker_entry_t& b ) noexcept {
			if( a.m_source != b.m_source )
				return source_before( a.m_source, b.m_source );

			if( a.m_label != b.m_label )
				return before_without_case( a.m_label, b.m_label );

			return a.m_element < b.m_element;
		}
	}

	void ElementPicker::set_entries( std::vector< picker_entry_t > entries ) {
		m_entries = std::move( entries );
		std::sort( m_entries.begin( ), m_entries.end( ), entry_before );

		m_groups.clear( );
		m_group_of.assign( m_entries.size( ), 0 );
		m_position.clear( );
		m_on_count = 0;

		for( std::size_t index = 0; index < m_entries.size( ); ++index ) {
			const picker_entry_t& entry = m_entries[ index ];

			// remember where the element is in the list.
			if( entry.m_element >= m_position.size( ) )
				m_position.resize( entry.m_element + 1, m_entries.size( ) );

			m_position[ entry.m_element ] = index;

			// another source starts another group.
			if( m_groups.empty( ) || m_entries[ m_groups.back( ).m_first ].m_source != entry.m_source )
				m_groups.push_back( { index, 0, 0 } );

			// count it, in its group and overall.
			group_t& group = m_groups.back( );
			++group.m_count;

			if( entry.m_on ) {
				++group.m_on;
				++m_on_count;
			}

			m_group_of[ index ] = m_groups.size( ) - 1;
		}

		m_first = 0;
		filter( );
	}

	bool ElementPicker::set_on( std::size_t element, bool on ) {
		const std::size_t index = element < m_position.size( ) ? m_position[ element ] : m_entries.size( );
		if( index >= m_entries.size( ) || m_entries[ index ].m_on == on )
			return false;

		// the counts follow the switch.
		m_entries[ index ].m_on = on;
		group_t& group          = m_groups[ m_group_of[ index ] ];
		group.m_on              = on ? group.m_on + 1 : group.m_on - 1;
		m_on_count              = on ? m_on_count + 1 : m_on_count - 1;
		fill( );

		return true;
	}

	void ElementPicker::set_query( const char* query ) {
		m_query = query ? query : "";
		m_first = 0;
		filter( );
	}

	void ElementPicker::scroll( std::int32_t rows ) {
		if( rows >= 0 ) {
			scroll_to( m_first + static_cast< std::size_t >( rows ) );
			return;
		}

		const auto up = static_cast< std::size_t >( -rows );
		scroll_to( m_first > up ? m_first - up : 0 );
	}

	void ElementPicker::scroll_to( std::size_t first ) {
		const std::size_t last = m_lines.size( ) > shown_rows ? m_lines.size( ) - shown_rows : 0;
		m_first                = std::min( first, last );
		fill( );
	}

	// a group's heading, then its entries that match; a group that matches
	// by its own name lists all of them, one with no match is left out.
	void ElementPicker::filter( ) {
		m_lines.clear( );
		const char* query = m_query.c_str( );

		for( std::size_t group = 0; group < m_groups.size( ); ++group ) {
			const group_t&    info    = m_groups[ group ];
			const bool        whole   = contains_without_case( m_entries[ info.m_first ].m_source.c_str( ), query );
			const std::size_t heading = m_lines.size( );

			for( std::size_t index = info.m_first; index < info.m_first + info.m_count; ++index ) {
				if( !whole && !contains_without_case( m_entries[ index ].m_label.c_str( ), query ) )
					continue;

				// the first match brings the heading.
				if( m_lines.size( ) == heading )
					m_lines.push_back( { group, true } );

				m_lines.push_back( { index, false } );
			}
		}

		scroll_to( m_first );
	}

	// the rows in view, from the lines the search left.
	void ElementPicker::fill( ) {
		m_row_count = 0;
		for( std::size_t line = m_first; line < m_lines.size( ) && m_row_count < shown_rows; ++line ) {
			const line_t& shown = m_lines[ line ];
			picker_row_t& row   = m_rows[ m_row_count++ ];
			row                 = { };

			row.m_heading = shown.m_heading;

			// a heading: the group and how many of it are on.
			if( shown.m_heading ) {
				const group_t& group = m_groups[ shown.m_index ];
				row.m_element        = -1;
				copy_text( row.m_label, m_entries[ group.m_first ].m_source );
				display::format_count( group.m_on, group.m_count, row.m_count, sizeof( row.m_count ) );
				continue;
			}

			// an element and its switch.
			const picker_entry_t& entry = m_entries[ shown.m_index ];
			row.m_element               = static_cast< std::int32_t >( entry.m_element );
			row.m_on                    = entry.m_on;
			copy_text( row.m_label, entry.m_label );
		}

		// where the rows in view sit in the whole list.
		const float lines = static_cast< float >( m_lines.size( ) );
		m_thumb_size      = scrolls( ) ? 100.0f * static_cast< float >( shown_rows ) / lines : 100.0f;
		m_thumb_top       = scrolls( ) ? 100.0f * static_cast< float >( m_first ) / lines : 0.0f;
	}
}
