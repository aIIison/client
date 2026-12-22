#pragma once

#include "console/console_logic.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the client's chat without the UI or the engine: which of the game's
// chat lines show, the lines kept for the feed and its history, what is
// selected in them and the say line Enter sends. plain data, so the unit
// tests drive all of it. the input line is the console's LineEditor.
namespace p2sr::chat {

	// the filter bits a chat line comes with (the public SDK's
	// hud_basechat.h, ChatFilters; docs/re/chat.md): 0 for a player's line.
	inline constexpr std::int32_t filter_join_leave{ 0x1 };
	inline constexpr std::int32_t filter_name_change{ 0x2 };
	inline constexpr std::int32_t filter_public_chat{ 0x4 };
	inline constexpr std::int32_t filter_server_message{ 0x8 };
	inline constexpr std::int32_t filter_team_change{ 0x10 };
	// what Portal 2's ChatPrintf drops whatever cl_chatfilters says.
	inline constexpr std::int32_t filter_never_shown{ filter_join_leave | filter_team_change };
	// cl_chatfilters' default: every bit above.
	inline constexpr std::int32_t default_filter_flags{ 31 };

	// what becomes of one line.
	enum class verdict_t : std::uint8_t {
		shown,
		game_filter,    // the game's own filters drop it (cl_chatfilters, join and leave)
		client_rename,  // a name change the client made (the recorded partner's)
		sar_sync,       // a partner's SourceAutoRecord talking to its own copy
	};

	const char* verdict_name( verdict_t verdict ) noexcept;

	// what a line is judged against.
	struct line_context_t {
		std::int32_t       m_filter_flags;  // cl_chatfilters
		const char* const* m_client_names;  // names the client just gave a player
		std::size_t        m_client_name_count;
	};

	// a line's text without the game's colour codes and other control
	// characters, into out (cut at a whole character); its length.
	std::size_t clean_text( const char* text, char* out, std::size_t capacity ) noexcept;

	// a player's line, "<name>: <message>" (Portal2_Coloured_Chat_Format,
	// "%s1: %s2"; other languages put spaces before the colon): how long the
	// name is, its spaces left out, and where the message starts. no colon:
	// no name, the message the whole text.
	struct sender_t {
		std::size_t m_name_length;
		std::size_t m_message;
	};

	sender_t split_sender( const char* text ) noexcept;

	// a cleaned line from the game's ChatPrintf: player is its sender (0 for
	// the game's own lines), filter its filter bits. a real player's chat
	// always shows unless it is one of SAR's sync lines (fixes/coop/hide_sar_chat's
	// sar_chat_line, on the message part); a name change shows unless it
	// names one of the client's names; the rest as the game's filters say.
	verdict_t judge_line( std::int32_t player, std::int32_t filter, const char* text,
	                      const line_context_t& context ) noexcept;

	// the console line Enter runs: say "<text>" (say_team for the team box),
	// the text trimmed, its double quotes made single so it stays one
	// argument, and no control characters. false when nothing is left.
	bool say_line( const char* text, bool team, char* out, std::size_t capacity ) noexcept;

	// the names the client gave a player lately, each for a while: the
	// name-change lines that name one are the client's own doing.
	class Renames {
	public:
		static constexpr std::size_t capacity{ 4 };
		static constexpr std::size_t name_capacity{ 32 };
		// a rename's line comes within a second; a map load can hold it up.
		static constexpr double keep_seconds{ 30.0 };

		// name was given (or taken back) at now; the oldest drops out. kept
		// as the game shows it: without the quotes, semicolons and control
		// characters name2 drops, at most 31 bytes.
		void note( const char* name, double now ) noexcept;

		// the names still kept at now, into names; how many.
		std::size_t names( double now, const char* ( &names )[ capacity ] ) const noexcept;

	private:
		struct entry_t {
			char   m_name[ name_capacity ];
			double m_until;
		};

		std::array< entry_t, capacity > m_entries{ };
		std::size_t                     m_next{ };
	};

	// one line of the feed and its history.
	struct line_t {
		static constexpr std::size_t text_capacity{ 256 };

		char          m_text[ text_capacity ];  // cleaned
		std::size_t   m_name_length;            // the sender's name at the start; 0 for none
		std::size_t   m_message;                // where the message starts
		std::int32_t  m_player;
		double        m_time;      // when it came, on the feed's clock
		std::uint64_t m_sequence;  // counts every line kept, from 1
		const void*   m_source;    // the chat HUD that printed it
	};

	// the lines kept, oldest first, at most capacity. split screen gives
	// each player a chat HUD and the game prints a player's line in each:
	// the same text from another HUD within duplicate_seconds is one line.
	class History {
	public:
		static constexpr std::size_t capacity{ 64 };
		static constexpr double      duplicate_seconds{ 0.5 };

		// a cleaned line from source at now; false when it repeats one.
		bool add( const char* text, std::int32_t player, double now, const void* source ) noexcept;
		void clear( ) noexcept;

		std::size_t size( ) const noexcept {
			return m_count;
		}

		// index 0 is the oldest.
		const line_t& at( std::size_t index ) const noexcept {
			return m_lines[ ( m_first + index ) % capacity ];
		}

		const line_t& newest( ) const noexcept {
			return at( m_count - 1 );
		}

		// the line with a sequence, or null once it dropped out.
		const line_t* find( std::uint64_t sequence ) const noexcept;

	private:
		std::array< line_t, capacity > m_lines{ };
		std::size_t                    m_first{ };
		std::size_t                    m_count{ };
		std::uint64_t                  m_sequence{ };
	};

	// a line's text when it has gone: lines stay seconds, then fade.
	inline bool expired( const line_t& line, double now, double seconds ) noexcept {
		return now - line.m_time >= seconds;
	}

	// one line as the screen binds it: the sender's name and the message,
	// each split around the selected part, the whole text, who said it
	// (the colour of their robot) and whether it has faded.
	struct row_t {
		static constexpr std::size_t text_capacity{ line_t::text_capacity };

		char          m_name_before[ text_capacity ];
		char          m_name_marked[ text_capacity ];
		char          m_name_after[ text_capacity ];
		char          m_before[ text_capacity ];
		char          m_marked[ text_capacity ];
		char          m_after[ text_capacity ];
		char          m_text[ text_capacity ];
		std::int32_t  m_player;
		std::uint64_t m_line;
		bool          m_faded;
	};

	// fills row from line, split around what selection holds of it.
	void make_row( const line_t& line, const console::OutputSelection& selection, row_t& row ) noexcept;

	// the selected text of the kept lines, oldest first, one per line;
	// how many lines into lines.
	std::string selection_text( const History& history, const console::OutputSelection& selection, std::size_t& lines );

}
