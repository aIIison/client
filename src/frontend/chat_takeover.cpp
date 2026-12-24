#include "chat_takeover.h"

#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"

#include <cstdarg>
#include <cstdio>

namespace p2sr {

	ChatTakeover* ChatTakeover::m_instance{ };

	ChatTakeover::~ChatTakeover( ) {
		remove( );
	}

	bool ChatTakeover::install( const sources_t& sources ) {
		if( m_instance && m_instance != this )
			return false;

		if( !sources.m_events || !sources.m_line || !sources.m_open )
			return false;

		remove( );

		m_sources  = sources;
		m_frames   = 0;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &ChatTakeover::on_frame >, this );
	}

	void ChatTakeover::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_StartMessageMode.remove( );
		m_ChatPrintf.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources   = { };
		m_game_chat = nullptr;
	}

	void ChatTakeover::fail( const char* why ) {
		console_print( "[p2sr] chat: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool ChatTakeover::hook( ) {
		const sdk::CHudChat* const chat = sdk::CHudChat::table.find( );
		if( !chat->valid( ) ) {
			fail( "the client's CHudChat wasn't found; the game's own chat stays" );
			return false;
		}

		// both hooks or none.
		if( !m_ChatPrintf.install_on_top< &ChatPrintf >( &chat->ChatPrintf, sdk::client( ) ) ||
		    !m_StartMessageMode.install_on_top< &StartMessageMode >( &chat->StartMessageMode, sdk::client( ) ) ) {
			m_StartMessageMode.remove( );
			m_ChatPrintf.remove( );
			fail( "CHudChat's ChatPrintf or StartMessageMode couldn't be hooked; the game's own chat stays" );

			return false;
		}

		console_detail( "[p2sr] chat: the client's chat shows the game's chat\n" );
		return true;
	}

	bool ChatTakeover::game_box_open( ) const noexcept {
		return m_game_chat && m_game_chat->MessageMode( ) != 0;
	}

	void ChatTakeover::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::client( ) )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &ChatTakeover::on_frame >, this );
		hook( );
	}

	void ChatTakeover::ChatPrintf( sdk::CHudChat* chat, int player, int filter, const char* format, ... ) {
		// put the line together as the game does.
		char    text[ line_capacity ];
		va_list arguments;
		va_start( arguments, format );
		const int written = format ? std::vsnprintf( text, sizeof( text ), format, arguments ) : -1;
		va_end( arguments );

		if( written < 0 )
			text[ 0 ] = '\0';

		// the client's chat may take it.
		ChatTakeover* takeover = m_instance;
		if( takeover && takeover->m_sources.m_line &&
		    takeover->m_sources.m_line( takeover->m_sources.m_context, player, filter, text, chat ) )
			return;

		// else it goes on to the game's, as finished text.
		if( takeover )
			takeover->m_stock_lines.fetch_add( 1, std::memory_order_relaxed );

		m_ChatPrintf.original( chat, player, filter, "%s", text );
	}

	void ChatTakeover::StartMessageMode( sdk::CHudChat* chat, int mode ) {
		ChatTakeover* takeover = m_instance;
		if( takeover && takeover->m_sources.m_open &&
		    takeover->m_sources.m_open( takeover->m_sources.m_context, mode == sdk::CHudChat::mode_say_team ) )
			return;

		if( takeover )
			takeover->m_game_chat = chat;

		m_StartMessageMode.original( chat, mode );
	}

}
