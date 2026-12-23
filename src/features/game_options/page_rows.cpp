// what the pages list: GameOptionsModel's rows and sub-sections, made from the values and binds it
// read.
#include "game_options_model.h"
#include "callback.h"

#include "option_table.h"
#include "settings/setting_binds.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::game_options {
	namespace {
		// a plain choice's entry, or a value its list doesn't have.
		void fill_choice( option_row_t& row, const option_t& option, float value ) {
			const std::size_t choice = choice_of( option, value );
			if( choice < option.m_choice_count ) {
				copy_text( row.m_value, option.m_choices[ choice ].m_label );
				return;
			}

			const std::string number = format_decimal( value );
			std::snprintf( row.m_value, sizeof( row.m_value ), "Custom (%s)", number.c_str( ) );
		}
	}

	// -- sections and rows --

	std::int32_t GameOptionsModel::find_section( page_t page, const char* label ) const noexcept {
		for( std::size_t index = 0; label && index < m_section_count; ++index ) {
			const option_section_t& section = m_sections[ index ];
			if( section.m_page == static_cast< std::int32_t >( page ) && std::strcmp( section.m_label, label ) == 0 )
				return section.m_index;
		}

		return -1;
	}

	void GameOptionsModel::add_section( page_t page, std::int32_t index, const char* label ) {
		if( m_section_count >= max_sections )
			return;

		option_section_t& section = m_sections[ m_section_count++ ];
		section                   = { };
		section.m_index           = index;
		section.m_page            = static_cast< std::int32_t >( page );
		copy_text( section.m_label, label );
	}

	option_row_t& GameOptionsModel::add_row( std::int32_t id, page_t page, std::int32_t section ) {
		option_row_t& row = m_rows[ m_count++ ];
		row               = { };
		row.m_id          = id;
		row.m_page        = static_cast< std::int32_t >( page );
		row.m_section     = section;

		return row;
	}

	option_row_t& GameOptionsModel::add_heading( page_t page, std::int32_t section, const char* label ) {
		option_row_t& heading = add_row( -1, page, section );
		heading.m_heading     = true;
		copy_text( heading.m_label, label );

		return heading;
	}

	void GameOptionsModel::build( ) {
		m_count         = 0;
		m_section_count = 0;

		std::int32_t page_sections[ page_count ]{ };

		build_options( page_sections );
		build_keys( page_sections[ static_cast< std::size_t >( page_t::controls ) ]++ );
		build_client_rows( page_sections );
	}

	// -- the game's options --

	void GameOptionsModel::build_options( std::int32_t ( &page_sections )[ page_count ] ) {
		const option_t* section_start{ };  // the first shown option of the section being listed
		for( std::size_t index = 0; index < options_size && m_count < max_rows; ++index ) {
			const option_t& option = options[ index ];
			if( !m_values[ index ].m_present )
				continue;

			// a sub-section starts with its first shown option.
			std::int32_t& sections    = page_sections[ static_cast< std::size_t >( option.m_page ) ];
			const bool    new_section = !section_start || section_start->m_page != option.m_page ||
			                         std::strcmp( section_start->m_section, option.m_section ) != 0;
			if( new_section ) {
				section_start = &option;
				if( m_section_count < max_sections )
					add_section( option.m_page, sections++, option.m_section );
			}

			// a heading goes before the first listed option of its sub-section.
			const std::int32_t section = sections - 1;
			if( new_section && m_count < max_rows - 1 )
				add_heading( option.m_page, section, option.m_section );

			fill_option( add_row( static_cast< std::int32_t >( index ), option.m_page, section ), index );
		}
	}

	void GameOptionsModel::fill_option( option_row_t& row, std::size_t index ) {
		// what every kind shows.
		const option_t& option = options[ index ];
		const value_t&  value  = m_values[ index ];

		row.m_kind    = static_cast< std::int32_t >( option.m_kind );
		row.m_number  = value.m_value;
		row.m_minimum = option.m_minimum;
		row.m_maximum = option.m_maximum;
		copy_text( row.m_label, option.m_label );
		copy_text( row.m_description, option.m_description );

		// whether it holds its default.

		float default_number{ };
		row.m_resettable = option.m_kind != option_kind_t::key && default_value( index, default_number );
		row.m_at_default = !row.m_resettable || at_default( index );

		// its value.
		switch( option.m_kind ) {
		case option_kind_t::toggle:
			row.m_on = switched_on( option, value.m_value );
			break;

		case option_kind_t::number: {
			// the value, and its range as on Settings' rows.
			char minimum[ 16 ];
			char maximum[ 16 ];
			number_text( row.m_value, sizeof( row.m_value ), option, value.m_value );
			number_text( minimum, sizeof( minimum ), option, option.m_minimum );
			number_text( maximum, sizeof( maximum ), option, option.m_maximum );
			std::snprintf( row.m_range, sizeof( row.m_range ), "%s to %s", minimum, maximum );
			break;
		}

		case option_kind_t::choice:
			if( option.m_special == special_t::resolution )
				fill_resolution( row );
			else if( option.m_special == special_t::display )
				fill_display( row );
			else
				fill_choice( row, option, value.m_value );

			break;

		case option_kind_t::key:
			build_key_row( row, index );
			break;

		case option_kind_t::bound:
			break;
		}
	}

	void GameOptionsModel::fill_resolution( option_row_t& row ) const {
		resolution_label( row.m_value, sizeof( row.m_value ), m_video.m_width, m_video.m_height );
		if( m_display != display_mode_t::unknown )
			return;

		row.m_disabled = true;
		copy_text( row.m_note, "Pick a display mode first: the game doesn't say which one it runs in." );
	}

	void GameOptionsModel::fill_display( option_row_t& row ) const {
		if( m_display != display_mode_t::unknown ) {
			copy_text( row.m_value, display_choices[ static_cast< std::size_t >( m_display ) ].m_label );
			return;
		}

		copy_text( row.m_value, "Unknown" );
		copy_text( row.m_note, "Pick one to apply it." );
	}

	// -- the key rows --

	void GameOptionsModel::build_key_row( option_row_t& row, std::size_t option ) {
		const char* command = key_command( option );
		row.m_capturing     = m_capturing == option;

		std::string keys;
		for( std::int32_t code = 1; code < key_end; ++code ) {
			if( !settings::bind_has( command_on( code ), command ) )
				continue;

			if( !keys.empty( ) )
				keys += ", ";

			keys += key_label( code );
			if( row.m_key_count < static_cast< std::int32_t >( row_keys ) ) {
				row.m_key_codes[ row.m_key_count ] = code;
				copy_text( row.m_key_names[ row.m_key_count ], key_label( code ) );
			}

			++row.m_key_count;
		}

		// whatever else its keys do: the game runs all of it.
		for( const other_command_t& other : others_of( option ) ) {
			if( row.m_other_count < static_cast< std::int32_t >( row_others ) )
				std::snprintf( row.m_others[ row.m_other_count ], sizeof( row.m_others[ 0 ] ), "%s also does %s",
				               key_label( other.m_code ), label_of_command( other.m_command ).c_str( ) );

			++row.m_other_count;
		}

		// its default keys, and what it shows for the ones it has.
		row.m_resettable = valid( option ) && bound_by_default( command );
		row.m_at_default = !row.m_resettable || at_default( option );

		const char* bound = keys.empty( ) ? "Not bound" : keys.c_str( );
		copy_text( row.m_value, row.m_capturing ? "Press a key" : bound );
		note_last_key( row, option );
	}

	// why the last key couldn't be added, on the row it was for.
	void GameOptionsModel::note_last_key( option_row_t& row, std::size_t option ) const {
		if( m_last_option != option || !m_last_note[ 0 ] )
			return;

		row.m_conflict = true;
		copy_text( row.m_note, m_last_note.data( ) );
	}

	std::vector< GameOptionsModel::other_command_t > GameOptionsModel::others_of( std::size_t option ) const {
		std::vector< other_command_t > others;
		const char*                    command = key_command( option );

		for( std::int32_t code = 1; command && code < key_end; ++code ) {
			const char* current = command_on( code );
			if( !settings::bind_has( current, command ) )
				continue;

			for( const std::string& part : settings::bind_parts( current ) ) {
				if( part != command )
					others.push_back( { code, part } );
			}
		}

		return others;
	}

	// a command the page has a row for by the row's name, any other as it is.
	std::string GameOptionsModel::label_of_command( const std::string& command ) const {
		for( std::size_t position = 0; option_at( position ) != no_option; ++position ) {
			const std::size_t option = option_at( position );
			if( key_option( option ) && command == key_command( option ) )
				return key_label_of( option );
		}

		return command;
	}

	// -- Your keys --

	// every bound key's jobs, wherever they were set up: the game's binds, the Settings rows' and the
	// custom actions', one list after the page's other keys.
	void GameOptionsModel::build_keys( std::int32_t section ) {
		add_section( page_t::controls, section, keys_section );
		if( m_count < max_rows )
			add_heading( page_t::controls, section, keys_section );

		// the ones that wait for a key, then every bound one.
		const std::size_t waiting      = build_waiting_keys( section );
		const bool        none         = m_bound_keys.empty( ) && waiting == 0;
		const bool        under_header = m_count > 0 && m_rows[ m_count - 1 ].m_heading;

		if( none && under_header )
			copy_text( m_rows[ m_count - 1 ].m_note, no_keys );

		for( std::size_t index = 0; index < m_bound_keys.size( ) && m_count < max_rows; ++index ) {
			const bound_key_t& key    = m_bound_keys[ index ];
			const std::size_t  option = key_base + index;

			option_row_t& row = add_row( static_cast< std::int32_t >( option ), page_t::controls, section );

			row.m_kind      = static_cast< std::int32_t >( option_kind_t::bound );
			row.m_capturing = m_capturing == option;
			row.m_owned     = std::any_of( key.m_jobs.begin( ), key.m_jobs.end( ), owned );

			row.m_conflict = !key.m_note.empty( );
			copy_text( row.m_label, key_label( key.m_code ) );
			copy_text( row.m_description, key.m_what );
			copy_text( row.m_note, key.m_note );
			note_last_key( row, option );
		}
	}

	// a Settings row's bind waiting for its first key (add_setting_bind), or one or a custom action
	// waiting for a key (capture_setting_bind), goes first. how many there are.
	std::size_t GameOptionsModel::build_waiting_keys( std::int32_t section ) {
		std::size_t pending{ };
		for( std::size_t option = setting_bind_base; option < client_row_base && m_count < max_rows; ++option ) {
			if( !waiting( option ) )
				continue;

			const bool unbound = keys_of( key_command( option ) ).empty( );

			option_row_t& row = add_row( static_cast< std::int32_t >( option ), page_t::controls, section );
			row.m_kind        = static_cast< std::int32_t >( option_kind_t::bound );
			row.m_capturing   = m_capturing == option;
			copy_text( row.m_label, unbound ? "Not bound" : "Another key" );

			const bool        setting = option < custom_action_base;
			const std::string where   = setting ? setting_section( key_command( option ) ) : "Custom action";
			std::snprintf( row.m_description, sizeof( row.m_description ), "%s \xC2\xB7 %s", key_label_of( option ),
			               where.c_str( ) );

			note_last_key( row, option );
			++pending;
		}

		return pending;
	}

	bool GameOptionsModel::waiting( std::size_t option ) const {
		if( !key_option( option ) )
			return false;
		if( m_capturing == option )
			return true;

		const std::size_t bind = option - setting_bind_base;
		const bool        kept = bind < m_setting_bind_count && m_setting_binds[ bind ].m_kept;
		return kept && keys_of( key_command( option ) ).empty( );
	}

	// -- the client's rows --

	void GameOptionsModel::read_client_rows( ) {
		// what a page's rows are added to.
		struct sink_t {
			GameOptionsModel* m_model;
			page_t            m_page;

			void add( const settings::search_entry_t& entry ) const {
				m_model->add_client_row( m_page, entry );
			}
		};

		m_client_row_count = 0;
		for( std::size_t page = 0; m_client_rows_source && page < page_count; ++page ) {
			sink_t sink{ this, static_cast< page_t >( page ) };
			m_client_rows_source( m_client_rows_context, sink.m_page, member_callback< &sink_t::add >, &sink );
		}
	}

	void GameOptionsModel::add_client_row( page_t page, const settings::search_entry_t& entry ) {
		if( m_client_row_count >= max_client_rows || entry.m_item < 0 )
			return;

		// where it shows.
		client_row_t& row = m_client_rows[ m_client_row_count++ ];
		row               = { };
		row.m_page        = page;
		row.m_setting     = entry.m_item;
		row.m_section     = entry.m_section_index;

		// what it says.
		copy_text( row.m_section_label, entry.m_section ? entry.m_section : "" );
		copy_text( row.m_label, entry.m_label ? entry.m_label : "" );
		copy_text( row.m_description, entry.m_description ? entry.m_description : "" );
		copy_text( row.m_name, entry.m_keywords ? entry.m_keywords : "" );
	}

	std::int32_t GameOptionsModel::client_setting( std::int32_t option ) const noexcept {
		const auto index = static_cast< std::size_t >( option ) - client_row_base;
		if( option < 0 || static_cast< std::size_t >( option ) < client_row_base || index >= m_client_row_count )
			return -1;

		return m_client_rows[ index ].m_setting;
	}

	std::int32_t GameOptionsModel::client_option( std::int32_t setting ) const noexcept {
		for( std::size_t index = 0; setting >= 0 && index < m_client_row_count; ++index ) {
			if( m_client_rows[ index ].m_setting == setting )
				return static_cast< std::int32_t >( client_row_base + index );
		}

		return -1;
	}

	// after build_options and build_keys: the sections they counted.
	void GameOptionsModel::build_client_rows( std::int32_t ( &page_sections )[ page_count ] ) {
		for( std::size_t page = 0; page < page_count; ++page ) {
			m_own_sections[ page ] = page_sections[ page ];
			m_slot_count[ page ]   = 0;
		}

		client_joins_t joins;
		join_client_sections( joins );
		place_client_sections( joins );
		list_client_rows( joins, page_sections );
		order_rows( joins );
	}

	void GameOptionsModel::join_client_sections( client_joins_t& joins ) {
		// none joins yet.
		for( std::size_t page = 0; page < page_count; ++page ) {
			joins.m_split[ page ] = -1;
			for( std::int32_t& section : joins.m_own[ page ] )
				section = -1;
		}

		// a section with the name of one of the page's own joins it.
		for( std::size_t index = 0; index < m_client_row_count; ++index ) {
			const client_row_t& client = m_client_rows[ index ];
			const auto          page   = static_cast< std::size_t >( client.m_page );
			const auto          at     = static_cast< std::size_t >( client.m_section );
			if( at >= max_client_sections )
				continue;

			m_slot_count[ page ]    = std::max( m_slot_count[ page ], at + 1 );
			const std::int32_t join = find_section( client.m_page, client.m_section_label );
			if( join >= 0 )
				joins.m_own[ page ][ at ] = join;
		}
	}

	// a join to the page's last own sub-section is the end of the page; the first other one is where
	// the page's rows split.
	void GameOptionsModel::place_client_sections( client_joins_t& joins ) {
		for( std::size_t page = 0; page < page_count; ++page ) {
			std::int32_t&      split = joins.m_split[ page ];
			const std::int32_t last  = m_own_sections[ page ] - 1;
			std::int32_t       unjoined{ };

			for( std::size_t index = 0; index < m_slot_count[ page ]; ++index ) {
				std::int32_t& at     = joins.m_own[ page ][ index ];
				const bool    joined = at >= 0;
				if( joined && at < last && split < 0 )
					split = at;

				const bool inside = joined && at == split;
				if( joined && !inside )
					at = last;

				// seg: 0 before the split; the end of the page is seg 1 past one.
				settings::page_slot_t& slot = m_slots[ page ][ index ];
				slot.m_seg                  = !inside && split >= 0 ? 1 : 0;
				slot.m_place                = joined ? -1 : m_own_sections[ page ] + unjoined++;
			}
		}
	}

	// each row under its section's heading; the page shows the rows, these keep their places
	// (option_row_t::m_client).
	void GameOptionsModel::list_client_rows( const client_joins_t& joins,
	                                         std::int32_t ( &page_sections )[ page_count ] ) {
		std::int32_t last_section{ -1 };
		page_t       last_page{ };

		for( std::size_t index = 0; index < m_client_row_count && m_count < max_rows; ++index ) {
			const client_row_t& client = m_client_rows[ index ];
			const auto          page   = static_cast< std::size_t >( client.m_page );
			const auto          at     = std::min< std::int32_t >( client.m_section, max_client_sections - 1 );

			const settings::page_slot_t& slot    = m_slots[ page ][ static_cast< std::size_t >( at ) ];
			const std::int32_t           own     = joins.m_own[ page ][ static_cast< std::size_t >( at ) ];
			const std::int32_t           section = slot.m_place >= 0 ? slot.m_place : own;

			// a new section, unless it is joined to one of the page's own (its section and heading are the
			// page's).
			const bool new_section = client.m_page != last_page || at != last_section;
			last_page              = client.m_page;
			last_section           = at;

			if( new_section && slot.m_place >= 0 ) {
				page_sections[ page ]++;
				add_section( client.m_page, section, client.m_section_label );
				if( m_count >= max_rows - 1 )
					break;

				option_row_t& heading = add_heading( client.m_page, section, client.m_section_label );
				heading.m_seg         = slot.m_seg;
				heading.m_client      = true;
			}

			const std::size_t option = client_row_base + index;
			option_row_t&     row    = add_row( static_cast< std::int32_t >( option ), client.m_page, section );
			row.m_seg                = slot.m_seg;
			row.m_client             = true;
			copy_text( row.m_label, client.m_label );
			copy_text( row.m_description, client.m_description );
		}
	}

	// the page's own rows after the split are the page's second part, and every page's rows go in
	// order: its first part, the client's rows that join it, the second part, the rest of the client's.
	void GameOptionsModel::order_rows( const client_joins_t& joins ) {
		for( std::size_t index = 0; index < m_count; ++index ) {
			option_row_t&      row   = m_rows[ index ];
			const std::int32_t split = joins.m_split[ row.m_page ];
			if( !row.m_client && split >= 0 && row.m_section > split )
				row.m_seg = 1;
		}

		const auto part_of  = []( const option_row_t& row ) { return row.m_seg * 2 + ( row.m_client ? 1 : 0 ); };
		const auto in_order = [ part_of ]( const option_row_t& left, const option_row_t& right ) {
			return left.m_page != right.m_page ? left.m_page < right.m_page : part_of( left ) < part_of( right );
		};
		std::stable_sort( m_rows.begin( ), m_rows.begin( ) + static_cast< std::ptrdiff_t >( m_count ), in_order );
	}
}
