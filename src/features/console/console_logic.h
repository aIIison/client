#pragma once

#include "console_log.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the client's console without the UI or the engine: the input line, its history, command
// completion and the log view the screen shows. plain data, so the unit tests drive all of it.
namespace p2sr::console {
	// the input line: UTF-8 text and a caret between whole characters, with a selection from an anchor
	// to the caret (none while they meet).
	class LineEditor {
	public:
		// bytes, the terminator included; the stock console takes no more.
		static constexpr std::size_t capacity{ 256 };

		void clear( ) noexcept;

		// replaces the text (cut at a whole character), the caret at its end.
		void set( const char* text ) noexcept;

		// puts text in at the caret, in place of the selection, as much of it as fits in whole characters;
		// control characters are dropped. false when nothing went in.
		bool insert( const char* text ) noexcept;

		// remove the selection, or else the character before or after the caret.
		bool backspace( ) noexcept;
		bool erase( ) noexcept;

		// caret moves; false when it was already there. extend grows the selection (Shift); otherwise a
		// selection collapses, Left and Home towards its start, Right and End towards its end.
		bool left( bool extend = false ) noexcept;
		bool right( bool extend = false ) noexcept;
		bool home( bool extend = false ) noexcept;
		bool end( bool extend = false ) noexcept;

		// Ctrl+Left and Ctrl+Right: to the start of this word or the one before, and to the start of the
		// next word (the end of the line after the last), words being split by spaces.
		bool word_left( bool extend = false ) noexcept;
		bool word_right( bool extend = false ) noexcept;

		// the caret to a byte offset (a click), moved back to a whole character's start; extend keeps the
		// anchor where it was (a drag).
		void place( std::size_t offset, bool extend ) noexcept;
		void select_all( ) noexcept;

		// the selection's text, and removing it (Cut). false when none.
		std::string selection( ) const;
		bool        erase_selection( ) noexcept;

		bool selected( ) const noexcept {
			return m_anchor != m_caret;
		}

		std::size_t selection_start( ) const noexcept {
			return m_anchor < m_caret ? m_anchor : m_caret;
		}

		std::size_t selection_end( ) const noexcept {
			return m_anchor < m_caret ? m_caret : m_anchor;
		}

		const char* text( ) const noexcept {
			return m_text;
		}

		std::size_t length( ) const noexcept {
			return m_length;
		}

		std::size_t caret( ) const noexcept {
			return m_caret;
		}

	private:
		// one whole character's move, the anchor left alone.
		bool step_left( ) noexcept;
		bool step_right( ) noexcept;

		// after a move: the anchor follows the caret unless extending.
		bool moved( bool moved, bool extend ) noexcept;

		char        m_text[ capacity ]{ };
		std::size_t m_length{ };
		std::size_t m_caret{ };
		std::size_t m_anchor{ };
	};

	// a line editor as the screen shows it: the text before the selection (or the caret), the selection
	// and the rest, the caret at the selection's start or end.
	struct field_view_t {
		char m_before[ LineEditor::capacity ];
		char m_marked[ LineEditor::capacity ];
		char m_after[ LineEditor::capacity ];
		bool m_caret_first;  // the caret before the marked part, not after
	};

	void view_field( const LineEditor& editor, field_view_t& view ) noexcept;

	// clipboard text as one line: a single line keeps its spacing (tabs become spaces); several,
	// trimmed and without blank ones, are joined with separator: "; " for the console, so a pasted
	// block of commands runs line by line, a space for the chat box.
	std::string paste_line( const char* text, const char* separator = "; " );

	// the commands run, oldest first, browsed from the newest back.
	class History {
	public:
		static constexpr std::size_t max_entries{ 200 };

		// a command just run: blank lines and a repeat of the newest entry aren't kept; the oldest drops
		// out past max_entries. ends browsing.
		void add( const char* line );

		// one step back (older) or forward (newer) while browsing: the entry now shown, or null when
		// there's none further (past the newest browsing ends and the caller shows its draft again).
		const char* older( ) noexcept;
		const char* newer( ) noexcept;

