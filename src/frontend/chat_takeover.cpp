#include "chat_takeover.h"

#include "callback.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "module.h"
#include "rtti.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace p2sr {

	ChatTakeover*                                        ChatTakeover::m_instance{ };
	std::atomic< ChatTakeover::chat_printf_fn_t >        ChatTakeover::m_original_chat_printf{ };
	std::atomic< ChatTakeover::start_message_mode_fn_t > ChatTakeover::m_original_start_message_mode{ };

	bool ChatTakeover::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.chat_type && names.chat_printf_slot && names.chat_start_message_mode_slot;
	}

	ChatTakeover::~ChatTakeover( ) {
		remove( );
	}

	bool ChatTakeover::install( const sources_t& sources ) {
		if( !supported( ) || ( m_instance && m_instance != this ) )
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

		m_start_message_mode.remove( );
		m_chat_printf.remove( );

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

	// split screen has a chat HUD for each player, but they share one vtable, so each method has one slot.
	bool ChatTakeover::hook( ) {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		const Module                       client{ game::portal2_engine_signatures( ).client_module };

		// CHudChat's vtable, by its name.
		void** vtable = rtti::find_vtable( client, names.chat_type );
		if( !vtable ) {
			fail( "the client's CHudChat wasn't found; the game's own chat stays" );
			return false;
		}

		// the originals come first, so a hooked call always finds them.
		void** chat_printf        = vtable + names.chat_printf_slot;
		void** start_message_mode = vtable + names.chat_start_message_mode_slot;
		m_original_chat_printf.store( reinterpret_cast< chat_printf_fn_t >( *chat_printf ), std::memory_order_release );
		m_original_start_message_mode.store( reinterpret_cast< start_message_mode_fn_t >( *start_message_mode ),
		                                     std::memory_order_release );

		// both hooks or none.
		if( !m_chat_printf.install( chat_printf, reinterpret_cast< void* >( &ChatPrintf ) ) ||
		    !m_start_message_mode.install( start_message_mode, reinterpret_cast< void* >( &StartMessageMode ) ) ) {
			m_start_message_mode.remove( );
			m_chat_printf.remove( );
			fail( "CHudChat's ChatPrintf or StartMessageMode couldn't be hooked; the game's own chat stays" );

			return false;
		}

		console_detail( "[p2sr] chat: the client's chat shows the game's chat\n" );
		return true;
	}

	bool ChatTakeover::game_box_open( ) const noexcept {
		if( !m_game_chat )
			return false;

		const std::size_t offset = game::portal2_frontend_signatures( ).chat_message_mode_offset;
		std::int32_t      mode{ };
		std::memcpy( &mode, static_cast< const std::byte* >( m_game_chat ) + offset, sizeof( mode ) );

		return mode != 0;
	}

	void ChatTakeover::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		const Module client{ game::portal2_engine_signatures( ).client_module };
		if( !client )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &ChatTakeover::on_frame >, this );
		hook( );
	}

	void P2SR_CDECL ChatTakeover::ChatPrintf( void* self, std::int32_t player, std::int32_t filter, const char* format,
	                                          ... ) {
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
		    takeover->m_sources.m_line( takeover->m_sources.m_context, player, filter, text, self ) )
			return;

		// else it goes on to the game's, as finished text.
		if( takeover )
			takeover->m_stock_lines.fetch_add( 1, std::memory_order_relaxed );

		if( const chat_printf_fn_t original = m_original_chat_printf.load( std::memory_order_acquire ) )
			original( self, player, filter, "%s", text );
	}

	void P2SR_THISCALL_HOOK ChatTakeover::StartMessageMode( void* self P2SR_EDX, std::int32_t mode ) {
		ChatTakeover* takeover = m_instance;
		if( takeover && takeover->m_sources.m_open &&
		    takeover->m_sources.m_open( takeover->m_sources.m_context, mode == mode_say_team ) )
			return;

		if( takeover )
			takeover->m_game_chat = self;

		if( const start_message_mode_fn_t original = m_original_start_message_mode.load( std::memory_order_acquire ) )
			original( self, mode );
	}

}
