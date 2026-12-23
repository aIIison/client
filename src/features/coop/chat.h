#pragma once

#include "chat_logic.h"
#include "config.h"
#include "events.h"
#include "ui.h"
#include "ui_bind.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// the client's chat: its own feed and chat box in place of the game's
// (frontend/chat_takeover.h hands it every line the game's chat HUD prints
// and the say and say_team binds). The feed is a HUD element at the bottom
// left: a line fades in and slides the others up, stays the "Seconds a chat
// line stays" setting (12 by default, the game's hud_saytext_time), then
// fades out. Lines the client causes or that only machines read never show
// (judge_line: the recorded partner's name changes, a partner's
// SourceAutoRecord sync lines), and the game's own filters still apply. The
// chat box opens over the game without pausing it, with the recent lines
// above it, which scroll and select: a drag or Ctrl+A after a press in
// them, Ctrl+C or a right click copies. Its line is the console's
// LineEditor: Shift selects, Ctrl+A, a drag, Ctrl+C, Ctrl+X, Ctrl+V (or
// Shift+Insert, or a right click) with the system clipboard, Home, End and
// Ctrl+Left and Right by words. Enter sends it through the game's own say
// or say_team, Esc closes.
//
// Threads: the takeover's calls and the frame run on the game thread; the
// UI's events (keys, text, clicks) on the thread that draws the UI, and they
// only change the chat box's own state under its lock. Nothing runs per
// frame while the feed is empty and the box is closed.
namespace p2sr::chat {
	// what the chat asks of the game. any but m_run may be null.
	struct chat_sources_t {
		Ui*     m_ui;
		Events* m_events;
		Config* m_config;  // the line time; null: the default

		// runs one console line: the say or say_team Enter sends.
		void ( *m_run )( void* context, const char* line );
		// cl_chatfilters, the game's own chat filter; null: its default.
		std::int32_t ( *m_filter_flags )( void* context );
		// whether the HUD layer shows (the HUD row is on); null: always. off,
		// the game's own chat stays, so chat is never lost.
		bool ( *m_hud )( void* context );
		// the feed's clock in seconds; null: the steady clock. for the tests.
		double ( *m_clock )( void* context );
		void* m_context;
	};

	class Chat {
	public:
		static constexpr const char* screen_id     = "chat";
		static constexpr const char* feed_element  = "chat_feed";
		static constexpr const char* model_name    = "chat";
		static constexpr const char* document      = "screens/chat/chat.rml";
		static constexpr const char* feed_document = "screens/chat/chat_feed.rml";
		// how long a line stays in the feed, in seconds: the game's
		// hud_saytext_time, 12 by default.
		static constexpr const char*  line_seconds_setting = "chat_line_seconds";
		static constexpr std::int32_t default_line_seconds{ 12 };
		static constexpr std::int32_t max_line_seconds{ 60 };
		// the feed's fade out, the theme's 0.2 s.
		static constexpr double fade_seconds{ 0.2 };
		// the feed's lines shown at once (older ones fade early), the rows it
		// holds before it starts over, and the chat box's lines.
		static constexpr std::size_t feed_shown{ 8 };
		static constexpr std::size_t feed_capacity{ 24 };
		static constexpr std::size_t box_rows{ 12 };
		// where the feed's bottom left corner sits, in fractions of the screen.
		static constexpr float feed_x{ 0.025f };
		static constexpr float feed_y{ 0.74f };

		Chat( ) = default;
		~Chat( );
		Chat( const Chat& )            = delete;
		Chat& operator=( const Chat& ) = delete;

		bool install( const chat_sources_t& sources );
		void remove( );

		// game thread, from the game's ChatPrintf: true when the chat took the
		// line (shown or kept out); false hands it back to the game's chat.
		// source is the chat HUD that printed it.
		bool receive( std::int32_t player, std::int32_t filter, const char* text, const void* source );

