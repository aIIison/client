#pragma once

#include "config.h"
#include "console_capture.h"
#include "console_logic.h"
#include "events.h"
#include "ui.h"
#include "ui_bind.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// the client's console: its own screen in place of the game's console
// panel, which never shows (frontend/console_takeover.h). It drops down from
// the top of the screen as a bar over the game, as tall as the
// console height setting says; a drag on its bottom edge sets that height
// and a double click there puts the default back. It shows the game's console output live
// from the engine's capture (engine/console_capture.h), with the engine's
// colours and a filter, and runs what is typed through the engine's command
// buffer, exactly as the stock console does. A drag selects output across
// lines, Ctrl+A all of it; Ctrl+C, the Copy button or a right click's Copy
// copies the selection (everything shown when nothing is selected). The
// input line keeps a history (saved in the user data folder), completes
// command and variable names with each variable's value and help, and a
// command's arguments through the game's own completion (map names for map),
// Tab going through every match while the list of 8 scrolls, and
// selects with Shift and the arrows, a drag or Ctrl+A for Ctrl+C and Ctrl+X;
// Ctrl+V, Shift+Insert or a right click pastes into it.
// The console key (whatever toggleconsole or showconsole is bound to, ` by
// default; the Controls page sets it) opens and closes it, over the menus and
// in a map alike. In a level it pauses the game as the stock console does:
// where the game's own console key path can open it (m_key_to_game)
// the key goes to the game, whose bind opens it through the takeover at the
// stock timing; closing it resumes the game if opening it paused it.
//
// Threads: the UI's events (keys, text, clicks) arrive on the thread that
// draws the UI and only change the console's own state under its lock; the
// frame on the game thread does the rest: opening and closing, the engine
// calls, the commands run, the bound values. The shortcut listener runs on
// the window thread and only sets a flag.
namespace p2sr::console {
	// what the console asks of the game. any but m_run may be null.
	struct console_sources_t {
		Ui*     m_ui;
		Events* m_events;
		Config* m_config;  // the height setting; null: the default height

		// the captured output; null while there's none (the console doesn't open then).
		ConsoleLog* ( *m_log )( void* context );
		// every command and variable, for completion.
		bool ( *m_commands )( void* context, console_command_visit_fn_t visit, void* visit_context );
		// the game's own completion of a command's arguments: each
		// whole line it offers for what's typed. null: names only.
		bool ( *m_arguments )( void* context, const char* line, console_argument_visit_fn_t visit,
		                       void* visit_context );
		// a variable's value; null for a command.
		const char* ( *m_value )( void* context, const char* name );
		// what an engine key code is bound to; null for nothing.
		const char* ( *m_binding )( void* context, std::int32_t code );
		// runs one line, as typed into the console.
		void ( *m_run )( void* context, const char* line );
		// runs one of the console's own settings or start lines without
		// echoing it. null: m_run.
		void ( *m_apply )( void* context, const char* line );
		// game thread, as it opens: pause the game the stock console's way;
		// true when it did, and m_resume runs when it closes.
		bool ( *m_pause )( void* context ){ };
		void ( *m_resume )( void* context ){ };
		// game thread, each frame while it's closed: the console key would
		// pause the game, and the game's own bind of it reaches the console
		// (the takeover), so the key goes to the game instead of opening it
		// here: the pause then comes at the stock console's moment.
		bool ( *m_key_to_game )( void* context ){ };
		void* m_context;

		std::string m_history_path;  // empty: the history isn't kept
	};

	// one completion the screen lists.
	struct suggestion_t {
		char m_name[ 64 ];
		char m_value[ 64 ];  // a variable's value; empty for a command
		char m_help[ 160 ];  // the first line of its help
		bool m_variable;
		bool m_selected;
	};

	// Console > Show client details: the client's status lines and
	// traces in the console. The core adds it before any feature prints, as
	// it gates engine/console.h's console_detail.
	setting_info_t details_setting_info( ) noexcept;

