#include "bridge_logic.h"
#include "client/user_messages.h"
#include "engine/engine_client.h"
#include "engine_bridge.h"
#include "text.h"
#include "tier1/bitbuf.h"

#include <cstring>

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

	bool EngineBridge::take_caption( int type, const sdk::bf_read& message ) const {
		if( !m_caption_listener || ( type != sdk::CloseCaption && type != sdk::CloseCaptionDirect ) )
			return false;

		caption_t caption{ };
		return read_caption( message.m_pData, message.m_nDataBytes, caption ) &&
		       m_caption_listener( m_caption_context, caption );
	}

	void EngineBridge::subtitle_language( char* out, std::size_t size ) const {
		// the player's own choice comes before Steam's.
		const char* chosen = console_variable( "cc_lang" );
		copy_text( out, size, chosen ? chosen : "" );

		if( !out[ 0 ] && m_engine_client )
			m_engine_client->GetUILanguage( out, static_cast< int >( size ) );
	}

}
