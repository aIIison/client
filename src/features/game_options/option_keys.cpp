#include "game_options_model.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "game_options_screen.h"
#include "option_table.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_layout.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

// the key options: the keys the page's actions, the Settings rows' binds and the custom actions are on,
// and binding, moving and clearing them.
namespace p2sr::game_options {
	namespace {
		// what a key does with command added: after the rest, but a held command ("+jump") goes last: the
		// game runs a bind that starts with one again when the key goes up, so the rest of it would run
		// twice.
		std::string with_command( const std::string& previous, const char* command ) {
			if( previous.empty( ) )
				return command;

			if( previous[ 0 ] == '+' && command[ 0 ] != '+' )
				return std::string{ command } + "; " + previous;

			return previous + "; " + command;
		}

		void set_bind( bind_table_t& binds, std::int32_t code, const char* command ) noexcept {
			auto& slot = binds.m_commands[ static_cast< std::size_t >( code ) ];
			copy_text( slot.data( ), slot.size( ), command );
		}
	}

	// the page's own first, then the Settings rows' binds, then the custom actions.
	std::size_t GameOptionsModel::option_at( std::size_t position ) const noexcept {
		if( position < options_size )
			return position;

		position -= options_size;
		if( position < m_setting_bind_count )
			return setting_bind_base + position;

		position -= m_setting_bind_count;
		return position < m_custom_action_count ? custom_action_base + position : no_option;
	}

	bool GameOptionsModel::key_option( std::size_t option ) const noexcept {
		return key_command( option ) != nullptr;
	}

	const char* GameOptionsModel::key_command( std::size_t option ) const noexcept {
		if( valid( option ) )
			return options[ option ].m_kind == option_kind_t::key ? options[ option ].m_variable : nullptr;

		if( option >= custom_action_base ) {
			const std::size_t action = option - custom_action_base;
			return action < m_custom_action_count ? m_custom_actions[ action ].m_command : nullptr;
		}

		if( option < setting_bind_base )
			return nullptr;

		const std::size_t bind = option - setting_bind_base;
		return bind < m_setting_bind_count ? m_setting_binds[ bind ].m_command : nullptr;
	}

	const char* GameOptionsModel::key_label_of( std::size_t option ) const noexcept {
		if( valid( option ) )
			return options[ option ].m_label;

		if( option >= custom_action_base ) {
			const std::size_t action = option - custom_action_base;
			return action < m_custom_action_count ? m_custom_actions[ action ].m_label : "";
		}

		if( option < setting_bind_base )
			return "";

		const std::size_t bind = option - setting_bind_base;
		return bind < m_setting_bind_count ? m_setting_binds[ bind ].m_label : "";
	}

	std::vector< GameOptionsModel::key_command_t > GameOptionsModel::key_commands( ) const {
		std::vector< key_command_t > commands;

		for( std::size_t position = 0; option_at( position ) != no_option; ++position ) {
			const std::size_t option = option_at( position );
			if( !key_command( option ) )
				continue;

			key_command_t found{ };
			found.m_command = key_command( option );
			found.m_label   = key_label_of( option );
			found.m_group   = valid( option ) ? options[ option ].m_group : "";

			found.m_description = valid( option ) ? options[ option ].m_description : "";
			commands.push_back( found );
		}

		return commands;
	}

	// -- the Settings rows' binds --

