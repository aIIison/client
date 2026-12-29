#include "chat_takeover.h"

#include "client.h"
#include "console.h"
#include "coop/chat.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "report.h"

#include <cstdarg>
#include <cstdio>
#include <string>

namespace p2sr {

	ChatTakeover* ChatTakeover::m_instance{ };

	ChatTakeover::ChatTakeover( )
	    : Feature{ "chat_takeover",
	               "show coop chat in the client's own chat feed and chat box, in place of the game's: lines fade in and "
	               "out, the box selects, copies and pastes, and lines the client causes (the recorded partner's name "
	               "changes) or that only mods read (SourceAutoRecord's sync lines) never show" } {
		frontend( );
		goes_in( stage_t::menus );
		needs< chat::Chat >( );
	}

	ChatTakeover::~ChatTakeover( ) {
		remove( );
	}

	void ChatTakeover::install( ) {
		m_frames   = 0;
		m_instance = this;

		listen< &ChatTakeover::on_frame >( );
	}

	void ChatTakeover::remove( ) {
		m_StartMessageMode.remove( );
		m_ChatPrintf.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_game_chat = nullptr;
	}

	std::string ChatTakeover::status( ) const {
		return std::string{ "chat: " } + ( hooked( ) ? "the client's feed and chat box"
		                                             : "the game's own until the client's chat HUD is hooked" );
	}

	void ChatTakeover::report( Report& report ) const {
		// an open box takes the keys the game would.
		const bool ours = on( ) && hooked( );

		report.state( "chat_takeover", ours ? "client" : "stock" );
		report.value( "takes_keys", get< chat::Chat >( ).showing( ) || game_box_open( ) );
	}

	void ChatTakeover::hook_failed( const char* why ) {
		console_print( "[p2sr] chat: %s\n", why );
		client( ).feature_failed( which( ), why );
	}

	void ChatTakeover::hook( ) {
		const sdk::CHudChat* const chat = sdk::CHudChat::vmt.find( );
		if( !chat->valid( ) ) {
			hook_failed( "the client's CHudChat wasn't found; the game's own chat stays" );
			return;
		}

		// both hooks or none.
		if( !m_ChatPrintf.install< &ChatPrintf >( &chat->ChatPrintf, sdk::client( ) ) ||
		    !m_StartMessageMode.install< &StartMessageMode >( &chat->StartMessageMode, sdk::client( ) ) ) {
			m_StartMessageMode.remove( );
			m_ChatPrintf.remove( );
			hook_failed( "CHudChat's ChatPrintf or StartMessageMode couldn't be hooked; the game's own chat stays" );

			return;
		}

		console_detail( "[p2sr] chat: the client's chat shows the game's chat\n" );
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
		events( ).remove_listeners( this );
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
		if( takeover && takeover->get< chat::Chat >( ).receive( player, filter, text, chat ) )
			return;

		// else it goes on to the game's, as finished text.
		if( takeover )
			takeover->m_stock_lines.fetch_add( 1, std::memory_order_relaxed );

		m_ChatPrintf.original( chat, player, filter, "%s", text );
	}

	void ChatTakeover::StartMessageMode( sdk::CHudChat* chat, int mode ) {
		ChatTakeover* takeover = m_instance;
		if( takeover && takeover->get< chat::Chat >( ).open( mode == sdk::CHudChat::MM_SAY_TEAM ) )
			return;

		if( takeover )
			takeover->m_game_chat = chat;

		m_StartMessageMode.original( chat, mode );
	}

}
