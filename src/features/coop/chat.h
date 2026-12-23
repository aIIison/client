#pragma once

#include "callback.h"
#include "chat_logic.h"
#include "config.h"
#include "events.h"
#include "ui.h"
#include "ui_bind.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// the client's chat in place of the game's: a feed of the lines at the bottom left, and a chat box
// that opens over the game without pausing it. frontend/chat_takeover.h hands it every line the
// game prints and the say binds.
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
		// whether the HUD layer shows; null: always. off, the game's own chat stays, so chat is never lost.
		bool ( *m_hud )( void* context );

		// the feed's clock in seconds; null: the steady clock. for the tests.
		double ( *m_clock )( void* context );
		void* m_context;
	};

	// the takeover's calls and the frame run on the game thread. the UI's events come from the thread
	// that draws it: they only change the box's own state, under its lock.
	class Chat {
	public:
		static constexpr const char* screen_id     = "chat";
		static constexpr const char* feed_element  = "chat_feed";
		static constexpr const char* model_name    = "chat";
		static constexpr const char* document      = "screens/chat/chat.rml";
		static constexpr const char* feed_document = "screens/chat/chat_feed.rml";

		// how long a line stays in the feed, in seconds: the game's hud_saytext_time, 12 by default.
		static constexpr const char*  line_seconds_setting = "chat_line_seconds";
		static constexpr std::int32_t default_line_seconds{ 12 };
		static constexpr std::int32_t max_line_seconds{ 60 };

		// the feed's fade out, the theme's 0.2 s.
		static constexpr double fade_seconds{ 0.2 };

		// the feed's lines shown at once (older ones fade early), the rows it holds before it starts over,
		// and the chat box's lines.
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

		// game thread, from the game's ChatPrintf: true when the chat took the line (shown or kept out),
		// false hands it back. source is the chat HUD that printed it.
		bool receive( std::int32_t player, std::int32_t filter, const char* text, const void* source );

		// game thread: the say bind (team: say_team). false when the chat can't open; the game's own box
		// opens then.
		bool open( bool team );
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// the client named a player (the recorded partner's runner), or took that name back (null): the
		// game's lines about it are kept out.
		void client_renamed( const char* name );

		// the screen's input, also for p2sr_chat. key is RmlUi's key identifier; text is UTF-8 typed text.
		void key( std::int32_t key, bool control, bool shift );
		void text( const char* text );
		void scroll( float lines );
		void set_input( const char* text );
		void submit( );
		// selections as a drag makes them: in the lines above the box, from a row's byte offset to
		// another's (rows count from the oldest shown), and in the line.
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

		// the game thread's part, once per frame while installed; public for p2sr_chat, which runs it at
		// once.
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
		void press_field( std::optional< std::size_t > offset, std::int32_t button, bool shift );
		void drag_field( std::size_t offset );
		void press_line( std::size_t row, std::optional< std::size_t > offset, std::int32_t button, bool shift );
		void drag_line( std::size_t row, std::size_t offset );
		void action( const char* action );

		void on_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );

		// the box's state, under m_mutex.
		void control_key( std::int32_t key, bool shift );
		void copy_field( bool cut );
		void press_history( std::size_t row, std::size_t offset, bool extend );
		bool row_line( std::size_t row, std::uint64_t& line ) const noexcept;
		void scroll_by( std::ptrdiff_t lines );
		void insert( const char* text );

		// when the feed's rows change next.
		struct fades_t {
			double m_next;       // the next row fades
			double m_last;       // the last row faded, or will
			bool   m_any_shown;  // a row hasn't faded yet
		};

		fades_t fade_rows( double time );
		double  fade_time( std::size_t index, double time ) const;

		// the frame's parts, game thread.
		bool   hud_shown( ) const;
		void   run_box( bool enabled );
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

		bool m_open{ };
		bool m_team{ };
		bool m_feed_shown{ };

		// the bind's own key may still type its character.
		std::atomic_bool m_swallow_text{ };

		// the lines kept, and what became of the others.
		History m_history;

		// the names the client gave a player.
		Renames       m_renames;
		char          m_partner_name[ Renames::name_capacity ]{ };
		std::uint64_t m_judged[ verdict_count ]{ };
		char          m_kept_out[ verdict_count ][ line_t::text_capacity ]{ };

		// the feed. a row leaves only once every row has faded, so the rows the UI made for the lines never
		// shift under them.
		std::uint64_t m_feed_last{ };    // the newest line in the feed
		double        m_next_change{ };  // when the feed next changes by itself
		double        m_flush_time{ };   // when a full feed started fading
		bool          m_feed_dirty{ };
		bool          m_feed_flushing{ };  // full: every row fades, then the feed starts over

		// the box's own state, changed by the UI's events: the line typed, and the lines selected.
		mutable std::mutex       m_mutex;
		console::LineEditor      m_input;
		console::OutputSelection m_selection;
		bool                     m_history_focus{ };  // Ctrl+A and Ctrl+C act on the lines above
		drag_t                   m_drag{ drag_t::none };

		// where it is scrolled to, and the lines its rows show.
		std::size_t   m_scroll{ };  // lines up from the newest
		std::uint64_t m_row_lines[ box_rows ]{ };
		std::size_t   m_row_line_count{ };

		// what the next frame does with the clipboard, the box and the say lines.
		std::string                m_clipboard;  // goes on the clipboard at the next frame
		bool                       m_put_clipboard{ };
		bool                       m_copy{ };
		bool                       m_paste{ };
		bool                       m_close{ };
		std::vector< std::string > m_pending;  // say lines to run at the next frame

		// whether the box has to be built again.
		std::uint32_t m_state_revision{ 1 };
		std::uint32_t m_built_revision{ };
		std::uint64_t m_built_newest{ };

		std::vector< std::string > m_sent;

		// bound values.
		row_t       m_feed_rows[ feed_capacity ]{ };
		std::size_t m_feed_count{ };
		row_t       m_history_rows[ box_rows ]{ };
		std::size_t m_history_count{ };

		// the line being typed.
		console::field_view_t m_input_view{ };
		bool                  m_team_view{ };
		bool                  m_focus_input{ true };
		bool                  m_scrolled{ };
	};
}
