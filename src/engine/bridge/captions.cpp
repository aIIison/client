#include "captions.h"

#include "client/user_messages.h"
#include "command_watch.h"
#include "console_commands.h"
#include "engine/engine_client.h"
#include "text.h"
#include "tier1/bitbuf.h"

#include <cstring>
#include <string>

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

	void Captions::connect( const ConsoleCommandRegistry& console, sdk::IVEngineClient& engine ) {
		m_engine                 = &engine;
		m_chosen_language        = console.find_variable( "cc_lang" );
		m_shown.m_variable       = console.find_variable( m_shown.m_name );
		m_voices_only.m_variable = console.find_variable( m_voices_only.m_name );
	}

	void Captions::disconnect( ) noexcept {
		*this = { };
	}

	void Captions::listen( listener_fn_t listener, void* context ) {
		m_listener = listener;
		m_context  = context;
		if( listener )
			return;

		for( setting_t* setting : { &m_shown, &m_voices_only } ) {
			if( setting->m_held )
				set( *setting, "0" );

			setting->m_held = false;
		}
	}

	void Captions::language( char* out, std::size_t size ) const {
		// the player's own choice comes before Steam's.
		copy_text( out, size, m_chosen_language ? m_chosen_language->GetString( ) : "" );

		if( !out[ 0 ] && m_engine )
			m_engine->GetUILanguage( out, static_cast< int >( size ) );
	}

	void Captions::add_held( player_cvars_t& held ) const {
		for( const setting_t* setting : { &m_shown, &m_voices_only } ) {
			if( setting->m_held )
				held.push_back( { setting->m_name, "0" } );
		}
	}

	void Captions::on_frame( ) {
		if( !m_listener )
			return;

		for( setting_t* setting : { &m_shown, &m_voices_only } ) {
			if( !setting->m_variable || setting->m_variable->GetInt( ) != 0 )
				continue;

			setting->m_held = true;
			set( *setting, "1" );
		}
	}

	bool Captions::take( int type, const sdk::bf_read& message ) const {
		if( !m_listener || ( type != sdk::CloseCaption && type != sdk::CloseCaptionDirect ) )
			return false;

		caption_t  caption{ };
		const bool taken = read_caption( message.m_pData, message.m_nDataBytes, caption ) && m_listener( m_context, caption );

		// a player who has the game's subtitles off doesn't get one the listener left.
		return taken || m_shown.m_held;
	}

	void Captions::set( const setting_t& setting, const char* value ) const {
		if( !m_engine )
			return;

		const std::string command = std::string{ setting.m_name } + " " + value;
		CommandWatch::asked( command.c_str( ) );
		m_engine->ClientCmd_Unrestricted( command.c_str( ) );
	}
}