		void reset( ) noexcept {
			m_browse = m_entries.size( );
		}

		bool browsing( ) const noexcept {
			return m_browse < m_entries.size( );
		}

		std::size_t size( ) const noexcept {
			return m_entries.size( );
		}

		// index 0 is the oldest.
		const std::string& at( std::size_t index ) const {
			return m_entries[ index ];
		}

		// the history file's text: one command per line, oldest first.
		std::string save( ) const;
		void        load( const std::string& text );

	private:
		std::vector< std::string > m_entries;
		std::size_t                m_browse{ };  // m_entries.size( ): not browsing
	};

	// FCVAR_* flags that keep a command out of the completion list, as the stock console's: hidden ones
	// and those only development builds have.
	inline constexpr int hidden_flags{ ( 1 << 1 ) | ( 1 << 4 ) };

	struct command_entry_t {
		std::string m_name;
		std::string m_help;
	};

	// every console command and variable, sorted by name, matched against what's typed.
	class Completions {
	public:
		void clear( ) noexcept {
			m_entries.clear( );
		}

		// one engine entry; hidden ones are left out.
		void add( const char* name, const char* help, int flags );

		// sorts by name and drops repeated names, ignoring case; after the last add.
		void finish( );

		// what matches typed's first word, at most max from the first-th on, into out: names that start
		// with it, then names that contain it, each by name; every name for "", null for none. once a space
		// follows only the entry that is exactly it matches, so its help stays up while the arguments are typed.
		std::size_t match( const char* typed, const command_entry_t** out, std::size_t max,
		                   std::size_t first = 0 ) const;

		// how many entries match typed, as match lists them.
		std::size_t total( const char* typed ) const;

		std::size_t size( ) const noexcept {
			return m_entries.size( );
		}

	private:
		// calls visit with each match of typed in match's order until it returns false.
		template < typename visit_t >
		void each_match( const char* typed, visit_t&& visit ) const;

		std::vector< command_entry_t > m_entries;
	};

	// what the end of a line completes.
	enum class completes_t : std::uint8_t {
		command,    // a command's or a variable's name
		arguments,  // what follows it: those complete through the command's own completion, not by name
		key,        // the key bind takes
		bound_key,  // and the one unbind takes
	};

	// the part of a line that is completed: a command of its own, from m_start to the end. it is the line's last, after
	// the ';' outside quotes, and once a bind has its key the last command of the bind.
	struct completing_t {
		completes_t m_kind;
		std::size_t m_start;
		bool        m_bind;    // a command of a bind: any can follow, so all are listed before one is typed
		bool        m_quotes;  // its bind has no quote open, so more than one word needs quotes
	};

	completing_t completing( const char* typed ) noexcept;

	// the name completed, for Completions; null while a key is typed, and before anything is, except in a bind.
	const char* typed_name( const char* typed ) noexcept;

	// typed with pick in place of the part completed, in quotes where the bind needs them. a space follows a name and
	// a key, for what comes next.
	std::string completed_line( const char* typed, const std::string& pick );

	// Tab through every completion, not only the ones shown: the index after selected (before it with
	// back) among total, wrapping; -1 (none yet) starts at the first, or the last going back.
	std::int32_t cycle_index( std::int32_t selected, std::size_t total, bool back ) noexcept;

	// the first completion the list shows so that selected is among the shown ones: the list scrolls
	// only as far as it must.
	std::size_t shown_first( std::size_t first, std::int32_t selected, std::size_t shown ) noexcept;

	// a slot's text with each tab as up to four spaces.
	inline constexpr std::size_t shown_capacity{ console_line_t::text_capacity * 2 };

	// a line's text as the console shows it (tabs to the next multiple of four columns) into out; its
	// length.
	std::size_t shown_text( const console_line_t& line, char* out, std::size_t capacity ) noexcept;

	// a place in the output: a line by its sequence and a byte offset into its shown text.
	struct log_point_t {
		std::uint64_t m_line;
		std::size_t   m_offset;
	};

