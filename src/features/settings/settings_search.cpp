#include "settings_search.h"

#include "callback.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

// the search over every page's rows, and its results.
namespace p2sr::settings {
	// -- matching --

	bool SettingsSearch::matches( const char* query, const char* const* texts, std::size_t text_count ) noexcept {
		if( !query )
			return true;

		char word[ max_query ];

		// every word has to be in one of the texts.
		while( *query ) {
			while( *query == ' ' )
				++query;

			std::size_t length = 0;
			while( query[ length ] && query[ length ] != ' ' )
				++length;

			if( length == 0 )
				break;

			copy_text( word, sizeof( word ), query, length );
			query += length;

			bool found{ };
			for( std::size_t index = 0; index < text_count && !found; ++index )
				found = texts[ index ] && contains_without_case( texts[ index ], word );

			if( !found )
				return false;
		}

		return true;
	}

	// -- the results' rows --

	void SettingsSearch::put( std::size_t index, const search_result_t& row ) noexcept {
		search_result_t& kept = m_results[ index ];

		const bool other_place = kept.m_page != row.m_page || kept.m_section_index != row.m_section_index;
		const bool other_row   = kept.m_kind != row.m_kind || kept.m_item != row.m_item;
		const bool retold      = std::strcmp( kept.m_label, row.m_label ) != 0 ||
		                    std::strcmp( kept.m_description, row.m_description ) != 0;
		if( !other_place && !other_row && !retold )
			return;

		m_changed = true;

		// a row that goes shows nothing at once; one that shows something new fades in.
		const bool turned = kept.m_turned;
		kept              = row;
		kept.m_index      = static_cast< std::int32_t >( index );
		kept.m_turned     = row.m_kind == static_cast< std::int32_t >( result_kind_t::none ) ? turned : !turned;
	}

	void SettingsSearch::push( result_kind_t kind, const char* label, const char* description,
	                           const search_entry_t* entry ) {
		// where it is, then what it says.

		search_result_t result{ };
		result.m_kind          = static_cast< std::int32_t >( kind );
		result.m_page          = m_page->m_page;
		result.m_section_index = entry ? entry->m_section_index : -1;
		result.m_item          = entry ? entry->m_item : -1;

		copy_text( result.m_label, label ? label : "" );
		copy_text( result.m_description, description ? description : "" );
		put( m_count, result );
		++m_count;
	}

	bool SettingsSearch::found( const search_entry_t& entry ) const noexcept {
		// only the rows with values by place, when those are what is asked for.
		const bool placed = entry.m_places && entry.m_places[ 0 ];
		if( !entry.m_label || ( m_by_place && !placed ) )
			return false;

		const char* const texts[]{ entry.m_label, entry.m_description, entry.m_section,
		                           entry.m_keywords, m_page->m_label, entry.m_places };
		return matches( m_query, texts, std::size( texts ) );
	}

	void SettingsSearch::add( const search_entry_t& entry ) {
		if( !found( entry ) )
			return;

		++m_matches;

		// a match keeps its headings with it: room for both, or none of them.
		const bool  in_section  = entry.m_section && entry.m_section[ 0 ];
		const bool  new_section = in_section && std::strcmp( entry.m_section, m_section ) != 0;
		std::size_t headings{ };

		if( !m_page_heading )
			++headings;

		if( new_section )
			++headings;
		if( m_count + headings + 1 > max_results ) {
			m_truncated = true;
			return;
		}

		// the headings that aren't there yet.
		if( !m_page_heading ) {
			push( result_kind_t::page, m_page->m_label, nullptr, nullptr );
			m_page_heading = true;
		}

		if( new_section ) {
			push( result_kind_t::section, entry.m_section, nullptr, &entry );
			copy_text( m_section, entry.m_section );
		}

		push( result_kind_t::match, entry.m_label, m_by_place ? entry.m_places : entry.m_description, &entry );
	}

	// -- running it --

	void SettingsSearch::run( const char* query, const search_page_t* pages, std::size_t page_count, bool by_place ) {
		// only spaces search for nothing.
		const char* first = query ? query : "";
		while( *first == ' ' )
			++first;

		if( !*first && !by_place ) {
			clear( );
			return;
		}

		// the rows are filled again in place: one that shows what it showed before stays as it is.
		reset( );
		copy_text( m_query, *first ? query : "" );
		m_by_place = by_place;

		// page by page.
		for( std::size_t index = 0; index < page_count; ++index ) {
			const search_page_t& page = pages[ index ];
			if( !page.m_label )
				continue;

			m_page         = &page;
			m_page_heading = false;
			m_section[ 0 ] = '\0';

			if( page.m_source.m_entries ) {
				page.m_source.m_entries( page.m_source.m_context, member_callback< &SettingsSearch::add >, this );
				continue;
			}

			// a page without rows of its own: the page itself.
			char label[ 64 ];
			std::snprintf( label, sizeof( label ), "Open the %s page", page.m_label );
			add( { label, nullptr, nullptr, nullptr, -1, -1 } );
		}

		// what the last search had after these shows nothing.
		m_page = nullptr;
		blank( m_count );
		m_rows = std::max( m_rows, m_count );

		if( const search_result_t* match = first_match( ) )
			m_chosen = match->m_index;
	}

	void SettingsSearch::reset( ) noexcept {
		m_count      = 0;
		m_matches    = 0;
		m_chosen     = -1;
		m_truncated  = false;
		m_changed    = false;
		m_by_place   = false;
		m_query[ 0 ] = '\0';
	}

	void SettingsSearch::blank( std::size_t from ) noexcept {
		search_result_t none{ };
		none.m_kind = static_cast< std::int32_t >( result_kind_t::none );

		for( std::size_t index = from; index < m_rows; ++index )
			put( index, none );
	}

	void SettingsSearch::clear( ) noexcept {
		reset( );
		blank( 0 );
	}

	// -- reading them --

	const search_result_t* SettingsSearch::match( std::size_t index ) const noexcept {
		if( index >= m_count )
			return nullptr;

		const search_result_t& result = m_results[ index ];
		return result.m_kind == static_cast< std::int32_t >( result_kind_t::match ) ? &result : nullptr;
	}

	const search_result_t* SettingsSearch::first_match( ) const noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( const search_result_t* result = match( index ) )
				return result;
		}

		return nullptr;
	}

	bool SettingsSearch::choose( std::int32_t direction ) noexcept {
		if( m_chosen < 0 )
			return false;

		// headings stand between the matches.
		const auto   count = static_cast< std::int32_t >( m_count );
		std::int32_t next  = m_chosen + direction;
		while( next >= 0 && next < count && !match( static_cast< std::size_t >( next ) ) )
			next += direction;

		if( next < 0 || next >= count )
			return false;

		m_chosen = next;
		return true;
	}
}
