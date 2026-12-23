#include "old_keys.h"

#include "find_or_add.h"
#include "settings/settings_keys.h"

#include <cstdio>
#include <string>

namespace p2sr::game_options {
	std::size_t move_old_commands( const sources_t& sources ) {
		if( !sources.m_binding || !sources.m_command )
			return 0;

		std::size_t bound{ };
		for( std::int32_t code = 0; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* held = sources.m_binding( sources.m_context, code );
			const char* name = held && held[ 0 ] ? settings::engine_key_name( code ) : nullptr;
			if( !name )
				continue;

			std::string bind;
			bool        moved{ };

			for( std::string part : settings::bind_parts( held ) ) {
				for( const old_command_t& old : old_commands ) {
					if( part == old.m_old ) {
						part  = old.m_command;
						moved = true;
					}
				}

				bind += ( bind.empty( ) ? "" : "; " ) + part;
			}

			const std::string line = std::string{ "bind \"" } + name + "\" \"" + bind + "\"";
			if( moved && sources.m_command( sources.m_context, line.c_str( ) ) )
				++bound;
		}

		return bound;
	}

	namespace {
		// added (never listed) so the values a file kept are read; state, so
		// the mark and the old values are written together.
		setting_id_t add_kept( Config& config, setting_info_t info ) {
			info.m_store = setting_store_t::state;
			return find_or_add( config, info );
		}
	}

	std::size_t move_old_keys( Config& config, const sources_t& sources ) {
		if( !sources.m_binding || !sources.m_command )
			return 0;

		const setting_id_t moved = add_kept( config, { old_keys_moved_setting, "client", "Binds", "Old keys moved",
		                                               "Whether the client's old key settings became game binds.",
		                                               setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
		if( moved == invalid_setting || config.toggle( moved ) )
			return 0;

		std::size_t bound{ };
		for( const old_key_t& old : old_keys ) {
			const setting_id_t setting =
			    add_kept( config, { old.m_setting, "client", "Binds", old.m_command,
			                        "A key from before every key became a game bind, moved there once.",
			                        setting_type_t::key, static_cast< double >( old.m_default ), 0.0, 0.0, nullptr } );
			const std::int32_t code = setting != invalid_setting ? config.key( setting ) : settings::key_none;

			// back to its default, which the file leaves out.
			config.reset( setting );
			if( code == settings::key_none )
				continue;

			const char* name = settings::engine_key_name( code );
			const char* held = sources.m_binding( sources.m_context, code );
			char        line[ 96 ];

			if( name && !settings::bind_has( held, old.m_command ) &&
			    std::snprintf( line, sizeof( line ), "bind \"%s\" \"%s\"", name, old.m_command ) > 0 &&
			    sources.m_command( sources.m_context, line ) )
				++bound;
		}

		config.set_toggle( moved, true );
		return bound;
	}
}