	// what is selected in the output: everything from where a drag started to where it is now, or all
	// of it (Ctrl+A). lines are named by sequence, so the selection stays on them while new ones arrive
	// or the view scrolls.
	class OutputSelection {
	public:
		void clear( ) noexcept {
			m_active = false;
			m_all    = false;
		}

		// a press: nothing selected yet, from here.
		void start( log_point_t at ) noexcept;

		// a drag or a Shift press: up to here.
		void extend( log_point_t at ) noexcept;

		void select_all( ) noexcept;

		bool empty( ) const noexcept;

		// the part of a line selected, as byte offsets into its shown text of length; false when the line
		// is outside the selection. a line within it may have nothing selected (from == to), e.g. a blank
		// one.
		bool range( std::uint64_t line, std::size_t length, std::size_t& from, std::size_t& to ) const noexcept;

	private:
		log_point_t m_anchor{ };
		log_point_t m_focus{ };
		bool        m_active{ };
		bool        m_all{ };
	};

	// the selected text of the lines that match filter (empty or null: every line), oldest first, and
	// how many lines into lines. a long print's continuation follows the slot before it without a new
	// line.
	std::string selection_text( const ConsoleLog& log, const char* filter, const OutputSelection& selection,
	                            std::size_t& lines );

	// one shown line of the log, as the screen binds it: its whole text, and the same split around the
	// selected part.
	struct row_t {
		static constexpr std::size_t text_capacity{ shown_capacity };

		char m_text[ text_capacity ];
		char m_before[ text_capacity ];
		char m_marked[ text_capacity ];

		char          m_after[ text_capacity ];
		char          m_color[ 8 ];  // "#RRGGBB"
		std::int32_t  m_kind;        // console_kind_t
		std::uint64_t m_line;        // the line's sequence
	};

	// splits each row's text around what selection holds of it.
	void mark_rows( row_t* rows, std::size_t count, const OutputSelection& selection ) noexcept;

	// the colour a line shows in: its own for coloured prints, the theme's text and dimmed developer
	// colours otherwise.
	void line_color( const console_line_t& line, char ( &out )[ 8 ] ) noexcept;

	// which part of the log to show. scroll counts matching lines up from the newest; anchor is the
	// newest sequence the last view had, so a view scrolled up stays on the same lines. scrolled to the
	// top, page lines still show.
	struct view_request_t {
		const char*   m_filter;  // case-insensitive; empty or null shows every line
		std::size_t   m_scroll;
		std::uint64_t m_anchor;
		bool          m_anchored;  // m_anchor is set
		std::size_t   m_page;
	};

	struct view_result_t {
		std::size_t   m_rows;      // rows filled
		std::size_t   m_matching;  // lines that match the filter
		std::size_t   m_scroll;    // the scroll kept on the same lines, clamped
		std::uint64_t m_newest;    // newest sequence stored, the next anchor
		bool          m_any;       // the log has a line
	};

	// fills rows, the newest first, with the capacity lines that end m_scroll matching lines up from
	// the newest, unmarked: their whole text in m_before. only those lines are formatted, and without a
	// filter the walk stops once the rows are full.
	view_result_t build_view( const ConsoleLog& log, const view_request_t& request, row_t* rows, std::size_t capacity );

	// the console's height stays between two limits, which follow the Interface scale (dp): the header,
	// the input line, the footer and about 3 output lines, and the screen less a margin, which a press
	// outside needs. console.rml keeps the same limits in its layout (the bar's min-height, .below's).
	inline constexpr float console_min_height_dp{ 220.0f };
	inline constexpr float console_bottom_margin_dp{ 48.0f };

	// a percentage of a screen screen pixels high, dp pixels per dp, as the pixels it takes within the
	// limits.
	float console_height_pixels( float percent, float screen, float dp ) noexcept;

	// a height in pixels, kept within the limits, as a percentage of the screen.
	float console_height_percent( float pixels, float screen, float dp ) noexcept;
}
