#pragma once

#include "client/hud.h"
#include "events.h"
#include "feature.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// chat_takeover: the client's chat takes the place of the game's (docs/re/chat.md). hooks on CHudChat's ChatPrintf
	// and StartMessageMode hand it every line and every say or say_team bind; split screen's two chat HUDs share the
	// one vtable. what the client's chat doesn't take goes on as in the stock game. game thread only.
	class ChatTakeover : public Feature< ChatTakeover > {
	public:
		// the longest line ChatPrintf formats, the same as in the game.
		static constexpr std::size_t line_capacity{ 4096 };

		ChatTakeover( );
		~ChatTakeover( ) override;

		// waits for the client module, then hooks it once.
		void        install( ) override;
		void        remove( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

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

		// hooks both, or its row says why it can't.
		void hook( );
		void hook_failed( const char* why );

		std::uint32_t                m_frames{ };
		std::atomic< std::uint64_t > m_stock_lines{ };
		sdk::CHudChat*               m_game_chat{ };  // the chat HUD that opened its box last; null for none
	};

}
