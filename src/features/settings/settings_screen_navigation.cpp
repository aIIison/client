#include "settings_screen.h"

#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>

// the navigation every Settings page shows: its pages, the page and sub-section open, and going from
// one to the next.
namespace p2sr::settings {
	namespace {
		const ui_field_t page_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_t, m_index ), 0 },
		    { "id", ui_value_t::text, offsetof( page_t, m_id ), sizeof( page_t::m_id ) },
		    { "label", ui_value_t::text, offsetof( page_t, m_label ), sizeof( page_t::m_label ) },
		    { "group", ui_value_t::text, offsetof( page_t, m_group ), sizeof( page_t::m_group ) },
		    { "list", ui_value_t::toggle, offsetof( page_t, m_list ), 0 },
		};

		// the caption of a group goes over the first of its pages that is there.
		void caption_groups( page_t* pages, std::size_t count ) {
			const char* group = "";
			std::size_t next  = 0;

			for( std::size_t place = 0; place < count; ++place ) {
				const std::size_t page   = layout_page( pages[ place ].m_id );
				bool              starts = false;

				for( ; next < layout_page_count && next <= page; ++next ) {
					if( !layout_pages[ next ].m_group )
						continue;

					group  = layout_pages[ next ].m_group;
					starts = true;
				}

				copy_text( pages[ place ].m_group, starts ? group : "" );
			}
		}
	}

	void SettingsScreen::publish_navigation( ) {
		// the list's pages, then the added ones.
		decltype( m_nav )         nav{ };
		decltype( m_nav_targets ) targets{ };
		std::size_t               count = 0;

		for( std::size_t index = 0; index < m_model.page_count( ); ++index ) {
			page_t& page = nav[ count ];
			copy_text( page.m_id, m_model.pages( )[ index ].m_id );
			copy_text( page.m_label, m_model.pages( )[ index ].m_label );
			copy_text( page.m_screen, screen_id );
			page.m_list        = true;
			targets[ count++ ] = { true, index };
		}

		for( std::size_t index = 0; index < m_page_count; ++index ) {
			nav[ count ]       = m_pages[ index ];
			targets[ count++ ] = { false, index };
		}

		// in the layout's order; pages it doesn't name stay last, in the order they were added in.
		for( std::size_t place = 1; place < count; ++place ) {
			for( std::size_t at = place; at > 0; --at ) {
				if( layout_page( nav[ at - 1 ].m_id ) <= layout_page( nav[ at ].m_id ) )
					break;

				std::swap( nav[ at - 1 ], nav[ at ] );
				std::swap( targets[ at - 1 ], targets[ at ] );
			}
		}

		for( std::size_t place = 0; place < count; ++place )
			nav[ place ].m_index = static_cast< std::int32_t >( place );

		caption_groups( nav.data( ), count );

		m_nav_targets = targets;

		// the same pages again change nothing: every page's document lists them, so each would read them
		// again.
		if( count == m_nav_count && std::memcmp( nav.data( ), m_nav.data( ), count * sizeof( page_t ) ) == 0 )
			return;

		m_nav       = nav;
		m_nav_count = count;

		for( const navigation_t& slot : m_navigation ) {
			if( slot.m_model != invalid_model )
				m_ui.dirty( slot.m_model, "pages" );
		}
	}

	std::int32_t SettingsScreen::nav_place( bool list, std::int32_t page ) const noexcept {
		for( std::size_t place = 0; place < m_nav_count; ++place ) {
			const nav_target_t& target = m_nav_targets[ place ];
			if( target.m_list == list && static_cast< std::int32_t >( target.m_index ) == page )
				return static_cast< std::int32_t >( place );
		}

		return -1;
	}

	void SettingsScreen::unfold_in_navigation( std::int32_t place, std::size_t sections ) {
		const std::size_t blanks = std::min( sections, m_nav_count );
		if( place == m_nav_open && blanks == m_nav_blanks )
			return;

		m_nav_open   = place;
		m_nav_blanks = blanks;

		for( const navigation_t& slot : m_navigation ) {
			if( slot.m_model == invalid_model )
				continue;

			m_ui.dirty( slot.m_model, "nav_open" );
			m_ui.dirty( slot.m_model, "nav_blanks" );
		}
	}

	SettingsScreen::navigation_t* SettingsScreen::slot_of( ui_model_t model ) noexcept {
		if( model == invalid_model )
			return nullptr;

		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == model )
				return &slot;
		}

		return nullptr;
	}

	SettingsScreen::navigation_t* SettingsScreen::free_slot( ) noexcept {
		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == invalid_model )
				return &slot;
		}

		return nullptr;
	}

	// -- the added pages --

	page_t* SettingsScreen::added_page( const char* id ) noexcept {
		for( std::size_t index = 0; id && index < m_page_count; ++index ) {
			if( std::strcmp( m_pages[ index ].m_id, id ) == 0 )
				return &m_pages[ index ];
		}

		return nullptr;
	}

	bool SettingsScreen::add_page( const char* id, const char* label, const char* screen ) {
		for( const char* text : { id, label, screen } ) {
			if( !text || !text[ 0 ] )
				return false;
		}

		page_t* page = added_page( id );
		if( !page ) {
			if( m_page_count >= max_pages )
				return false;

			page          = &m_pages[ m_page_count ];
			*page         = { };
			page->m_index = static_cast< std::int32_t >( m_page_count++ );
			copy_text( page->m_id, id );
		}

		copy_text( page->m_label, label );
		copy_text( page->m_screen, screen );
		publish_navigation( );

		return true;
	}

	// -- the navigation in a page's model --

	bool SettingsScreen::bind_navigation( ui_model_t model ) {
		navigation_t* slot = free_slot( );
		if( model == invalid_model || !slot )
			return false;

		*slot              = { };
		slot->m_screen     = this;
		slot->m_model      = invalid_model;
		slot->m_jump.m_row = -1;

		// the pages.
		model_binder_t bind{ m_ui, model, this };
		bind.list( "pages", page_fields, m_nav.data( ), m_nav_count );
		bind.value( "nav_open", m_nav_open );

		// only their number counts: a document names its own page's sub-sections, and keeps the room of another's.
		bind.list( "nav_blanks", page_fields, m_nav.data( ), m_nav_blanks );
		bind.value( "subsection", slot->m_subsection );
		bind.value( "turned", slot->m_turned );
		bind.event< &SettingsScreen::show_list >( "settings" );
		bind.event< &SettingsScreen::open_nav_page >( "page" );

		// the sub-section events name no model, so their context is the slot.
		model_binder_t bind_slot{ m_ui, model, slot, bind.m_bound };
		bind_slot.event< &navigation_t::open_subsection >( "subsection" );

		// the list's own model scrolls by its own (SettingsModel's jump).
		if( model != m_handle ) {
			bind_slot.value( "jump_section", slot->m_jump.m_section );
			bind_slot.value( "jump_row", slot->m_jump.m_row );
			bind_slot.value( "jump_serial", slot->m_jump.m_serial );
			bind_slot.value( "jump_instant", slot->m_jump.m_instant );
			bind_slot.event< &navigation_t::spied >( "spied" );
		}

		if( bind_slot.m_bound )
			slot->m_model = model;

		return bind_slot.m_bound;
	}

	void SettingsScreen::navigation_t::open_subsection( std::int32_t subsection ) {
		m_screen->set_subsection( m_model, subsection );
	}

	void SettingsScreen::navigation_t::spied( std::int32_t subsection ) {
		m_screen->spy_subsection( m_model, subsection );
	}

	void SettingsScreen::show_list( ) {
		show( -1 );
	}

	void SettingsScreen::open_nav_page( std::int32_t place ) {
		if( place < 0 || static_cast< std::size_t >( place ) >= m_nav_count )
			return;

		const nav_target_t& target = m_nav_targets[ static_cast< std::size_t >( place ) ];
		if( target.m_list )
			show_list_page( target.m_index );
		else
			show( static_cast< std::int32_t >( target.m_index ) );
	}

	void SettingsScreen::unbind_navigation( ui_model_t model ) noexcept {
		if( navigation_t* slot = slot_of( model ) )
			slot->m_model = invalid_model;
		if( m_searcher == model )
			m_searcher = invalid_model;
	}

	// -- a page's sub-sections --

	void SettingsScreen::set_subsection( ui_model_t model, std::int32_t subsection, std::int32_t row, bool instant ) {
		navigation_t* slot = slot_of( model );
		if( !slot || subsection < 0 )
			return;

		end_search( );
		slot->m_subsection = subsection;
		m_ui.dirty( model, "subsection" );
		jump( *slot, subsection, row, instant );
	}

	void SettingsScreen::spy_subsection( ui_model_t model, std::int32_t subsection ) {
		navigation_t* slot = slot_of( model );
		if( !slot || subsection < 0 || m_search.searching( ) )
			return;

		if( slot->m_subsection == subsection )
			return;

		slot->m_subsection = subsection;
		m_ui.dirty( model, "subsection" );
	}

	void SettingsScreen::jump( navigation_t& slot, std::int32_t subsection, std::int32_t row, bool instant ) {
		slot.m_jump.m_section = subsection;
		slot.m_jump.m_row     = row;
		slot.m_jump.m_instant = instant;
		++slot.m_jump.m_serial;

		m_ui.dirty( slot.m_model, "jump_section" );
		m_ui.dirty( slot.m_model, "jump_row" );
		m_ui.dirty( slot.m_model, "jump_instant" );
		m_ui.dirty( slot.m_model, "jump_serial" );
	}

	page_jump_t SettingsScreen::page_jump( ui_model_t model ) noexcept {
		const navigation_t* slot = slot_of( model );
		return slot ? slot->m_jump : page_jump_t{ };
	}

	bool SettingsScreen::set_page_sections( const char* id, std::int32_t count ) {
		page_t* page = added_page( id );
		if( !page )
			return false;

		page->m_sections = std::max( count, 0 );
		return true;
	}

	bool SettingsScreen::add_own_page( ui_model_t model, const char* id, const char* label, const char* screen,
	                                   std::int32_t sections, const search_source_t& search ) {
		if( !bind_navigation( model ) || !bind_search( model ) )
			return false;

		return add_page( id, label, screen ) && set_page_sections( id, sections ) && add_search_source( id, search );
	}

	// -- going from page to page --

	bool SettingsScreen::turn_from( const char* id, std::int32_t direction ) {
		if( !id || direction == 0 )
			return false;

		// the added page's place.
		std::size_t place = 0;
		while( place < m_nav_count ) {
			if( !m_nav_targets[ place ].m_list && std::strcmp( m_nav[ place ].m_id, id ) == 0 )
				break;

			++place;
		}

		if( place == m_nav_count )
			return false;

		return turn_to( static_cast< std::int32_t >( place ) + ( direction > 0 ? 1 : -1 ), direction );
	}

	bool SettingsScreen::turn_to( std::int32_t place, std::int32_t direction ) {
		if( place < 0 || place >= static_cast< std::int32_t >( m_nav_count ) )
			return false;

		const nav_target_t& target = m_nav_targets[ static_cast< std::size_t >( place ) ];
		if( target.m_list )
			return direction < 0 ? show_list_end( target.m_index ) : show_list_page( target.m_index );

		const std::int32_t sections = m_pages[ target.m_index ].m_sections;
		const std::int32_t last     = std::max( sections - 1, 0 );
		return show( static_cast< std::int32_t >( target.m_index ), direction < 0 ? last : 0 );
	}

	bool SettingsScreen::show_list_end( std::size_t page ) {
		if( !show_list_page( page ) )
			return false;

		if( *m_model.section_count( ) == 0 )
			return true;

		m_model.select( *m_model.section_count( ) - 1, true );
		m_model.focus_section( static_cast< std::size_t >( m_model.selected( ) ) );
		publish( );

		return true;
	}

	void SettingsScreen::turn_page( ui_model_t model ) {
		navigation_t* slot = slot_of( model );
		if( !slot )
			return;

		slot->m_turned = !slot->m_turned;
		m_ui.dirty( model, "turned" );
	}

	std::int32_t SettingsScreen::subsection( ui_model_t model ) noexcept {
		const navigation_t* slot = slot_of( model );
		return slot ? slot->m_subsection : -1;
	}

	bool SettingsScreen::select_section( const char* label ) {
		refresh( );
		const std::int32_t shown = m_model.page( );

		for( std::size_t page = 0; label && page < m_model.page_count( ); ++page ) {
			const bool turn = static_cast< std::int32_t >( page ) != m_model.page( );
			if( turn && !m_model.select_page( page ) )
				continue;

			if( !select_on_page( label, turn ) )
				continue;

			m_search.clear( );
			m_highlight = -1;
			if( static_cast< std::int32_t >( page ) != shown )
				turn_page( m_handle );

			publish( );
			return true;
		}

		// none has it: back to the page that showed.
		if( shown >= 0 && m_model.page( ) != shown )
			m_model.select_page( static_cast< std::size_t >( shown ) );

		return false;
	}

	bool SettingsScreen::select_on_page( const char* label, bool instant ) {
		for( std::size_t index = 0; index < *m_model.section_count( ); ++index ) {
			const bool named = std::strcmp( m_model.section_id( index ), label ) == 0 ||
			                   std::strcmp( m_model.sections( )[ index ].m_label, label ) == 0;
			if( named && m_model.select( index, instant ) )
				return true;
		}

		return false;
	}

	bool SettingsScreen::show_list_page( std::size_t page ) {
		refresh( );
		if( page >= m_model.page_count( ) )
			return false;

		// from another page the screen opens; on the list the page turns, or scrolls to its top.
		if( !m_ui.showing( screen_id ) ) {
			m_model.select_page( page );
			return show( -1 );
		}

		end_search( );
		m_highlight = -1;
		if( static_cast< std::int32_t >( page ) != m_model.page( ) )
			turn_list_page( page );
		else
			m_model.select( 0 );

		publish( );
		return true;
	}

	bool SettingsScreen::show_page( const char* id ) {
		const page_t* page = added_page( id );
		return page && show( static_cast< std::int32_t >( page - m_pages.data( ) ) );
	}

	bool SettingsScreen::show( std::int32_t page, std::int32_t subsection ) {
		if( page < -1 || page >= static_cast< std::int32_t >( m_page_count ) )
			return false;

		if( !open_somewhere( ) )
			show_picture( );

		// whatever shows closes.
		close( );
		for( std::size_t index = 0; index < m_page_count; ++index )
			m_ui.close( m_pages[ index ].m_screen );

		page_t* added = page >= 0 ? &m_pages[ static_cast< std::size_t >( page ) ] : nullptr;
		if( added && added->m_sections > 0 )
			subsection = std::min( subsection, added->m_sections - 1 );

		// every page's model, since the navigation doesn't say which model is which page's: a page left
		// behind starts at its first one again. The page itself fades in, so its rows don't as well.

		for( navigation_t& slot : m_navigation ) {
			if( slot.m_model == invalid_model || slot.m_model == m_handle || subsection < 0 )
				continue;

			slot.m_subsection = subsection;
			m_ui.dirty( slot.m_model, "subsection" );
			jump( slot, subsection, -1, true );
		}

		if( !added )
			return open_list( );

		// the navigation beside it lists the pages as they are now.
		refresh( );
		publish_navigation( );
		unfold_in_navigation( nav_place( false, page ), static_cast< std::size_t >( added->m_sections ) );

		return m_ui.open( added->m_screen );
	}
}
