#include "ready_binds.h"

#include "bridge/engine_bridge.h"
#include "demos/recorded_commands.h"
#include "report.h"
#include "settings_keys.h"

#include <algorithm>
#include <cstddef>

// which keys could change a gameplay setting, for the demos.
namespace p2sr::settings {
	namespace {
		// by bind_kind_t.
		constexpr const char* kind_names[]{ "toggle", "hold_on", "hold_off", "switch", "hold_second", "hold_first" };

		std::uint32_t hash_binds( const EngineBridge& game ) noexcept {
			std::uint32_t hash{ };

			for( std::int32_t code = 1; code <= key_last; ++code ) {
				const char* bind = game.key_binding( code );

				for( ; bind && *bind; ++bind )
					hash = ( hash ^ static_cast< std::uint8_t >( *bind ) ) * 16777619u;

				// a key's end counts too, so a bind that goes to another key is a change.
				hash = ( hash ^ 0x100u ) * 16777619u;
			}

			return hash;
		}
	}

	void ReadyBinds::report( const EngineBridge& game, Report& report ) {
		const std::uint32_t hash = hash_binds( game );

		if( hash != m_hash ) {
			m_hash = hash;
			read_binds( game );
		}

		report.state( "setting_binds", m_binds.empty( ) ? "none" : "ready" );

		for( const bind_t& bind : m_binds )
			report.value( kind_names[ static_cast< std::size_t >( bind.m_kind ) ], bind.m_setting.c_str( ) );
	}

	void ReadyBinds::read_binds( const EngineBridge& game ) {
		m_binds.clear( );

		for( std::int32_t code = 1; code <= key_last; ++code ) {
			for( const std::string& part : bind_parts( game.key_binding( code ) ) )
				add_part( part );
		}
	}

	void ReadyBinds::add_part( const std::string& part ) {
		bind_t bind{ };

		if( !parse_setting_bind( part.c_str( ), bind.m_kind, bind.m_setting ) || !demos::gameplay_setting( bind.m_setting ) )
			return;

		std::replace( bind.m_setting.begin( ), bind.m_setting.end( ), ' ', ':' );

		// two keys that do the same are one.
		if( std::find( m_binds.begin( ), m_binds.end( ), bind ) == m_binds.end( ) )
			m_binds.push_back( std::move( bind ) );
	}
}