	class Console {
	public:
		static constexpr const char* screen_id  = "console";
		static constexpr const char* model_name = "console";
		static constexpr const char* document   = "screens/console/console.rml";
		// how far down the screen the bar reaches, in percent of its height,
		// kept within console_height_pixels' limits as it shows. the bottom
		// edge's drag sets it, saved as a whole percent when it ends.
		static constexpr const char*  height_setting = "console_height";
		static constexpr std::int32_t default_height{ 40 };
		// the game's console settings the Settings screen sets:
		// how many lines its notify area at the top left keeps and for how
		// long (contimes, con_notifytime).
		static constexpr const char*  notify_lines_setting = "console_notify_lines";
		static constexpr const char*  notify_time_setting  = "console_notify_time";
		static constexpr std::int32_t default_notify_lines{ 0 };
		static constexpr std::int32_t max_notify_lines{ 32 };
		static constexpr std::int32_t default_notify_time{ 8 };
		static constexpr std::int32_t max_notify_time{ 60 };
		// run once at the start, with no Settings row: the game's
		// developer messages on, and no physics penetration error boxes.
		// the console still changes either for the session.
		static constexpr const char* start_lines[]{ "developer 1", "phys_penetration_error_time 0" };
		// the filter box's text, kept between sessions: the box starts
		// with it, editing the box changes it, and the Settings row edits the
		// same value. empty: no filter.
		static constexpr const char* filter_setting = "console_filter";

		// rows bound: more than the screen shows at once, so it is always full.
		static constexpr std::size_t row_capacity{ 64 };
		static constexpr std::size_t suggestion_capacity{ 8 };
		// lines Page Up and Page Down move, and what still shows scrolled to the top.
		static constexpr std::size_t page_lines{ 20 };
		// how many frames apart the console key's binds are looked up again.
		static constexpr std::uint32_t binding_interval_frames{ 300 };

		Console( ) = default;
		~Console( );
		Console( const Console& )            = delete;
		Console& operator=( const Console& ) = delete;

		bool install( const console_sources_t& sources );
		void remove( );

