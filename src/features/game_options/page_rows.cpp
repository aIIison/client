#include "game_options_model.h"

#include "option_table.h"
#include "settings/setting_binds.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// what Keys & mouse lists of its own: the key rows, and Your keys, made from the binds the model read.
namespace p2sr::game_options {
	option_row_t& GameOptionsModel::add_row( std::int32_t id, option_kind_t kind ) {
		option_row_t& row = m_rows[ m_count++ ];
		row               = { };
		row.m_id          = id;
		row.m_kind        = static_cast< std::int32_t >( kind );

		return row;
	}

	void GameOptionsModel::add_heading( const char* label ) {
		option_row_t& heading = add_row( -1, option_kind_t::key );
		heading.m_heading     = true;
		copy_text( heading.m_label, label );
	}

	void GameOptionsModel::build( ) {
		m_count = 0;

		// the keys, each group under its heading.
		const char* group = "";
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			if( option.m_kind != option_kind_t::key )
				continue;

			if( std::strcmp( group, option.m_group ) != 0 ) {
				group = option.m_group;
				add_heading( group );
			}

			option_row_t& row = add_row( static_cast< std::int32_t >( index ), option.m_kind );
			copy_text( row.m_label, option.m_label );
			copy_text( row.m_description, option.m_description );
			build_key_row( row, index );
		}

		build_keys( );
	}

	// -- the key rows --

	void GameOptionsModel::build_key_row( option_row_t& row, std::size_t option ) {
		const char* command = key_command( option );
		row.m_capturing     = m_capturing == option;

		for( std::int32_t code = 1; code < bind_code_end; ++code ) {
			if( !settings::bind_has( command_on( code ), command ) )
				continue;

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

		// whether it has its default keys.
		row.m_resettable = valid( option ) && bound_by_default( command );
		row.m_at_default = !row.m_resettable || at_default( option );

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

		for( std::int32_t code = 1; command && code < bind_code_end; ++code ) {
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
	void GameOptionsModel::build_keys( ) {
		const std::size_t heading = m_count;
		add_heading( keys_section );

		// the ones that wait for a key, then every bound one.
		const std::size_t waiting = build_waiting_keys( );
		if( m_bound_keys.empty( ) && waiting == 0 )
			copy_text( m_rows[ heading ].m_note, no_keys );

		for( std::size_t index = 0; index < m_bound_keys.size( ) && m_count < max_rows; ++index ) {
			const bound_key_t& key    = m_bound_keys[ index ];
			const std::size_t  option = key_base + index;

			option_row_t& row = add_row( static_cast< std::int32_t >( option ), option_kind_t::bound );
			row.m_capturing   = m_capturing == option;
			row.m_owned       = std::any_of( key.m_jobs.begin( ), key.m_jobs.end( ), owned );

			row.m_conflict = !key.m_note.empty( );
			copy_text( row.m_label, key_label( key.m_code ) );
			copy_text( row.m_description, key.m_what );
			copy_text( row.m_note, key.m_note );
			note_last_key( row, option );
		}
	}

	// a Settings row's bind waiting for its first key (add_setting_bind), or one or a custom action
	// waiting for a key (capture_setting_bind), goes first. how many there are.
	std::size_t GameOptionsModel::build_waiting_keys( ) {
		std::size_t pending{ };
		for( std::size_t option = setting_bind_base; option < key_base && m_count < max_rows; ++option ) {
			if( !waiting( option ) )
				continue;

			const bool unbound = keys_of( key_command( option ) ).empty( );

			option_row_t& row = add_row( static_cast< std::int32_t >( option ), option_kind_t::bound );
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
}
