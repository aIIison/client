// the old key settings and commands, moved into the game's binds.
#include "old_keys.h"

#include "find_or_add.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string>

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

	std::size_t move_old_commands( const sources_t& sources ) {
		if( !sources.m_binding || !sources.m_command )
			return 0;

		std::size_t bound{ };
		for( std::int32_t code = 0; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* held = sources.m_binding( sources.m_context, code );
			const char* name = held && held[ 0 ] ? settings::engine_key_name( code ) : nullptr;
			if( !name )
				continue;

			// its parts, each old command by what does the same now.
			std::string bind;
			bool        moved{ };

			for( const std::string& part : settings::bind_parts( held ) ) {
				const std::string current = current_command( part );

				moved = moved || current != part;
				bind += ( bind.empty( ) ? "" : "; " ) + current;
			}

			const std::string line = std::string{ "bind \"" } + name + "\" \"" + bind + "\"";
			if( moved && sources.m_command( sources.m_context, line.c_str( ) ) )
				++bound;
		}

		return bound;
	}

	namespace {
		// added (never listed) so the values a file kept are read; state, so the mark and the old values
		// are written together.
		setting_id_t add_kept( Config& config, setting_info_t info ) {
			info.m_store = setting_store_t::state;
			return find_or_add( config, info );
		}
	}

	std::size_t move_old_keys( Config& config, const sources_t& sources ) {
		if( !sources.m_binding || !sources.m_command )
			return 0;

		// the mark that the move is done.
		setting_info_t mark{ };
		mark.m_name        = old_keys_moved_setting;
		mark.m_owner       = "client";
		mark.m_section     = "Binds";
		mark.m_label       = "Old keys moved";
		mark.m_description = "Whether the client's old key settings became game binds.";
		mark.m_type        = setting_type_t::toggle;

		const setting_id_t moved = add_kept( config, mark );
		if( moved == invalid_setting || config.toggle( moved ) )
			return 0;

		std::size_t bound{ };
		for( const old_key_t& old : old_keys ) {
			setting_info_t info{ };
			info.m_name        = old.m_setting;
			info.m_owner       = "client";
			info.m_section     = "Binds";
			info.m_label       = old.m_command;
			info.m_description = "A key from before every key became a game bind, moved there once.";
			info.m_type        = setting_type_t::key;
			info.m_default     = static_cast< double >( old.m_default );

			const setting_id_t setting = add_kept( config, info );
			const std::int32_t code    = setting != invalid_setting ? config.key( setting ) : settings::key_none;

			// back to its default, which the file leaves out.
			config.reset( setting );
			if( code == settings::key_none )
				continue;

			// bound, unless the key does it already.
			const char* name = settings::engine_key_name( code );
			const char* held = sources.m_binding( sources.m_context, code );
			if( !name || settings::bind_has( held, old.m_command ) )
				continue;

			char line[ 96 ];
			std::snprintf( line, sizeof( line ), "bind \"%s\" \"%s\"", name, old.m_command );
			if( sources.m_command( sources.m_context, line ) )
				++bound;
		}

		config.set_toggle( moved, true );
		return bound;
	}
}
