#pragma once

#include "client/hud.h"
#include "events.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// chat_takeover: the client's chat takes the place of the game's (docs/re/chat.md). hooks on CHudChat's ChatPrintf
	// and StartMessageMode hand it every line and every say or say_team bind; split screen's two chat HUDs share the
	// one vtable. what the client's chat doesn't take goes on as in the stock game. game thread only.
	class ChatTakeover {
	public:
		// a formatted line of the chat HUD source. true when the client's chat took it, so the game's
		// doesn't print it.
		using line_fn_t = bool ( * )( void* context, std::int32_t player, std::int32_t filter, const char* text,
		                              const void* source );

		// a say or say_team bind. true when the client's chat box opened.
		using open_fn_t = bool ( * )( void* context, bool team );

		// why the hooks couldn't go in, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		struct sources_t {
			Events*     m_events;
			line_fn_t   m_line;
			open_fn_t   m_open;
			failed_fn_t m_failed;  // may be null
			void*       m_context;
		};

		// the longest line ChatPrintf formats, the same as in the game.
		static constexpr std::size_t line_capacity{ 4096 };

		ChatTakeover( ) = default;
		~ChatTakeover( );
		ChatTakeover( const ChatTakeover& )            = delete;
		ChatTakeover& operator=( const ChatTakeover& ) = delete;

		// waits for the client module, then hooks it once.
		bool install( const sources_t& sources );
		void remove( );

		bool hooked( ) const noexcept {
			return m_ChatPrintf.installed( ) && m_StartMessageMode.installed( );
		}

		// whether the game's own chat box is open, so the keys type into it.
		bool game_box_open( ) const noexcept;

		// how many lines went to the game's own chat since the hooks went in, for p2sr_chat.
		std::uint64_t stock_lines( ) const noexcept {
			return m_stock_lines.load( std::memory_order_relaxed );
		}

	private:
		static ChatTakeover* m_instance;

		static void ChatPrintf( sdk::CHudChat* chat, int player, int filter, const char* format, ... );
		static void StartMessageMode( sdk::CHudChat* chat, int mode );

		static inline Hook< void( sdk::CHudChat* chat, int player, int filter, const char* format, ... ) > m_ChatPrintf;
		static inline Hook< void( sdk::CHudChat* chat, int mode ) >                                        m_StartMessageMode;

		void on_frame( const frame_event_t& event );

		// hooks both. false, having told m_failed why, when it can't.
		bool hook( );
		void fail( const char* why );

		sources_t                    m_sources{ };
		std::uint32_t                m_frames{ };
		std::atomic< std::uint64_t > m_stock_lines{ };
		sdk::CHudChat*               m_game_chat{ };  // the chat HUD that opened its box last; null for none
	};

}
