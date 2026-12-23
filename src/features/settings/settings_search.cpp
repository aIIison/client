#include "settings_search.h"

#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::settings {
	bool SettingsSearch::matches( const char* query, const char* const* texts, std::size_t text_count ) noexcept {
		if( !query )
			return true;

		char word[ max_query ];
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

	void SettingsSearch::put( std::size_t index, const search_result_t& row ) noexcept {
		search_result_t& kept    = m_results[ index ];
		const bool       changed = kept.m_kind != row.m_kind || kept.m_page != row.m_page ||
		                     kept.m_section_index != row.m_section_index || kept.m_item != row.m_item ||
		                     std::strcmp( kept.m_label, row.m_label ) != 0 ||
		                     std::strcmp( kept.m_description, row.m_description ) != 0;
		if( !changed )
			return;

		m_changed = true;

		// a row that goes shows nothing at once; one that shows something
		// new fades in.
		const bool turned = kept.m_turned;
		kept              = row;
		kept.m_index      = static_cast< std::int32_t >( index );
		kept.m_turned     = row.m_kind == static_cast< std::int32_t >( result_kind_t::none ) ? turned : !turned;
	}

	bool SettingsSearch::push( result_kind_t kind, const char* label, const char* description,
	                           const search_entry_t* entry ) {
		if( m_count >= max_results )
			return false;

		search_result_t result{ };
		result.m_kind          = static_cast< std::int32_t >( kind );
		result.m_page          = m_page->m_page;
		result.m_section_index = entry ? entry->m_section_index : -1;
		result.m_item          = entry ? entry->m_item : -1;
		copy_text( result.m_label, label ? label : "" );
		copy_text( result.m_description, description ? description : "" );
		put( m_count, result );
		++m_count;

		return true;
	}

	void SettingsSearch::add( void* sink, const search_entry_t& entry ) {
		auto&             search = *static_cast< SettingsSearch* >( sink );
		const char* const texts[]{ entry.m_label,    entry.m_description,    entry.m_section,
		                           entry.m_keywords, search.m_page->m_label, entry.m_places };
		const bool        placed = entry.m_places && entry.m_places[ 0 ];

		if( !entry.m_label || !matches( search.m_query, texts, sizeof( texts ) / sizeof( texts[ 0 ] ) ) ||
		    ( search.m_by_place && !placed ) )
			return;

		++search.m_matches;

		// a match keeps its headings with it: room for both, or none of them.
		const bool new_section = entry.m_section && entry.m_section[ 0 ] &&
		                         std::strcmp( entry.m_section, search.m_section ) != 0;
		const auto needed = 1 + ( search.m_page_heading ? 0 : 1 ) + ( new_section ? 1 : 0 );
		if( search.m_count + static_cast< std::size_t >( needed ) > max_results ) {
			search.m_truncated = true;
			return;
		}

		if( !search.m_page_heading ) {
			search.push( result_kind_t::page, search.m_page->m_label, nullptr, nullptr );
			search.m_page_heading = true;
		}

		if( new_section ) {
			search.push( result_kind_t::section, entry.m_section, nullptr, &entry );
			copy_text( search.m_section, entry.m_section );
		}

		search.push( result_kind_t::match, entry.m_label, search.m_by_place ? entry.m_places : entry.m_description,
		             &entry );
	}

	void SettingsSearch::run( const char* query, const search_page_t* pages, std::size_t page_count, bool by_place ) {
		// only spaces search for nothing.
		const char* first = query ? query : "";
		while( *first == ' ' )
			++first;

		if( !*first && !by_place ) {
			clear( );
			return;
		}

		// the rows are filled again in place: one that shows what it showed
		// before stays as it is.
		reset( );
		copy_text( m_query, *first ? query : "" );
		m_by_place = by_place;

		for( std::size_t index = 0; index < page_count; ++index ) {
			const search_page_t& page = pages[ index ];
			if( !page.m_label )
				continue;

			m_page         = &page;
			m_page_heading = false;
			m_section[ 0 ] = '\0';

			if( page.m_source.m_entries ) {
				page.m_source.m_entries( page.m_source.m_context, &add, this );
				continue;
			}

			// a page without rows of its own: the page itself.
			char label[ 64 ];
			std::snprintf( label, sizeof( label ), "Open the %s page", page.m_label );
			add( this, { label, nullptr, nullptr, nullptr, -1, -1 } );
		}

		m_page = nullptr;

		blank( m_count );
		m_rows = std::max( m_rows, m_count );
	}

	void SettingsSearch::reset( ) noexcept {
		m_count      = 0;
		m_matches    = 0;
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

	const search_result_t* SettingsSearch::match( std::size_t index ) const noexcept {
		return index < m_count && m_results[ index ].m_kind == static_cast< std::int32_t >( result_kind_t::match )
		           ? &m_results[ index ]
		           : nullptr;
	}

	const search_result_t* SettingsSearch::first_match( ) const noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( const search_result_t* result = match( index ) )
				return result;
		}

		return nullptr;
	}
}