	std::size_t GameOptionsModel::add_setting_bind( const char* command ) {
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) )
			return no_option;

		// the row as the game's binds would list it, then kept.
		const std::string text = settings::setting_bind( kind, setting.c_str( ) );
		const std::size_t own  = find( text.c_str( ) );
		if( valid( own ) )
			return own;

		const std::size_t found = setting_bind_at( text.c_str( ) );
		if( found == m_setting_bind_count ) {
			if( m_setting_bind_count >= max_setting_binds )
				return no_option;

			m_setting_binds[ m_setting_bind_count++ ] = { };
			copy_text( m_setting_binds[ found ].m_command, text );
		}

		m_setting_binds[ found ].m_kept = true;
		read_setting_binds( );
		build( );

		return find( text.c_str( ) );
	}

	void GameOptionsModel::relist( ) {
		// the setting binds' ids follow their order, which can change here.
		const std::string capturing = command_of( m_capturing );
		const std::string last      = command_of( m_last_option );

		read_setting_binds( );
		read_custom_actions( );
		read_bound_keys( );

		list_again( m_capturing, capturing );
		list_again( m_last_option, last );
		build( );
	}

	std::string GameOptionsModel::command_of( std::size_t option ) const {
		const char* command = key_command( option );
		return command ? command : "";
	}

	void GameOptionsModel::list_again( std::size_t& option, const std::string& command ) const {
		if( option == no_option || option < setting_bind_base )
			return;

		const std::size_t found = find( command.c_str( ) );
		option                  = found < setting_bind_base ? no_option : found;
	}

	void GameOptionsModel::drop_kept( const char* command ) noexcept {
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			if( std::strcmp( m_setting_binds[ index ].m_command, command ) == 0 )
				m_setting_binds[ index ].m_kept = false;
		}
	}

	std::size_t GameOptionsModel::setting_bind_at( const char* command ) const noexcept {
		std::size_t index = 0;
		while( index < m_setting_bind_count && std::strcmp( m_setting_binds[ index ].m_command, command ) != 0 )
			++index;

		return index;
	}

	// the kept rows, then every setting bind on a key, once each.
	void GameOptionsModel::read_setting_binds( ) {
		std::size_t count{ };
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			if( m_setting_binds[ index ].m_kept )
				m_setting_binds[ count++ ] = m_setting_binds[ index ];
		}

		m_setting_bind_count = count;
		for( std::int32_t code = 1; code < bind_code_end; ++code )
			read_binds_on( code );

		for( std::size_t index = 0; index < m_setting_bind_count; ++index )
			name_setting_bind( m_setting_binds[ index ] );

		// by name, so the list doesn't move with the keys.
		const auto by_label = []( const setting_bind_row_t& left, const setting_bind_row_t& right ) {
			return std::strcmp( left.m_label, right.m_label ) < 0;
		};
		const auto first = m_setting_binds.begin( );
		std::sort( first, first + static_cast< std::ptrdiff_t >( m_setting_bind_count ), by_label );
	}

	void GameOptionsModel::read_binds_on( std::int32_t code ) {
		for( const std::string& part : settings::bind_parts( command_on( code ) ) ) {
			settings::bind_kind_t kind{ };
			std::string           setting;
			if( m_setting_bind_count >= max_setting_binds )
				return;

			if( !settings::parse_setting_bind( part.c_str( ), kind, setting ) )
				continue;

			// a bind a key row of the page's own stands for (Slow walk) is listed there.
			const std::string text = settings::setting_bind( kind, setting.c_str( ) );
			if( valid( find( text.c_str( ) ) ) || setting_bind_at( text.c_str( ) ) < m_setting_bind_count )
				continue;

			m_setting_binds[ m_setting_bind_count ] = { };
			copy_text( m_setting_binds[ m_setting_bind_count++ ].m_command, text );
		}
	}

	// named after its Settings row and what the key does.
	void GameOptionsModel::name_setting_bind( setting_bind_row_t& row ) const {
		settings::bind_kind_t kind{ };
		std::string           setting;
		settings::parse_setting_bind( row.m_command, kind, setting );

		// a bind with values names its setting before them.
		settings::value_pair_t pair;
		const bool             values = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair );
		if( values )
			setting = pair.m_name;

		// an option of the pages, a Settings row, or the bare name.
		const Config&         config = m_screen.client( ).config( );
		const std::size_t     option = find( setting.c_str( ) );
		const setting_info_t* info   = config.info( config.find( setting.c_str( ) ) );
		const char*           label  = info ? info->m_label : setting.c_str( );

		if( valid( option ) )
			label = options[ option ].m_label;

		std::string does = values ? settings::values_label( kind, pair ) : settings::bind_kind_label( kind );
		does[ 0 ]        = lowercase( does[ 0 ] );
		std::snprintf( row.m_label, sizeof( row.m_label ), "%s: %s", label, does.c_str( ) );
	}

	// -- reading the binds --

	const char* GameOptionsModel::command_on( std::int32_t code ) const noexcept {
		return m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
	}

	custom_actions::CustomActions& GameOptionsModel::custom_actions( ) const noexcept {
		return m_screen.client( ).get< custom_actions::CustomActions >( );
	}

	void GameOptionsModel::read_custom_actions( ) {
		m_custom_action_count = 0;

		for( const custom_actions::action_t& action : custom_actions( ).actions( ) ) {
			custom_action_row_t& row = m_custom_actions[ m_custom_action_count++ ];
			row                      = { };
			copy_text( row.m_command, custom_actions::action_bind( action.m_id ) );
			copy_text( row.m_label, action.m_name );
		}
	}

	void GameOptionsModel::read_binds( ) {
		const EngineBridge& game = m_screen.client( ).game( );
		m_binds                  = { };

		for( std::int32_t code = 1; code < bind_code_end; ++code )
			set_bind( m_binds, code, game.key_binding( code ) );

		read_setting_binds( );
		read_custom_actions( );
		read_bound_keys( );
	}

	void GameOptionsModel::read_bound_keys( ) {
		m_bound_keys = bound_keys( m_binds, custom_actions( ).actions( ), member_callback< &GameOptionsModel::key_text >,
		                           this );
		if( m_bound_keys.size( ) > max_bound_keys )
			m_bound_keys.resize( max_bound_keys );
	}

	// each command by its row's name on Keys & mouse, a setting bind with its section.
	bool GameOptionsModel::key_text( const std::string& command, key_text_t& named ) const {
		for( std::size_t position = 0; option_at( position ) != no_option; ++position ) {
			const std::size_t option = option_at( position );
			if( !key_option( option ) || command != key_command( option ) )
				continue;

			named.m_label = key_label_of( option );
			named.m_own   = option < options_size;
			named.m_where = setting_section( command.c_str( ) );

			return true;
		}

		return false;
	}

	std::string GameOptionsModel::setting_section( const char* command ) const {
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) )
			return { };

		settings::value_pair_t pair;
		if( settings::number_bind( kind ) && settings::parse_value_pair( setting, pair ) )
			setting = pair.m_name;

		// a game option's section by the layout, else the Settings row's.
		const settings::layout_section_t* shown   = nullptr;
		const char*                       section = nullptr;
		const Config&                     config  = m_screen.client( ).config( );

		if( settings::find_layout_row( setting.c_str( ), &shown ) )
			section = shown->m_label;
		else if( const setting_info_t* const info = config.info( config.find( setting.c_str( ) ) ) )
			section = settings::section_label( settings::shown_section( *info ) );

		return section && section[ 0 ] ? section : "Settings";
	}

	const bound_key_t* GameOptionsModel::bound_key( std::size_t option ) const noexcept {
		if( option < key_base || option - key_base >= m_bound_keys.size( ) )
			return nullptr;

		return &m_bound_keys[ option - key_base ];
	}

	bool GameOptionsModel::remove_other( std::size_t option, std::size_t index ) {
		const std::vector< other_command_t > others = others_of( option );
		if( index >= others.size( ) )
			return false;

		const other_command_t& other  = others[ index ];
		const std::string      text   = label_of_command( other.m_command ) + " taken off " + key_label( other.m_code );
		const before_t         before = before_edit( );
		const bool             done   = take_off( other.m_code, other.m_command.c_str( ) );
		keep_undo( before, text.c_str( ) );
		relist( );

		return done;
	}

	// -- binding a key --

	bool GameOptionsModel::bind( std::int32_t code, const char* command ) {
		const char* name = settings::engine_key_name( code );
		if( !name || !command || std::strchr( command, '"' ) )
			return false;

		// a longer line would lose its end.
		char line[ max_bind_length ];
		if( std::strlen( command ) + std::strlen( name ) + 16 > sizeof( line ) )
			return false;

		if( command[ 0 ] )
			std::snprintf( line, sizeof( line ), "bind \"%s\" \"%s\"", name, command );
		else
			std::snprintf( line, sizeof( line ), "unbind \"%s\"", name );

		if( !run( line ) )
			return false;

		set_bind( m_binds, code, command );
		return true;
	}

	bool GameOptionsModel::begin_capture( std::size_t index ) {
		if( !key_option( index ) && !bound_key( index ) )
			return false;

		m_capturing = index;
		build( );

		return true;
	}

	void GameOptionsModel::cancel_capture( ) {
		if( m_capturing == no_option )
			return;

		m_capturing = no_option;
		build( );
	}

	bool GameOptionsModel::capture_key( std::int32_t code ) {
		if( !capturing( ) )
			return false;

		if( code == sdk::KEY_ESCAPE ) {
			cancel_capture( );
			return false;
		}

		// keys the engine can't bind keep the capture waiting.
		if( !bindable( code ) || !settings::engine_key_name( code ) )
			return false;

		return add_key( code );
	}

	bool GameOptionsModel::add_key( std::int32_t code ) {
		const std::size_t index = m_capturing;
		m_capturing             = no_option;
		if( bound_key( index ) )
			return move_key( index, code );

		const char* command = key_command( index );
		m_last_note[ 0 ]    = '\0';
		m_last_option       = index;

		// a key the action has already: nothing to send.
		if( on_key( code, command ) ) {
			build( );
			return true;
		}

		// added to what the key does already.
		const std::string text   = std::string{ key_label( code ) } + " does " + key_label_of( index );
		const before_t    before = before_edit( );
		const bool        done   = give_key( code, command );
		keep_undo( before, text.c_str( ) );

		if( done )
			drop_kept( command );
		else
			refuse_key( index, code );

		relist( );
		return done;
	}

	// a custom action that works in one place gets the key for itself there; any other command goes on its bind.
	bool GameOptionsModel::give_key( std::int32_t code, const char* command ) {
		std::uint32_t id{ };
		if( !custom_actions::parse_action_bind( command, id ) )
			return also_bind( code, command );

		custom_actions::CustomActions&        actions = custom_actions( );
		const custom_actions::action_t* const action  = actions.find( id );

		if( !action || action->m_place.empty( ) )
			return also_bind( code, command );

		return actions.add_key( id, code );
	}

	// and off again, wherever the command is.
	bool GameOptionsModel::take_key( std::int32_t code, const char* command ) {
		if( settings::bind_has( command_on( code ), command ) )
			return take_off( code, command );

		std::uint32_t id{ };
		return custom_actions::parse_action_bind( command, id ) && custom_actions( ).remove_key( id, code );
	}

	// whether a key has the command: on its bind, or as the custom action's own.
	bool GameOptionsModel::on_key( std::int32_t code, const char* command ) const {
		if( settings::bind_has( command_on( code ), command ) )
			return true;

		std::uint32_t id{ };
		if( !custom_actions::parse_action_bind( command, id ) )
			return false;

		const custom_actions::action_t* const action = custom_actions( ).find( id );
		return action && std::find( action->m_keys.begin( ), action->m_keys.end( ), code ) != action->m_keys.end( );
	}

	// why the last key couldn't be added, for the row it was for.
	void GameOptionsModel::refuse_key( std::size_t option, std::int32_t code ) {
		m_last_option = option;
		std::snprintf( m_last_note.data( ), m_last_note.size( ), "%s can't do any more", key_label( code ) );
	}

	bool GameOptionsModel::remove_key( std::size_t index, std::int32_t code ) {
		if( !key_option( index ) || !bindable( code ) )
			return false;

		const char* command = key_command( index );
		if( !on_key( code, command ) )
			return false;

		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		const std::string text   = std::string{ key_label_of( index ) } + " taken off " + key_label( code );
		const before_t    before = before_edit( );
		const bool        done   = take_key( code, command );
		keep_undo( before, text.c_str( ) );
		drop_kept( command );
		relist( );

		return done;
	}

	// -- taking keys off --

	bool GameOptionsModel::clear_key( std::size_t index ) {
		if( bound_key( index ) )
			return clear_bound( index );

		// a Settings row's bind or a custom action waiting in Your keys for another key: Clear only stops
		// the wait.
		if( m_capturing == index && index >= setting_bind_base && !keys_of( key_command( index ) ).empty( ) ) {
			cancel_capture( );
			return true;
		}

		if( !key_option( index ) )
			return false;

		if( m_capturing == index )
			m_capturing = no_option;
		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		const std::string command = key_command( index );
		const std::string text    = std::string{ "Cleared the keys of " } + key_label_of( index );

		const before_t before = before_edit( );
		const bool     done   = unbind_command( command.c_str( ) );
		keep_undo( before, text.c_str( ) );

		return done;
	}

	bool GameOptionsModel::unbind_command( const char* command ) {
		const bool done = take_off_all( command );

		drop_kept( command );
		relist( );

		return done;
	}

	// -- the game's own keys --

	// exactly the game's keys: each key has the action when it is one of them.
	bool GameOptionsModel::keys_at_default( const char* command ) const noexcept {
		for( std::int32_t code = 1; code < bind_code_end; ++code ) {
			bool expected{ };
			for( const default_bind_t& bind : default_binds ) {
				if( std::strcmp( bind.m_command, command ) == 0 && settings::key_named( bind.m_key ) == code )
					expected = true;
			}

			if( expected != settings::bind_has( command_on( code ), command ) )
				return false;
		}

		return true;
	}

	bool GameOptionsModel::reset_keys( std::size_t index ) {
		const char* command = options[ index ].m_variable;
		if( m_capturing == index )
			m_capturing = no_option;
		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		// off every key, then on the game's, after what those do already.
		bool done = take_off_all( command );

		for( const default_bind_t& bind : default_binds ) {
			if( std::strcmp( bind.m_command, command ) == 0 )
				done = also_bind( settings::key_named( bind.m_key ), command ) && done;
		}

		relist( );
		return done;
	}

	// -- moving a key of Your keys --

	bool GameOptionsModel::move_key( std::size_t option, std::int32_t code ) {
		const bound_key_t* found = bound_key( option );
		if( !found )
			return false;

		const bound_key_t key = *found;
		m_last_note[ 0 ]      = '\0';
		m_last_option         = no_option;

		if( code == key.m_code ) {
			build( );
			return true;
		}

		// the key's jobs join what the new key does, as one undoable edit.
		const std::string text   = std::string{ key_label( key.m_code ) } + " moved to " + key_label( code );
		const before_t    before = before_edit( );

		bool done = move_binds( key, code );
		done      = move_actions( key, code ) && done;

		keep_undo( before, text.c_str( ) );
		relist( );

		if( !done ) {
			refuse_key( option, code );
			build( );
		}

		return done;
	}

	// the actions that have the key and the "Key does..." steps on it: to another key, or away for sdk::KEY_NONE.
	bool GameOptionsModel::move_actions( const bound_key_t& key, std::int32_t code ) {
		custom_actions::CustomActions& actions = custom_actions( );
		bool                           done    = true;

		for( const key_job_t& job : key.m_jobs ) {
			if( job.m_own_key ) {
				done = actions.remove_key( job.m_action, key.m_code ) && done;

				if( code != sdk::KEY_NONE )
					done = actions.add_key( job.m_action, code ) && done;
			}

			if( job.m_source == key_source_t::remap && code != sdk::KEY_NONE )
				done = actions.set_remap_key( job.m_action, job.m_step, code ) && done;
		}

		if( code != sdk::KEY_NONE )
			return done;

		// a step taken away moves the ones after it, so the last goes first.
		for( auto job = key.m_jobs.rbegin( ); job != key.m_jobs.rend( ); ++job ) {
			if( job->m_source == key_source_t::remap )
				done = actions.remove_step( job->m_action, job->m_step ) && done;
		}

		return done;
	}

	bool GameOptionsModel::move_binds( const bound_key_t& key, std::int32_t code ) {
		const std::vector< std::string > parts = settings::bind_parts( command_on( key.m_code ) );
		if( parts.empty( ) )
			return true;

		for( const std::string& part : parts ) {
			if( !also_bind( code, part.c_str( ) ) )
				return false;
		}

		return bind( key.m_code, "" );
	}

	bool GameOptionsModel::clear_bound( std::size_t option ) {
		const bound_key_t* found = bound_key( option );
		if( !found )
			return false;

		const bound_key_t key = *found;
		if( m_capturing == option )
			m_capturing = no_option;

		const std::string text   = std::string{ "Cleared " } + key_label( key.m_code );
		const before_t    before = before_edit( );

		bool done = !command_on( key.m_code )[ 0 ] || bind( key.m_code, "" );
		done      = move_actions( key, sdk::KEY_NONE ) && done;

		keep_undo( before, text.c_str( ) );
		relist( );

		return done;
	}

	// after what the key does already.
	bool GameOptionsModel::also_bind( std::int32_t code, const char* command ) {
		if( !bindable( code ) )
			return false;

		const std::string previous = command_on( code );
		if( settings::bind_has( previous.c_str( ), command ) )
			return true;

		return bind( code, with_command( previous, command ).c_str( ) );
	}

	bool GameOptionsModel::clear_command( const char* command ) {
		if( !command || !command[ 0 ] )
			return false;

		const EngineBridge& game = m_screen.client( ).game( );
		bool                found{ };

		for( std::int32_t code = 1; code < bind_code_end; ++code ) {
			// the engine's own bind: Keys & mouse may never have opened, so m_binds can still be empty.
			const char* const current = game.key_binding( code );
			if( !settings::bind_has( current, command ) )
				continue;

			found = true;
			if( !bind( code, settings::bind_without( current, command ).c_str( ) ) )
				return false;
		}

		if( !found )
			return false;

		drop_kept( command );
		relist( );
		return true;
	}

	// -- a command's keys --

	std::string GameOptionsModel::keys_of( const char* command ) const {
		return key_names_of( command, settings::engine_key_name );
	}

	std::string GameOptionsModel::key_labels_of( const char* command ) const {
		return key_names_of( command, settings::key_display_name );
	}

	std::string GameOptionsModel::key_names_of( const char* command,
	                                            const char* ( *name )( std::int32_t ) noexcept ) const {
		std::string keys;
		for( std::int32_t code = 1; code < bind_code_end; ++code ) {
			const char* key = name( code );
			if( !key || !on_key( code, command ) )
				continue;

			if( !keys.empty( ) )
				keys += ", ";

			keys += key;
		}

		return keys;
	}
}
