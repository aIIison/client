// p2sr_options: the pages' options read and set from the console, for the game tests.
#include "game_options_screen.h"

#include "settings/settings_keys.h"

#include <string>

namespace p2sr::game_options {
	void GameOptionsScreen::command( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const std::string verb  = count >= 2 && arguments[ 1 ] ? arguments[ 1 ] : "";
		const char*       name  = count > 2 && arguments[ 2 ] ? arguments[ 2 ] : "";
		const char*       value = count > 3 && arguments[ 3 ] ? arguments[ 3 ] : "";

		const std::string text = "[p2sr] game options: " + run_command( verb, count, name, value );
		print( context, text.c_str( ) );
	}

	std::string GameOptionsScreen::run_command( const std::string& verb, int count, const char* name,
	                                            const char* value ) {
		// the page's rows.
		if( verb == "refresh" ) {
			m_model.refresh( );
			show_client_rows( );
			publish( );
			return std::to_string( *m_model.row_count( ) ) + " rows";
		}

		if( verb == "check" )
			return std::to_string( m_model.mismatches( ) ) + " values differ from the game's";

		// an option.
		if( verb == "set" && count == 4 ) {
			const bool done = m_model.set_value( m_model.find( name ), value );
			publish( );
			return std::string( done ? "set " : "couldn't set " ) + name + " to " + value;
		}

		// an action's keys. a Settings row's bind gets its row, as its menu's Bind does.
		if( verb == "bind" && count == 4 ) {
			std::size_t option = m_model.find( name );
			if( option == GameOptionsModel::option_count( ) )
				option = m_model.add_setting_bind( name );

			const bool done = m_model.begin_capture( option ) && m_model.capture_key( settings::key_named( value ) );
			m_model.cancel_capture( );
			publish( );
			return std::string( done ? "bound " : "couldn't bind " ) + value + " to " + name;
		}

		if( verb == "unbind" && count == 4 ) {
			const bool done = m_model.remove_key( m_model.find( name ), settings::key_named( value ) );
			publish( );
			return std::string( done ? "unbound " : "couldn't unbind " ) + value + " from " + name;
		}

		if( verb == "clear" && count == 3 ) {
			const bool done = m_model.clear_key( m_model.find( name ) );
			publish( );
			return std::string( done ? "cleared " : "couldn't clear " ) + name;
		}

		if( verb == "keys" && count == 3 )
			return std::string( name ) + " is on: " + m_model.keys_of( name );

		return "usage: p2sr_options refresh | check | set <variable> <value> | bind <command> <key> | unbind "
		       "<command> <key> | clear <command> | keys <command>";
	}
}
