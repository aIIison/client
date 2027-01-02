#include "old_keys.h"

#include "bridge/engine_bridge.h"
#include "console.h"
#include "find_or_add.h"
#include "game_options_model.h"
#include "settings/settings_keys.h"
#include "text.h"
#include "ui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// the old key settings and commands, moved into the game's binds.
namespace p2sr::game_options {
	std::string current_command( const std::string& command ) {
		for( const old_command_t& old : old_commands ) {
			const std::size_t length = std::strlen( old.m_old );

			// a whole command.
			if( command == old.m_old )
				return old.m_command;

			// or the start of one.
			if( old.m_old[ length - 1 ] == ' ' && starts_with( command, old.m_old ) )
				return old.m_command + command.substr( length );
		}

		return command;
	}

	namespace {
		// what an old setting reads as when the file has no line for it. 0 is a key the player cleared.
		constexpr std::int32_t not_named{ -1 };

		// what a command of a bind becomes: itself, unless it is replaced.
		using replace_fn_t = std::string ( * )( const std::string& command );

		// binds every key again that holds a command to be replaced, with its other commands. returns how many.
		std::size_t replace_commands( EngineBridge& game, replace_fn_t replace ) {
			std::size_t bound{ };
			for( std::int32_t code = 0; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				const char* held = game.key_binding( code );
				const char* name = held && held[ 0 ] ? settings::engine_key_name( code ) : nullptr;
				if( !name )
					continue;

				// its parts, each by what takes its place.
				std::string bind;
				bool        replaced{ };

				for( const std::string& part : settings::bind_parts( held ) ) {
					const std::string current = replace( part );

					replaced = replaced || current != part;
					bind += ( bind.empty( ) ? "" : "; " ) + current;
				}

				const std::string line = std::string{ "bind \"" } + name + "\" \"" + bind + "\"";
				if( replaced && game.run_command( line.c_str( ) ) )
					++bound;
			}

			return bound;
		}

		// the game's own restart. with an argument it is another command ("restart_level 1").
		bool game_restart( const std::string& command ) {
			return equal_without_case( command, "restart_level" );
		}

		// a first start also puts Restart in the place of the game's own.
		std::string first_start_command( const std::string& command ) {
			return game_restart( command ) ? "p2sr_restart" : current_command( command );
		}

		// whether a bind does this command after a first start. the game may still show the bind from before it.
		bool runs_command( const char* bind, const char* command ) {
			for( const std::string& part : settings::bind_parts( bind ) ) {
				if( first_start_command( part ) == command )
					return true;
			}

			return false;
		}

		// whether any key does.
		bool any_key_runs( EngineBridge& game, const char* command ) {
			for( std::int32_t code = 0; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				if( runs_command( game.key_binding( code ), command ) )
					return true;
			}

			return false;
		}

		// whether the player has nothing on a key: it is empty, or does what the game binds to R by itself.
		bool free_key( const char* held ) noexcept {
			return !held || !held[ 0 ] || std::strcmp( held, "swap_ss_input" ) == 0;
		}
	}

	std::size_t move_old_commands( EngineBridge& game ) {
		return replace_commands( game, current_command );
	}

	bool game_restart_bound( EngineBridge& game ) {
		for( std::int32_t code = 0; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const std::vector< std::string > parts = settings::bind_parts( game.key_binding( code ) );
			if( std::any_of( parts.begin( ), parts.end( ), game_restart ) )
				return true;
		}

		return false;
	}

	std::size_t move_old_keys( Config& config, EngineBridge& game ) {
		// the mark that the move is done, kept with the old values so they are written together.
		setting_info_t mark{ };
		mark.m_name        = old_keys_moved_setting;
		mark.m_owner       = "client";
		mark.m_section     = "Binds";
		mark.m_label       = "Old keys moved";
		mark.m_description = "Whether the client's old key settings became game binds.";
		mark.m_type        = setting_type_t::toggle;

		const setting_id_t moved = find_or_add_old( config, mark );
		if( moved == invalid_setting || config.toggle( moved ) )
			return 0;

		// the keys that restarted with the game's own command.
		std::size_t bound = replace_commands( game, first_start_command );

		for( const old_key_t& old : old_keys ) {
			setting_info_t info{ };
			info.m_name        = old.m_setting;
			info.m_owner       = "client";
			info.m_section     = "Binds";
			info.m_label       = old.m_command;
			info.m_description = "A key from before every key became a game bind, moved there once.";
			info.m_type        = setting_type_t::key;
			info.m_default     = static_cast< double >( not_named );

			const setting_id_t setting = find_or_add_old( config, info );
			const std::int32_t named   = setting != invalid_setting ? config.key( setting ) : sdk::KEY_NONE;

			// back to its default, which the file leaves out.
			config.reset( setting );

			// the key the file names, or else the one a first start may give it.
			const bool         picked = named != not_named;
			const std::int32_t code   = picked ? named : old.m_default;
			if( code == sdk::KEY_NONE )
				continue;

			// bound, unless the key does it already.
			const char* name = settings::engine_key_name( code );
			const char* held = game.key_binding( code );
			if( !name || runs_command( held, old.m_command ) )
				continue;

			// nobody picked a default key: it is bound only while it is free and no other key runs the command.
			if( !picked && ( !free_key( held ) || any_key_runs( game, old.m_command ) ) )
				continue;

			char line[ 96 ];
			std::snprintf( line, sizeof( line ), "bind \"%s\" \"%s\"", name, old.m_command );
			if( game.run_command( line ) )
				++bound;
		}

		config.set_toggle( moved, true );
		return bound;
	}

	// -- when they move --

	OldKeys::OldKeys( ) : SelfAdding{ "old_keys", stage_t::settings } {
	}

	void OldKeys::install( ) {
		listen< &OldKeys::on_level_start >( );
	}

	void OldKeys::on_level_start( const level_start_event_t& ) {
		if( m_moved )
			return;

		m_moved = true;

		const bool restarted = game_restart_bound( game( ) );
		move_old_commands( game( ) );
		const std::size_t moved = move_old_keys( config( ), game( ) );

		// tell the player how many keys changed.
		if( moved > 0 )
			console_detail( "[p2sr] binds: %u key%s got the client's commands (the Keys & mouse page lists them)\n",
			                static_cast< unsigned >( moved ), moved == 1 ? "" : "s" );

		// a key that restarted only the level starts a whole run again from now on.
		if( moved > 0 && restarted )
			ui( ).toast( restart_moved_text, toast_t::warning );
	}
}
