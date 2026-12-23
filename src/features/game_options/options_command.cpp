// p2sr_options: the game's options read and set from the console, for the game tests.
#include "game_options_screen.h"

#include "settings/settings_keys.h"
#include "text.h"

#include <string>

namespace p2sr::game_options {
	namespace {
		// a place of the key map by its name; Everywhere for one it doesn't know.
		map_place_t place_named( const char* name ) {
			for( std::size_t index = 0; index < map_place_count; ++index ) {
				const auto place = static_cast< map_place_t >( index );
				if( equal_without_case( map_place_label( place ), name ) )
					return place;
			}

			return map_place_t::everywhere;
		}
	}

	void GameOptionsScreen::command( int count, const char* const* arguments, print_fn_t print, void* context ) {
		const std::string verb  = count >= 2 && arguments[ 1 ] ? arguments[ 1 ] : "";
		const char*       name  = count > 2 && arguments[ 2 ] ? arguments[ 2 ] : "";
		const char*       value = count > 3 && arguments[ 3 ] ? arguments[ 3 ] : "";

		// a job for a place, as the key map gives it.
		if( verb == "give" && count == 5 ) {
			KeyEditor  editor{ m_model };
			const bool done = editor.give( settings::key_named( value ), name, place_named( arguments[ 4 ] ), false );
			map_changed( );

			const std::string given = std::string( done ? "gave " : "couldn't give " ) + value + " " + name;
			print( context, ( "[p2sr] game options: " + given + " in " + arguments[ 4 ] ).c_str( ) );
			return;
		}

		const std::string text = "[p2sr] game options: " + run_command( verb, count, name, value );
		print( context, text.c_str( ) );
	}

	std::string GameOptionsScreen::run_command( const std::string& verb, int count, const char* name,
	                                            const char* value ) {
		// the page's rows.
		if( verb == "refresh" ) {
			m_model.refresh( );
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

		if( verb == "undo" ) {
			const std::string undone = m_model.undo_text( );
			on_undo( );
			return "undid: " + undone;
		}

		if( verb == "keys" && count == 3 )
			return std::string( name ) + " is on: " + m_model.keys_of( name );

		return "usage: p2sr_options refresh | check | set <variable> <value> | bind <command> <key> | unbind "
		       "<command> <key> | clear <command> | keys <command> | give <command> <key> <place> | undo";
	}
}
