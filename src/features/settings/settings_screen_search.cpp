#include "settings_screen.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

// the search over every Settings page: what is typed, the matches each page's document shows, and
// opening one.
namespace p2sr::settings {
	namespace {
		const ui_field_t result_fields[]{
		    { "index", ui_value_t::integer, offsetof( search_result_t, m_index ), 0 },
		    { "kind", ui_value_t::integer, offsetof( search_result_t, m_kind ), 0 },
		    { "label", ui_value_t::text, offsetof( search_result_t, m_label ), sizeof( search_result_t::m_label ) },
		    { "description", ui_value_t::text, offsetof( search_result_t, m_description ),
		      sizeof( search_result_t::m_description ) },
		    { "turned", ui_value_t::toggle, offsetof( search_result_t, m_turned ), 0 },
		};
	}

	void SettingsScreen::publish_search( ) {
		// what the last run found.
		m_chosen    = m_search.chosen( );
		m_truncated = m_search.truncated( );
		m_found     = *m_search.result_count( ) > 0;
		m_by_place  = m_search.by_place( );
		copy_text( m_query, m_search.query( ) );

		// the model that was typed in shows it, any other hides its own.
		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == invalid_model || !slot.m_search )
				continue;

			const bool searching = m_search.searching( ) && slot.m_model == searcher( );
			show_matches( slot, searching );
		}
	}

	// the model whose field was typed in last.
	ui_model_t SettingsScreen::searcher( ) const noexcept {
		return m_searcher != invalid_model ? m_searcher : m_handle;
	}

	void SettingsScreen::show_matches( navigation_t& slot, bool searching ) {
		const bool started = searching && !slot.m_searching;
		if( slot.m_searching != searching )
			m_ui.dirty( slot.m_model, "searching" );

		slot.m_searching = searching;
		if( slot.m_model != searcher( ) )
			return;

		// its list keeps every row it had (SettingsSearch::rows): hidden with the search, changed in place
		// by the next one. A key that finds the same matches changes nothing in it.
		const bool other = started || m_search.changed( ) || slot.m_results != m_search.rows( );
		if( searching && other ) {
			slot.m_results = m_search.rows( );
			m_ui.dirty( slot.m_model, "results" );
		}

		m_ui.dirty( slot.m_model, "query" );
		m_ui.dirty( slot.m_model, "chosen" );
		m_ui.dirty( slot.m_model, "truncated" );
		m_ui.dirty( slot.m_model, "found" );
		m_ui.dirty( slot.m_model, "by_place" );
	}

	bool SettingsScreen::add_search_source( const char* id, const search_source_t& source ) {
		const page_t* page = added_page( id );
		if( !page )
			return false;

		m_search_sources[ static_cast< std::size_t >( page->m_index ) ] = source;
		return true;
	}

	// a page of the navigation as the search takes it; a list page's results carry -1 - its index as their
	// page.
	search_page_t SettingsScreen::searched_page( std::size_t place ) {
		const std::size_t  index = m_nav_targets[ place ].m_index;
		const std::int32_t page  = static_cast< std::int32_t >( index );
		if( !m_nav_targets[ place ].m_list )
			return { m_pages[ index ].m_label, page, m_search_sources[ index ] };

		list_source_t& list = m_list_sources[ index ];
		list                = { this, index };

		search_source_t source{ };
		source.m_entries = member_callback< &list_source_t::add_entries >;
		source.m_context = &list;

		return { m_model.pages( )[ index ].m_label, -1 - page, source };
	}

	// a hidden page of the layout: its rows are on another screen. a match's page is -1, as one on the list.
	search_page_t SettingsScreen::searched_elsewhere( std::size_t layout ) {
		list_source_t& list = m_elsewhere_sources[ layout ];
		list                = { this, layout };

		search_source_t source{ };
		source.m_entries = member_callback< &list_source_t::add_elsewhere >;
		source.m_context = &list;

		return { layout_pages[ layout ].m_label, -1, source };
	}

	void SettingsScreen::set_query( const char* query ) {
		const bool stale = m_stale;
		refresh( );

		// typing over the list of values by place searches every setting again.
		if( *query )
			m_by_place = false;

		// every page in the navigation's order.
		publish_navigation( );
		std::array< search_page_t, 2 * layout_page_count + max_pages > pages{ };
		std::size_t                                                    page_count = m_nav_count;
		for( std::size_t place = 0; place < m_nav_count; ++place )
			pages[ place ] = searched_page( place );

		// then the rows that are on another screen.
		for( std::size_t layout = 0; layout < layout_page_count; ++layout ) {
			if( layout_pages[ layout ].m_hidden )
				pages[ page_count++ ] = searched_elsewhere( layout );
		}

		const bool was = m_search.searching( );
		m_search.run( query, pages.data( ), page_count, m_by_place );
		if( m_search.searching( ) )
			m_highlight = -1;

		// the list as it is now, when a setting changed since.

		if( m_handle == invalid_model )
			return;

		if( stale ) {
			publish( );
			return;
		}

		// only what the search shows changes: a key never makes the page's rows or the navigation read
		// again. Starting or ending one hides or shows the rows ("searching") and the section's highlight.
		publish_search( );
		if( was != m_search.searching( ) ) {
			m_section = m_search.searching( ) ? -1 : m_model.selected( );
			m_ui.dirty( m_handle, "section" );
			m_ui.dirty( m_handle, "highlight" );
		}
	}

	// it lists all of them, until something is typed (set_query).
	void SettingsScreen::set_by_place( bool on ) {
		m_by_place = on;
		set_query( "" );
	}

	void SettingsScreen::end_search( ) {
		if( !m_search.searching( ) )
			return;

		m_search.clear( );
		m_by_place = false;
		publish_when_installed( );
	}

	void SettingsScreen::search_key( std::int32_t key ) {
		m_field_key = key;
		match_key( key );
	}

	bool SettingsScreen::match_key( std::int32_t key ) {
		if( !m_search.searching( ) )
			return false;

		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			if( m_search.choose( key == ui_key::up ? -1 : 1 ) ) {
				m_chosen = m_search.chosen( );
				m_ui.dirty( searcher( ), "chosen" );
			}

			break;

		case ui_key::enter:
		case ui_key::numpad_enter:
			if( m_search.chosen( ) >= 0 )
				open_result( static_cast< std::size_t >( m_search.chosen( ) ) );

			break;

		default:
			break;
		}

		return true;
	}

	bool SettingsScreen::open_result( std::size_t index ) {
		const search_result_t* found = m_search.match( index );
		if( !found )
			return false;

		// a copy: publishing may change the results.
		const search_result_t result = *found;
		m_search.clear( );
		m_highlight = -1;

		// a row of the list: its page, scrolled to its row, highlighted.
		if( result.m_page < 0 )
			return reveal_setting( static_cast< setting_id_t >( result.m_item ) );

		// an added page: its source shows the row, or it just opens.
		publish( );
		const search_source_t& source = m_search_sources[ static_cast< std::size_t >( result.m_page ) ];
		if( source.m_show )
			return source.m_show( source.m_context, result.m_section_index, result.m_item );

		return show( result.m_page );
	}

	bool SettingsScreen::reveal_on_own_page( setting_id_t setting ) {
		// the match a page's own source gave for the row.
		struct finder_t {
			std::int32_t m_item;
			std::int32_t m_section{ -1 };

			void look( const search_entry_t& entry ) {
				if( entry.m_item == m_item )
					m_section = entry.m_section_index;
			}
		};

		for( std::size_t page = 0; page < m_page_count; ++page ) {
			const search_source_t& source = m_search_sources[ page ];
			if( !source.m_entries || !source.m_show )
				continue;

			finder_t finder{ static_cast< std::int32_t >( setting ) + page_row_base };
			source.m_entries( source.m_context, member_callback< &finder_t::look >, &finder );
			if( finder.m_section >= 0 )
				return source.m_show( source.m_context, finder.m_section, finder.m_item );
		}

		return false;
	}

	bool SettingsScreen::open_elsewhere( const setting_info_t& info ) {
		const layout_section_t* section{ };
		if( !find_layout_row( info.m_name, &section ) )
			return false;

		// the search is over, whether its screen opens or not.
		publish( );
		if( m_open_elsewhere && m_open_elsewhere( m_elsewhere_context, section->m_id ) )
			return true;

		m_ui.toast( ( std::string{ info.m_label } + ": " + section->m_where ).c_str( ), toast_t::info );
		return true;
	}

	bool SettingsScreen::reveal_setting( setting_id_t setting ) {
		m_search.clear( );

		const setting_info_t* info = m_config.info( setting );
		if( info && off_settings( *info ) )
			return open_elsewhere( *info );

		if( reveal_on_own_page( setting ) )
			return true;

		if( !m_ui.showing( screen_id ) && !show( -1 ) )
			return false;

		const std::int32_t page = m_model.page( );

		if( !m_model.reveal( setting ) )
			return false;

		if( m_model.page( ) != page )
			turn_page( m_handle );

		m_highlight = static_cast< std::int32_t >( setting );
		m_model.set_focus( setting, false );
		publish( );

		return true;
	}

	bool SettingsScreen::bind_search( ui_model_t model ) {
		navigation_t* slot = slot_of( model );
		if( !slot )
			return false;

		slot->m_results   = 0;
		slot->m_searching = false;

		// its rows and its state.
		model_binder_t bind{ m_ui, model, this };
		bind.list( "results", result_fields, m_search.results( ), slot->m_results );
		bind.value( "query", m_query );
		bind.value( "chosen", m_chosen );
		bind.value( "searching", slot->m_searching );
		bind.value( "truncated", m_truncated );
		bind.value( "found", m_found );
		bind.value( "by_place", m_by_place );

		// the field and Changed by place name no model, so their context is the slot.
		bind.also( m_ui.bind_event( model, "search", &model_binder_t::run< &navigation_t::search >, slot ) );
		bind.event< &SettingsScreen::open_result >( "result" );
		bind.event< &SettingsScreen::search_key >( "search_key" );
		bind.also( m_ui.bind_event( model, "by_place", &model_binder_t::run< &navigation_t::toggle_by_place >, slot ) );

		slot->m_search = bind.m_bound;
		return bind.m_bound;
	}

	void SettingsScreen::navigation_t::search( const char* text, bool entered ) {
		// Enter changes the field too, once search_key has opened the match.
		if( entered )
			return;

		m_screen->m_searcher = m_model;
		m_screen->set_query( text );
	}

	void SettingsScreen::navigation_t::toggle_by_place( ) {
		m_screen->m_searcher = m_model;
		m_screen->set_by_place( !m_screen->m_by_place );
	}
}