		// game thread: the say bind (team: say_team). false when the chat
		// can't open; the game's own box opens then.
		bool open( bool team );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the client named a player (the recorded partner's runner), or took
		// that name back (null): the name-change lines that name it are the
		// client's own doing.
		void client_renamed( const char* name );

		// the screen's input, also for p2sr_chat. key is RmlUi's key
		// identifier; text is UTF-8 typed text.
		void key( std::int32_t key, bool control, bool shift );
		void text( const char* text );
		void scroll( float lines );
		void set_input( const char* text );
		void submit( );
		// selections as a drag makes them: in the lines shown above the box
		// from a row's byte offset to another's (rows count from the oldest
		// shown), and in the line.
		void select_history( std::size_t from_row, std::size_t from_offset, std::size_t to_row, std::size_t to_offset );
		void select_input( std::size_t from, std::size_t to );
		std::string input( ) const;
		bool        input_selection( std::size_t& start, std::size_t& end ) const;
		bool        team( ) const noexcept {
            return m_team;
		}

		// what the frame last bound and what was judged, for tests and p2sr_chat.
		std::size_t feed_count( ) const noexcept {
			return m_feed_count;
		}
		const row_t* feed_rows( ) const noexcept {
			return m_feed_rows;
		}
		std::size_t history_count( ) const noexcept {
			return m_history_count;
		}
		const row_t* history_rows( ) const noexcept {
			return m_history_rows;
		}
		const History& history( ) const noexcept {
			return m_history;
		}
		std::uint64_t judged( verdict_t verdict ) const noexcept {
			return m_judged[ static_cast< std::size_t >( verdict ) ];
		}
		// the last line kept out for a reason; empty for none.
		const char* last_kept_out( verdict_t verdict ) const noexcept {
			return m_kept_out[ static_cast< std::size_t >( verdict ) ];
		}
		// the say lines sent, the newest last.
		const std::vector< std::string >& sent( ) const noexcept {
			return m_sent;
		}

		// the game thread's part, once per frame while installed; public for
		// p2sr_chat, which runs it at once.
		void frame( );

	private:
		static constexpr std::size_t verdict_count{ 4 };

		// what a held left button is selecting.
		enum class drag_t : std::uint8_t {
			none,
			input,
			history,
		};

		bool bind_model( );
		void bind_events( model_binder_t& bind );
		void wheel( float notches );
		void release( );

		// the mouse on the line and the lines above it, and the box's buttons.
		static void on_field_press( void* context, const char* const* arguments, std::size_t count );
		static void on_field_drag( void* context, const char* const* arguments, std::size_t count );
		static void on_line_press( void* context, const char* const* arguments, std::size_t count );
		static void on_line_drag( void* context, const char* const* arguments, std::size_t count );
		static void on_action( void* context, const char* const* arguments, std::size_t count );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_setting( void* context, setting_id_t setting );

		// under m_mutex.
		void control_key( std::int32_t key, bool shift );
		void copy_field( bool cut );
		void press_history( std::size_t row, std::size_t offset, bool extend );
		bool row_line( std::size_t row, std::uint64_t& line ) const noexcept;
		void scroll_by( std::ptrdiff_t lines );
		void insert( const char* text );

		// the frame's parts, game thread.
		void   update_feed( double time );
		void   add_feed_lines( double time );
		void   build_box( );
		void   paste( );
		void   copy_history( );
		double line_seconds( ) const;
		double now( ) const;

		chat_sources_t m_sources{ };
		ui_model_t     m_model{ invalid_model };
		setting_id_t   m_line_setting{ invalid_setting };
		bool           m_installed{ };
		bool           m_listening_config{ };
		bool           m_open{ };
		bool           m_team{ };
		bool           m_feed_shown{ };

		std::atomic_bool m_swallow_text{ };  // the bind's own key may still type its character

		History       m_history;
		Renames       m_renames;
		char          m_partner_name[ Renames::name_capacity ]{ };
		std::uint64_t m_judged[ verdict_count ]{ };
		char          m_kept_out[ verdict_count ][ line_t::text_capacity ]{ };

		// the feed: the kept lines after the last one it let go, while any
		// shows or fades. a row leaves only once every row has faded, so the rows the
		// UI made for the lines never shift under them.
		std::uint64_t m_feed_last{ };    // the newest line in the feed
		double        m_next_change{ };  // when the feed next changes by itself
		double        m_flush_time{ };   // when a full feed started fading
		bool          m_feed_dirty{ };
		bool          m_feed_flushing{ };  // full: every row fades, then the feed starts over

		// the box's own state, changed by the UI's events.
		mutable std::mutex         m_mutex;
		console::LineEditor        m_input;
		console::OutputSelection   m_selection;
		bool                       m_history_focus{ };  // Ctrl+A and Ctrl+C act on the lines above
		drag_t                     m_drag{ drag_t::none };
		std::size_t                m_scroll{ };  // lines up from the newest
		std::uint64_t              m_row_lines[ box_rows ]{ };
		std::size_t                m_row_line_count{ };
		std::string                m_clipboard;  // goes on the clipboard at the next frame
		bool                       m_put_clipboard{ };
		bool                       m_copy{ };
		bool                       m_paste{ };
		bool                       m_close{ };
		std::vector< std::string > m_pending;  // say lines to run at the next frame
		std::uint32_t              m_state_revision{ 1 };
		std::uint32_t              m_built_revision{ };
		std::uint64_t              m_built_newest{ };
		std::vector< std::string > m_sent;

		// bound values.
		row_t                 m_feed_rows[ feed_capacity ]{ };
		std::size_t           m_feed_count{ };
		row_t                 m_history_rows[ box_rows ]{ };
		std::size_t           m_history_count{ };
		console::field_view_t m_input_view{ };
		bool                  m_team_view{ };
		bool                  m_focus_input{ true };
		bool                  m_scrolled{ };
	};
}
