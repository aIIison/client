#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// chat_takeover: the client's chat takes the place of the game's (docs/re/chat.md). every line of the
	// game's chat goes through CHudChat's ChatPrintf, where a hook hands it to the client's. the say and
	// say_team binds call its StartMessageMode, where a hook opens the client's chat box. split screen's
	// two chat HUDs share the one vtable, so both go this way. what the client's chat doesn't take goes on
	// as in the stock game. game thread only.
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

		// the mode StartMessageMode gets for say_team. say is 1.
		static constexpr std::int32_t mode_say_team{ 2 };

		// whether this OS has the slots it needs.
		static bool supported( ) noexcept;

		ChatTakeover( ) = default;
		~ChatTakeover( );
		ChatTakeover( const ChatTakeover& )            = delete;
		ChatTakeover& operator=( const ChatTakeover& ) = delete;

		// waits for the client module, then hooks it once. false on an unsupported OS.
		bool install( const sources_t& sources );
		void remove( );

		bool hooked( ) const noexcept {
			return m_chat_printf.installed( ) && m_start_message_mode.installed( );
		}

		// how many lines went to the game's own chat since the hooks went in, for p2sr_chat.
		std::uint64_t stock_lines( ) const noexcept {
			return m_stock_lines.load( std::memory_order_relaxed );
		}

	private:
		using chat_printf_fn_t        = void( P2SR_CDECL* )( void* self, std::int32_t player, std::int32_t filter,
                                                      const char* format, ... );
		using start_message_mode_fn_t = void( P2SR_THISCALL* )( void* self, std::int32_t mode );

		static ChatTakeover*                          m_instance;
		static std::atomic< chat_printf_fn_t >        m_original_chat_printf;
		static std::atomic< start_message_mode_fn_t > m_original_start_message_mode;

		static void P2SR_CDECL ChatPrintf( void* self, std::int32_t player, std::int32_t filter, const char* format,
		                                   ... );
		static void P2SR_THISCALL_HOOK StartMessageMode( void* self P2SR_EDX, std::int32_t mode );

		void on_frame( const frame_event_t& event );

		// hooks both slots. false, having told m_failed why, when it can't.
		bool hook( );
		void fail( const char* why );

		sources_t                    m_sources{ };
		VmtHook                      m_chat_printf;
		VmtHook                      m_start_message_mode;
		std::uint32_t                m_frames{ };
		std::atomic< std::uint64_t > m_stock_lines{ };
	};

}
