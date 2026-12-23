#pragma once

#include "abi.h"
#include "hook.h"
#include "interfaces/client.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// whether SAR sent this chat message to sync with a partner who runs it too: it starts with one of
	// SAR's prefixes, is a sync message of an older SAR, or is SAR's hello, compared without the control
	// characters that colour its name.
	bool sar_chat_line( const char* text ) noexcept;

	// where a bf_read is in its message (docs/re/coop_hud.md): the word it is reading, whose unread bits
	// are at the bottom, how many of those are left, and the words still to come.
	struct bit_reader_t {
		std::uint32_t        m_word;
		int                  m_available;
		const std::uint32_t* m_next;
		const std::uint32_t* m_end;
	};

	// the next byte, lowest bit first, as the game reads one. false when the words run out.
	bool read_byte( bit_reader_t& reader, std::uint8_t& out ) noexcept;

	// the chat text of a SayText2 message, cut to fit. it comes after the sender's index and the chat flag
	// (a byte each), the format and the sender's name, and all three texts end in a zero byte. false when
	// the message ends first. reader is a copy, so the game's own bf_read stays where it was.
	bool say_text2_text( bit_reader_t reader, char* out, std::size_t size ) noexcept;

	// hide_sar_chat: the lines a partner's SourceAutoRecord syncs with, and its hello, stay out of the chat
	// HUD and the console. while the row is on, the chat HUD's SayText2 handler drops them and passes on
	// every other line. the messages still arrive, so SAR on the partner's side keeps working. game thread
	// only.
	class HideSarChat {
	public:
		HideSarChat( ) = default;
		~HideSarChat( );
		HideSarChat( const HideSarChat& )            = delete;
		HideSarChat& operator=( const HideSarChat& ) = delete;

		// replaces the handler's slot. false, changing nothing, when the signature isn't on this OS or
		// doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_say_text2.installed( );
		}

	private:
		// the longest text compared. SAR's lines are far shorter, and a prefix needs only the first four
		// bytes.
		static constexpr std::size_t max_text{ 256 };

		using say_text2_fn_t = void( P2SR_THISCALL* )( void*, sdk::bf_read* );

		static void P2SR_THISCALL_HOOK SayText2( void* self P2SR_EDX, sdk::bf_read* message );

		static HideSarChat* m_instance;

		// whether this message is SAR's. one that can't be read isn't, so it shows as the game would show it.
		bool hides( const sdk::bf_read& message ) const noexcept;

		VmtHook                      m_say_text2;
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_hidden{ };  // lines dropped; the first is logged
	};

}
