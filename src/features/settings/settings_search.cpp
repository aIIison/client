#include "settings_search.h"

#include "text.h"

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

	bool SettingsSearch::push( result_kind_t kind, const char* label, const char* description, const search_entry_t* entry ) {
		if( m_count >= max_results )
			return false;

		search_result_t& result = m_results[ m_count ];
		result                  = { };
		result.m_index          = static_cast< std::int32_t >( m_count );
		result.m_kind           = static_cast< std::int32_t >( kind );
		result.m_page           = m_page->m_page;
		result.m_section_index  = entry ? entry->m_section_index : -1;
		result.m_item           = entry ? entry->m_item : -1;
		copy_text( result.m_label, label ? label : "" );
		copy_text( result.m_description, description ? description : "" );
		++m_count;

		return true;
	}

	void SettingsSearch::add( void* sink, const search_entry_t& entry ) {
		auto&             search = *static_cast< SettingsSearch* >( sink );
		const char* const texts[]{ entry.m_label, entry.m_description, entry.m_section, entry.m_keywords, search.m_page->m_label };
		if( !entry.m_label || !matches( search.m_query, texts, sizeof( texts ) / sizeof( texts[ 0 ] ) ) )
			return;

		++search.m_matches;
		// a match keeps its headings with it: room for both, or none of them.
		const bool new_section = entry.m_section && entry.m_section[ 0 ] && std::strcmp( entry.m_section, search.m_section ) != 0;
		const auto needed      = 1 + ( search.m_page_heading ? 0 : 1 ) + ( new_section ? 1 : 0 );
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
		search.push( result_kind_t::match, entry.m_label, entry.m_description, &entry );
	}

	void SettingsSearch::run( const char* query, const search_page_t* pages, std::size_t page_count ) {
		clear( );
		copy_text( m_query, query ? query : "" );
		// only spaces search for nothing.
		const char* first = m_query;
		while( *first == ' ' )
			++first;
		if( !*first ) {
			m_query[ 0 ] = '\0';
			return;
		}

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
	}

	void SettingsSearch::clear( ) noexcept {
		m_count      = 0;
		m_matches    = 0;
		m_truncated  = false;
		m_query[ 0 ] = '\0';
	}

	const search_result_t* SettingsSearch::match( std::size_t index ) const noexcept {
		return index < m_count && m_results[ index ].m_kind == static_cast< std::int32_t >( result_kind_t::match ) ? &m_results[ index ] : nullptr;
	}

	const search_result_t* SettingsSearch::first_match( ) const noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( const search_result_t* result = match( index ) )
				return result;
		}

		return nullptr;
	}
}