		// off: it doesn't open, its keys go to the game, and it closes at its next frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// game thread. false when it's off, has no output to show, or the UI
		// can't show it; the stock console opens then.
		bool open( );
		void close( );
		// game thread: the game ended the pause itself (toggleconsole, as it
		// does for the stock panel): closes without m_resume.
		void close_for_game( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// open, and opening it paused the game (m_sources.m_pause).
		bool holding_pause( ) const noexcept {
			return m_open && m_paused;
		}

		// UiBackend's shortcut listener: the console key toggles it from
		// anywhere. true keeps the key from the game
		// and from the screen under it.
		static bool on_shortcut( void* context, std::int32_t ui_key, bool down );

		// the screen's input, also for the sandbox and p2sr_console. key is
		// RmlUi's key identifier; text is UTF-8 typed text.
		void key( std::int32_t key, bool control, bool shift );
		void text( const char* text );
		void scroll( float lines );
		void set_input( const char* text );
		void set_filter( const char* text );
		// the filter box's text.
		std::string filter( ) const;
		// runs what the input line holds, as Enter does.
		void submit( );

		// selections as a drag makes them, for the sandbox and p2sr_console:
		// in the output from a shown row's byte offset to another's (rows
		// count from the newest, as rows( ) has them), and in the input line.
		// either one takes Ctrl+A and Ctrl+C after.
		void select_output( std::size_t from_row, std::size_t from_offset, std::size_t to_row, std::size_t to_offset );
		void select_input( std::size_t from, std::size_t to );

		// the bottom edge's drag, as the screen's events make it, also
		// for the sandbox and the tests: a press on the edge at the mouse's
		// y, on a screen screen pixels high with dp pixels per dp; the mouse
		// moving to y, which sizes the console from there at once (the edge
		// keeps where it was held); the release, which saves the height; and
		// a double click, which puts the default back.
		void resize_press( float y, float screen, float dp );
		void resize_move( float y );
		void resize_release( );
		void resize_reset( );
		// the height shown, in percent, as the frame last bound it.
		float height( ) const noexcept {
			return m_height;
		}

		// the input line's text and its selection, for p2sr_console.
		std::string input( ) const;
		bool        input_selection( std::size_t& start, std::size_t& end ) const;

		// what the frame last bound, for tests and p2sr_console.
		std::size_t row_count( ) const noexcept {
			return m_row_count;
		}
		const row_t* rows( ) const noexcept {
			return m_rows.get( );
		}
		std::size_t suggestion_count( ) const noexcept {
			return m_suggestion_count;
		}
		const suggestion_t* suggestions( ) const noexcept {
			return m_suggestions;
		}
		std::size_t history_size( ) const noexcept {
			return m_history.size( );
		}

		// the game thread's part: once per frame while installed. public for
		// the sandbox, which has no game.
		void frame( );

	private:
		// the line or the filter the keys edit.
		enum class field_t : std::int32_t {
			input,
			filter,
		};

		// what a held left button is selecting.
		enum class drag_t : std::uint8_t {
			none,
			input,
			filter,
			output,
		};

		void add_settings( Config& config );
		bool bind_model( );
		void bind_events( model_binder_t& bind );
		void wheel( float notches );
		void release( );
		void edge_press( float y, float screen, float dp, std::int32_t button );

		// the mouse on the fields and the output, a suggestion picked, and the
		// right click menu.
		static void on_field_press( void* context, const char* const* arguments, std::size_t count );
		static void on_field_drag( void* context, const char* const* arguments, std::size_t count );
		static void on_output_press( void* context, const char* const* arguments, std::size_t count );
		static void on_output_drag( void* context, const char* const* arguments, std::size_t count );
		static void on_complete( void* context, const char* const* arguments, std::size_t count );
		static void on_action( void* context, const char* const* arguments, std::size_t count );

		static void on_frame( void* context, const frame_event_t& event );

		LineEditor& editor( ) noexcept {
			return m_field == field_t::filter ? m_filter : m_input;
		}

		// takes m_mutex.
		void insert( const char* text );

		// under m_mutex.
		void input_changed( );
		void control_key( std::int32_t key, bool shift );
		void submit_line( );  // Enter
		void leave_field( );  // Escape
		void press_output( std::size_t row, std::size_t offset, bool extend );
		bool row_line( std::size_t row, std::uint64_t& line ) const noexcept;
		void copy_field( bool cut );
		bool suggesting( ) const;
		void cycle( bool back );
		// typed's arguments as the game completes them are known and some
		// are offered; under the lock.
		bool argument_list( const char* typed ) const;
		void browse( bool older );
		void scroll_by( std::ptrdiff_t lines );

		// what the UI's events left for the frame to do.
		struct requests_t {
			bool                       m_close{ };
			bool                       m_copy{ };
			bool                       m_paste{ };
			bool                       m_clear{ };
			bool                       m_put_clipboard{ };
			std::vector< std::string > m_pending;
			std::string                m_clipboard;
		};

		// the frame's parts, game thread.
		void        take_requests( requests_t& now );
		void        run_requests( requests_t& now, ConsoleLog& log );
		void        refresh_keys( );
		void        refresh_commands( );
		void        refresh_arguments( );
		void        refresh_height( );
		void        apply_engine_settings( );
		void        store_filter( );
		static void on_setting( void* context, setting_id_t setting );
		void        build_fields( );
		void        build_rows( ConsoleLog& log );
		void        copy_output( ConsoleLog& log );
		void        paste( );
		void        load_history( );
		void        save_history( );
		void        publish( );

		bool console_key( std::int32_t code ) const noexcept;

		console_sources_t m_sources{ };
		ui_model_t        m_model{ invalid_model };
		setting_id_t      m_height_setting{ invalid_setting };
		bool              m_installed{ };
		bool              m_open{ };
		std::uint32_t     m_frames{ };

		std::atomic_bool m_enabled{ true };
		std::atomic_bool m_have_log{ };
		std::atomic_bool m_toggle{ };          // the shortcut asked to open or close
		std::atomic_bool m_key_held{ };        // the shortcut's key is down
		std::atomic_bool m_swallow_text{ };    // the shortcut's key may still type its character
		std::atomic_bool m_key_to_game{ };     // the shortcut's key goes to the game's bind (m_sources.m_key_to_game)
		std::atomic_bool m_height_pending{ };  // the frame reads the height even while closed
		bool             m_paused{ };          // opening it paused the game: closing resumes it
		// engine key codes (below 128) that toggle the console.
		std::atomic< std::uint64_t > m_keys[ 2 ]{ };

		// the console's own state, changed by the UI's events.
		mutable std::mutex m_mutex;
		LineEditor         m_input;
		LineEditor         m_filter;
		std::string        m_draft;  // the line before history browsing
		History            m_history;
		bool               m_history_dirty{ };
		field_t            m_field{ field_t::input };
		std::size_t        m_scroll{ };
		std::uint64_t      m_anchor{ };
		bool               m_anchored{ };
		OutputSelection    m_selection;
		bool               m_output_focus{ };  // Ctrl+A and Ctrl+C act on the output
		drag_t             m_drag{ drag_t::none };
		// the bottom edge's drag: the height it gives, in percent; the
		// screen's height and dp ratio and how far below the edge the mouse
		// held it, in pixels; and what the frame does with it.
		float         m_live_height{ static_cast< float >( default_height ) };
		bool          m_resizing{ };
		float         m_resize_screen{ };
		float         m_resize_dp{ };
		float         m_resize_grab{ };
		bool          m_height_save{ };   // the drag ended: the setting takes the height
		bool          m_height_reset{ };  // the double click: the setting takes its default
		bool          m_menu{ };          // the right click's menu shows
		std::int32_t  m_menu_x{ };
		std::int32_t  m_menu_y{ };
		std::uint64_t m_row_lines[ row_capacity ]{ };  // the shown rows' lines, for the UI's events
		std::size_t   m_row_line_count{ };
		std::string   m_clipboard;  // goes on the clipboard at the next frame
		bool          m_put_clipboard{ };
		std::int32_t  m_selected{ -1 };  // the suggestion Tab chose, among all of them
		std::size_t   m_first_shown{ };  // the first suggestion the list shows while Tab cycles
		std::string   m_cycle_prefix;    // what was typed before Tab
		bool          m_cycling{ };
		// the game's completion of a command's arguments, for m_arguments_for
		// (the frame fills it).
		std::vector< command_entry_t > m_arguments;
		std::string                    m_arguments_for;
		bool                           m_arguments_known{ };
		std::vector< std::string >     m_pending;  // lines to run at the next frame
		bool                           m_close{ };
		bool                           m_copy{ };
		bool                           m_paste{ };  // the clipboard goes into the field at the next frame
		bool                           m_clear{ };
		std::uint32_t                  m_state_revision{ 1 };

		// the frame's own.
		Completions   m_completions;
		bool          m_listening_config{ };
		std::uint32_t m_built_revision{ };
		std::uint64_t m_built_log{ ~0ull };
		bool          m_rows_stale{ true };

		// the settings that set a game variable, in engine_settings' order.
		static constexpr std::size_t engine_setting_count{ 2 };
		setting_id_t                 m_engine_settings[ engine_setting_count ]{ invalid_setting, invalid_setting };
		std::uint32_t                m_engine_pending{ };  // bits of m_engine_settings to send at the next frame
		bool                         m_start_pending{ };   // start_lines go to the game at the next frame
		setting_id_t                 m_filter_setting{ invalid_setting };

		// bound values. each field shows as the text before its selection (or
		// its caret), the selection and the rest; the caret sits at the
		// selection's start or end.
		field_view_t m_input_view{ };
		field_view_t m_filter_view{ };
		std::int32_t m_focus{ };  // field_t
		bool         m_filtering{ };
		bool         m_scrolled{ };
		float        m_height{ static_cast< float >( default_height ) };
		std::int32_t m_height_stored{ default_height };  // the setting as last read or set
		bool         m_resizing_shown{ };                // the edge is held: the height follows at once
		bool         m_menu_shown{ };
		std::int32_t m_menu_left{ };
		std::int32_t m_menu_top{ };
		char         m_status[ 96 ]{ };
		// made once, off the stack: each row holds its text four times.
		std::unique_ptr< row_t[] > m_rows{ new row_t[ row_capacity ]{} };
		std::size_t                m_row_count{ };
		suggestion_t               m_suggestions[ suggestion_capacity ]{ };
		std::size_t                m_suggestion_count{ };
	};
}
