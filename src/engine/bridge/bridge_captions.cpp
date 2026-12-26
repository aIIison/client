#include "bridge_logic.h"
#include "client/user_messages.h"
#include "engine/engine_client.h"
#include "engine_bridge.h"
#include "text.h"
#include "tier1/bitbuf.h"

#include <cstring>
#include <string>
#include <utility>

// the subtitles the server asks for (docs/re/subtitles.md).
namespace p2sr {

	bool read_caption( const std::uint8_t* data, std::size_t size, caption_t& out ) noexcept {
		std::uint32_t key{ };
		std::uint16_t length{ };  // in tenths of a second; the top bit says whether the player's own robot spoke
		if( !data || size != sizeof( key ) + sizeof( length ) )
			return false;

		std::memcpy( &key, data, sizeof( key ) );
		std::memcpy( &length, data + sizeof( key ), sizeof( length ) );

		out = { key, static_cast< float >( length & 0x7fff ) / 10.0f };
		return true;
	}

	void EngineBridge::set_caption_listener( caption_fn_t listener, void* context ) {
		m_caption_listener = listener;
		m_caption_context  = context;
		if( listener )
			return;

		for( caption_setting_t& setting : m_caption_settings ) {
			if( std::exchange( setting.m_held, false ) )
				run_command( ( std::string{ setting.m_name } + " 0" ).c_str( ) );
		}
	}

	// every frame with a listener: the player's settings that are off are on for as long as it listens. the game's
	// config keeps the player's own (add_held_variables).
	void EngineBridge::hold_caption_settings( ) {
		for( caption_setting_t& setting : m_caption_settings ) {
			if( !setting.m_variable || setting.m_variable->GetInt( ) != 0 )
				continue;

			setting.m_held = true;
			run_command( ( std::string{ setting.m_name } + " 1" ).c_str( ) );
		}
	}

	// true when the game isn't to show it: the listener does, or the player has the game's subtitles off.
	bool EngineBridge::take_caption( int type, const sdk::bf_read& message ) const {
		if( !m_caption_listener || ( type != sdk::CloseCaption && type != sdk::CloseCaptionDirect ) )
			return false;

		caption_t  caption{ };
		const bool taken = read_caption( message.m_pData, message.m_nDataBytes, caption ) &&
		                   m_caption_listener( m_caption_context, caption );

		return taken || m_caption_settings[ 0 ].m_held;
	}

	void EngineBridge::subtitle_language( char* out, std::size_t size ) const {
		// the player's own choice comes before Steam's.
		const char* chosen = console_variable( "cc_lang" );
		copy_text( out, size, chosen ? chosen : "" );

		if( !out[ 0 ] && m_engine_client )
			m_engine_client->GetUILanguage( out, static_cast< int >( size ) );
	}

}
