#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// whether a chat message is one SAR sends to sync with a partner who
	// also runs it: it starts with one of SAR's five four-byte prefixes
	// (&^!$, &^!%, &^?$, &^?% or &^@$), or it is SAR's hello line, compared
	// without control characters (SAR colours its name). Pure, for the tests.
	bool sar_chat_line( const char* text ) noexcept;

	// a bf_read's reading state (docs/re/coop_hud.md): the buffered word,
	// whose unread bits are at the bottom, how many of them are left, and
	// the words still to load, from m_next up to m_end.
	struct bit_reader_t {
		std::uint32_t        m_word;
		int                  m_available;
		const std::uint32_t* m_next;
		const std::uint32_t* m_end;
	};

	// the next eight bits, lowest first, as the game reads a byte. false
	// when the words run out.
	bool read_byte( bit_reader_t& reader, std::uint8_t& out ) noexcept;

	// the chat text of a SayText2 message read from its start: the sender's
	// index and the chat flag (a byte each), then the format, the sender's
	// name and the text, each ending in a zero byte. The text is copied to
	// out, cut to fit. false when the message ends first. reader is a copy:
	// the game's own bf_read is left as it was.
	bool say_text2_text( bit_reader_t reader, char* out, std::size_t size ) noexcept;

	// hide_sar_chat (#335): a coop partner running SourceAutoRecord syncs
	// with it over chat, and those lines (and its hello) show up in the chat
	// HUD and the console. While the row is on, the chat HUD's SayText2
	// handler drops them, so they are neither shown nor printed; every other
	// line goes through. Display only: the messages still arrive, so SAR on
	// the partner's side keeps working. Everything on the game thread.
	class HideSarChat {
	public:
		HideSarChat( ) = default;
		~HideSarChat( );
		HideSarChat( const HideSarChat& )            = delete;
		HideSarChat& operator=( const HideSarChat& ) = delete;

		// replaces the handler's slot; false, changing nothing, when the
		// signature isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_say_text2.installed( );
		}

		// lines dropped and lines passed on while the row was on.
		std::uint64_t hidden_count( ) const noexcept {
			return m_hidden.load( std::memory_order_relaxed );
		}

		std::uint64_t shown_count( ) const noexcept {
			return m_shown.load( std::memory_order_relaxed );
		}

	private:
		// the longest text compared: SAR's lines are far shorter, and a
		// prefix needs only the first four bytes.
		static constexpr std::size_t max_text{ 256 };

		using say_text2_fn_t = void( P2SR_THISCALL* )( void*, void* );

		static void P2SR_THISCALL_HOOK SayText2( void* self P2SR_EDX, void* message );

		static HideSarChat* m_instance;

		bool hides( const void* message ) const noexcept;

		VmtHook                      m_say_text2;
		std::ptrdiff_t               m_word{ };
		std::ptrdiff_t               m_available{ };
		std::ptrdiff_t               m_next{ };
		std::ptrdiff_t               m_end{ };
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_hidden{ };
		std::atomic< std::uint64_t > m_shown{ };
	};

}
