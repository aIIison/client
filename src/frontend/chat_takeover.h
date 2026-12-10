#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// chat_takeover: the game's chat feed and chat box never show; the
	// client's chat takes their place (#989, docs/re/chat.md). Every line the
	// game's chat HUD (CHudChat) prints goes through its ChatPrintf, a player's
	// chat, a name change or a server message alike; a hook on that slot
	// formats the line and hands it to the client's chat. The say and
	// say_team binds reach CHudChat's StartMessageMode, whose hook opens the
	// client's chat box instead. Both are slots of CHudChat's one vtable, so
	// split screen's second chat HUD goes the same way. When the client's chat
	// doesn't take a line or a bind (its row is off, the HUD is off, the UI
	// can't draw), the stock path runs unchanged. Everything on the game
	// thread.
	class ChatTakeover {
	public:
		// a formatted line from a chat HUD (source): true when the client's
		// chat took it, so the game's feed doesn't print it.
		using line_fn_t = bool ( * )( void* context, std::int32_t player, std::int32_t filter, const char* text, const void* source );

		// a say (team: say_team) bind: true when the client's chat box opened.
		using open_fn_t = bool ( * )( void* context, bool team );

		// the hooks couldn't install on this game; why, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		struct sources_t {
			Events*     m_events;
			line_fn_t   m_line;
			open_fn_t   m_open;
			failed_fn_t m_failed;  // may be null
			void*       m_context;
		};

		// how many frames apart the client module is looked for until it's loaded.
		static constexpr std::uint32_t find_interval_frames{ 60 };

		// the longest line ChatPrintf formats, as the game's own buffer.
		static constexpr std::size_t line_capacity{ 4096 };

		// the chat box's modes, as StartMessageMode takes them.
		static constexpr std::int32_t mode_say{ 1 };
		static constexpr std::int32_t mode_say_team{ 2 };

		// true when the running OS has the slots it needs.
		static bool supported( ) noexcept;

		ChatTakeover( ) = default;
		~ChatTakeover( );
		ChatTakeover( const ChatTakeover& )            = delete;
		ChatTakeover& operator=( const ChatTakeover& ) = delete;

		// listens to frames until the client module is there, then hooks it
		// once and stops listening. false on an unsupported OS.
		bool install( const sources_t& sources );
		void remove( );

		// off: the game's own chat prints and opens again from the next line on.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool hooked( ) const noexcept {
			return m_chat_printf.installed( ) && m_start_message_mode.installed( );
		}

		// how many lines reached the game's own feed since the hooks went
		// in: what p2sr_chat shows to tell the two apart.
		std::uint64_t stock_lines( ) const noexcept {
			return m_stock_lines.load( std::memory_order_relaxed );
		}

	private:
		using chat_printf_fn_t        = void( P2SR_CDECL* )( void* self, std::int32_t player, std::int32_t filter, const char* format, ... );
		using start_message_mode_fn_t = void( P2SR_THISCALL* )( void* self, std::int32_t mode );

		static ChatTakeover*                          m_instance;
		static std::atomic< chat_printf_fn_t >        m_original_chat_printf;
		static std::atomic< start_message_mode_fn_t > m_original_start_message_mode;

		static void P2SR_CDECL         ChatPrintf( void* self, std::int32_t player, std::int32_t filter, const char* format, ... );
		static void P2SR_THISCALL_HOOK StartMessageMode( void* self P2SR_EDX, std::int32_t mode );
		static void                    on_frame( void* context, const frame_event_t& event );

		// hooks both slots; false (and m_failed told why) when it can't.
		bool hook( );
		void fail( const char* why );

		sources_t                    m_sources{ };
		VmtHook                      m_chat_printf;
		VmtHook                      m_start_message_mode;
		std::uint32_t                m_frames{ };
		std::atomic_bool             m_enabled{ true };
		std::atomic< std::uint64_t > m_stock_lines{ };
	};

}
