#pragma once

#include "callback.h"
#include "config.h"
#include "console_capture.h"
#include "console_completion.h"
#include "console_logic.h"
#include "events.h"
#include "feature.h"
#include "ui.h"
#include "ui_bind.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// the client's console in place of the game's panel (frontend/console_takeover.h): a bar from the
// top of the screen with the game's output, live and filtered, and a line that runs commands
// through the engine's buffer, with history and completion.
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

		// the game's own completion of a command's arguments: each whole line it offers for what's typed.
		// null: names only.
		bool ( *m_arguments )( void* context, const char* line, console_argument_visit_fn_t visit,
		                       void* visit_context );

		// what such a line does, shown beside it; null for nothing to say.
		const char* ( *m_argument_note )(void* context, const char* line){ };

		// a variable's value, and the one it starts with; null for a command.
		const char* ( *m_value )( void* context, const char* name );
		const char* ( *m_default )(void* context, const char* name){ };

		// what an engine key code is bound to; null for nothing.
		const char* ( *m_binding )( void* context, std::int32_t code );

		// runs one line, as typed into the console.
		void ( *m_run )( void* context, const char* line );

		// runs one of the console's own settings or start lines without echoing it. null: m_run.
		void ( *m_apply )( void* context, const char* line );

		// game thread, as it opens: pause the game the stock console's way. true when it did, and m_resume
		// runs when it closes.
		bool ( *m_pause )( void* context ){ };
		void ( *m_resume )( void* context ){ };

		// game thread, each frame while it's closed: whether the console key goes to the game, whose own
		// bind then opens the console, so the pause comes at the stock moment.
		bool ( *m_key_to_game )( void* context ){ };

		// whether the loading screen shows.
		bool ( *m_loading )( void* context ){ };

		// game thread, as it opens: the player's own filters may have changed.
		void ( *m_read_filters )( void* context ){ };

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

	// Console > Client details: the client's status lines and traces in the console. the core adds
	// it before any feature prints, as it gates engine/console.h's console_detail.
	setting_info_t details_setting_info( ) noexcept;

	// the UI's events arrive on the thread that draws it and only change the console's own state, under
	// its lock; the frame on the game thread does the rest. the shortcut runs on the window thread.
	class Console : public Feature< Console > {
	public:
		static constexpr const char* screen_id  = "console";
		static constexpr const char* model_name = "console";
		static constexpr const char* document   = "screens/console/console.rml";

		// how far down the screen the bar reaches, in percent, kept within console_height_pixels' limits as
		// it shows. the bottom edge's drag sets it, saved as a whole percent.
		static constexpr const char*  height_setting = "console_height";
		static constexpr std::int32_t default_height{ 40 };

		// the game's notify area at the top left: how many lines it keeps and for how long (contimes,
		// con_notifytime).
		static constexpr const char*  notify_lines_setting = "console_notify_lines";
		static constexpr const char*  notify_time_setting  = "console_notify_time";
		static constexpr std::int32_t default_notify_lines{ 0 };
		static constexpr std::int32_t max_notify_lines{ 32 };
		static constexpr std::int32_t default_notify_time{ 8 };
		static constexpr std::int32_t max_notify_time{ 60 };

		// run once at the start, with no Settings row: the game's developer messages on, and no physics
		// penetration error boxes.
		static constexpr const char* start_lines[]{ "developer 1", "phys_penetration_error_time 0" };

		// the filter box's text, kept between sessions; the Settings row edits the same value. empty: no
		// filter.
		static constexpr const char* filter_setting = "console_filter";

		// rows bound: more than the screen shows at once, so it is always full.
		static constexpr std::size_t row_capacity{ 64 };
		static constexpr std::size_t suggestion_capacity{ 8 };

		// lines Page Up and Page Down move, and what still shows scrolled to the top.
		static constexpr std::size_t page_lines{ 20 };

		// how many frames apart the console key's binds are looked up again.
		static constexpr std::uint32_t binding_interval_frames{ 300 };

		Console( );
		~Console( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		bool install( const console_sources_t& sources );

		// game thread. false when it's off, has no output to show, or the UI can't show it; the stock console opens then.
		// off, its keys go to the game, and it closes at its next frame.
		bool open( );
		void close( );

		// game thread: the game ended the pause itself (toggleconsole, as it does for the stock panel):
		// closes without m_resume.
		void close_for_game( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// open, and in front of the loading screen: it was opened while that showed. a load that starts later covers it.
		bool over_loading( ) const noexcept {
			return m_open && m_over_loading;
		}

		// open, and opening it paused the game (m_sources.m_pause).
		bool holding_pause( ) const noexcept {
			return m_open && m_paused;
		}

		// UiBackend's shortcut listener: the console key toggles it from anywhere. true keeps the key from
		// the game and from the screen under it.
		bool on_shortcut( std::int32_t ui_key, bool down );

		// the screen's input, also for the sandbox and p2sr_console. key is RmlUi's key identifier; text is
		// UTF-8 typed text.
		void key( std::int32_t key, bool control, bool shift );
		void text( const char* text );
		void scroll( float lines );

		// folds or opens the message that starts on a shown row, clicked at the mouse's y with dp pixels per dp.
		void fold( std::size_t row, float y, float dp );
		void set_input( const char* text );
		void set_filter( const char* text );

		// the filter box's text.
		std::string filter( ) const;

		// runs what the input line holds, as Enter does.
		void submit( );

		// selections as a drag makes them: in the output from a shown row's byte offset to another's (rows
		// count from the newest), and in the input line. either one takes Ctrl+A and Ctrl+C after.
		void select_output( std::size_t from_row, std::size_t from_offset, std::size_t to_row, std::size_t to_offset );
		void select_input( std::size_t from, std::size_t to );

		// the bottom edge's drag: a press at the mouse's y on a screen of so many pixels, with dp pixels
		// per dp, the mouse moving, the release, which saves the height, and a double click, which puts the
		// default back.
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

		// the game thread's part, once per frame while installed. public for the sandbox, which has no
		// game.
		void frame( );

	private:
		// console_view.cpp: what the page shows of the output, the fields and the completions.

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

		// what it does with the client (console_client.cpp).
		console_sources_t client_sources( ) const;
		void              run_typed_line( const char* line );
		bool              pause_level( );
		void              resume_level( );
		bool              key_to_game( ) const;

		void add_settings( Config& config );
		bool bind_model( );
		void bind_events( model_binder_t& bind );

		// the shortcut's key, on the window thread.
		bool shortcut( std::int32_t code, bool down );
		bool console_key( std::int32_t code ) const noexcept;

		// the mouse: console_input.cpp.
		void wheel( float notches );
		void release( );
		void edge_press( float y, float screen, float dp, std::int32_t button );
		void press_field( std::int32_t field, std::optional< std::size_t > offset, std::int32_t button, bool shift );
		void drag_field( std::int32_t field, std::size_t offset );
		void press_row( std::size_t row, std::optional< std::size_t > offset, std::int32_t button, bool shift,
		                std::int32_t x, std::int32_t y );
		void drag_row( std::size_t row, std::size_t offset );

		// a suggestion picked, and the right click menu.
		void complete( std::size_t index );
		void action( const char* action );

		void toggle( );
		bool loading( ) const;
		void on_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );

		LineEditor& editor( ) noexcept {
			return m_field == field_t::filter ? m_filter : m_input;
		}

		// takes m_mutex.
		void insert( const char* text );

		// the keys, under m_mutex: console_input.cpp.
		void input_changed( );
		void control_key( std::int32_t key, bool shift );
		bool edit_key( std::int32_t key, bool shift );
		void submit_line( );  // Enter
		void leave_field( );  // Escape
		void copy_field( bool cut );
		bool suggesting( ) const;
		void cycle( bool back );

		// what is completed: the line, or what was typed of it before Tab.
		const char* typed_line( ) const noexcept {
			return m_cycling ? m_cycle_prefix.c_str( ) : m_input.text( );
		}

		// whether there are completions of the arguments typed, and how many.
		bool        argument_list( const char* typed ) const;
		std::size_t argument_count( const char* typed ) const;
		void        forget_arguments( );
		void        browse( bool older );
		void        scroll_by( std::ptrdiff_t lines );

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
		void take_requests( requests_t& now );
		void run_requests( requests_t& now, ConsoleLog& log );
		void show_changes( ConsoleLog& log );
		void refresh_keys( );
		void refresh_commands( );
		void refresh_arguments( );
		void find_arguments( const char* typed, std::vector< command_entry_t >& found ) const;
		void find_keys( const char* typed, bool bound_only, std::vector< command_entry_t >& found ) const;
		void apply_engine_settings( );
		void store_filter( );
		void show_filter( const char* text );
		void build_fields( );
		void build_suggestions( );
		void build_rows( ConsoleLog& log );
		void copy_output( ConsoleLog& log );
		void paste( );
		void load_history( );
		void save_history( );
		void publish( );

		// the height: console_height.cpp.
		struct height_drag_t {
			float m_height;    // what shows, in percent
			bool  m_resizing;  // the edge is held
			bool  m_save;      // the drag ended
			bool  m_reset;     // a double click
		};

		void  refresh_height( );
		float stored_height( const height_drag_t& drag );

		console_sources_t m_sources{ };
		ui_model_t        m_model{ invalid_model };
		setting_id_t      m_height_setting{ invalid_setting };
		bool              m_installed{ };
		bool              m_open{ };
		std::uint32_t     m_frames{ };

		// shared with the window thread and the UI's.
		std::atomic_bool m_have_log{ };
		std::atomic_bool m_toggle{ };          // the shortcut asked to open or close
		std::atomic_bool m_key_held{ };        // the shortcut's key is down
		std::atomic_bool m_swallow_text{ };    // the shortcut's key may still type its character
		std::atomic_bool m_key_to_game{ };     // the shortcut's key goes to the game's bind
		std::atomic_bool m_height_pending{ };  // the frame reads the height even while closed

		// opening it paused the game: closing resumes it.
		bool m_paused{ };

		bool m_over_loading{ };

		// engine key codes (below 128) that toggle the console.
		std::atomic< std::uint64_t > m_keys[ 2 ]{ };

		// the console's own state, changed by the UI's events.
		mutable std::mutex m_mutex;

		// the line, its history and the filter.
		LineEditor  m_input;
		LineEditor  m_filter;
		std::string m_draft;  // the line before history browsing
		History     m_history;
		bool        m_history_dirty{ };
		field_t     m_field{ field_t::input };

		// where the output is scrolled to, and what is selected of it.
		shown_lines_t< row_capacity > m_shown;
		std::uint64_t                 m_anchor{ };
		bool                          m_anchored{ };
		std::vector< std::uint64_t >  m_toggled;  // the messages folded or opened by hand
		fold_t                        m_folds[ row_capacity ]{ };
		bool                          m_output_focus{ };  // Ctrl+A and Ctrl+C act on the output
		drag_t                        m_drag{ drag_t::none };

		// the bottom edge's drag: the height it gives, in percent, the screen's height and dp ratio, and
		// how far below the edge the mouse held it, in pixels.
		float m_live_height{ static_cast< float >( default_height ) };
		bool  m_resizing{ };
		float m_resize_screen{ };
		float m_resize_dp{ };
		float m_resize_grab{ };
		bool  m_height_save{ };   // the drag ended: the setting takes the height
		bool  m_height_reset{ };  // the double click: the setting takes its default

		// the right click's menu.
		bool         m_menu{ };
		std::int32_t m_menu_x{ };
		std::int32_t m_menu_y{ };

		// what goes on the clipboard at the next frame.
		std::string m_clipboard;
		bool        m_put_clipboard{ };

		// Tab: the suggestion it chose, among all of them, and what was typed before.
		std::int32_t m_selected{ -1 };
		std::size_t  m_first_shown{ };  // the first suggestion the list shows while Tab cycles
		std::string  m_cycle_prefix;    // what was typed before Tab
		bool         m_cycling{ };

		// the completions of a command's arguments, its own, the console's or a bind's keys, for the line in
		// m_arguments_for (the frame fills it).
		std::vector< command_entry_t > m_arguments;
		std::string                    m_arguments_for;
		bool                           m_arguments_known{ };

		// what the next frame does: run the lines, and what the buttons asked for.
		std::vector< std::string > m_pending;
		bool                       m_close{ };
		bool                       m_copy{ };
		bool                       m_paste{ };  // the clipboard goes into the field at the next frame
		bool                       m_clear{ };
		std::uint32_t              m_state_revision{ 1 };

		// the frame's own.
		Completions   m_completions;
		bool          m_listening_config{ };
		std::uint32_t m_built_revision{ };
		std::uint64_t m_built_log{ ~0ull };
		bool          m_rows_stale{ true };

		// the settings that set a game variable, in engine_variables' order.
		static constexpr std::size_t engine_setting_count{ 2 };
		setting_id_t                 m_engine_settings[ engine_setting_count ]{ invalid_setting, invalid_setting };

		// what the next frame sends the game: bits of m_engine_settings, and start_lines.
		std::uint32_t m_engine_pending{ };
		bool          m_start_pending{ };
		setting_id_t  m_filter_setting{ invalid_setting };

		// bound values. a field shows as the text before its selection (or its caret), the selection and
		// the rest.
		field_view_t m_input_view{ };
		field_view_t m_filter_view{ };
		std::int32_t m_focus{ };  // field_t
		bool         m_filtering{ };
		bool         m_scrolled{ };

		// the bar's height and whether its edge is held.
		float        m_height{ static_cast< float >( default_height ) };
		std::int32_t m_height_stored{ default_height };  // the setting as last read or set
		bool         m_resizing_shown{ };                // the edge is held: the height follows at once

		bool         m_menu_shown{ };
		std::int32_t m_menu_left{ };
		std::int32_t m_menu_top{ };
		char         m_status[ 96 ]{ };

		// the output's rows, made once, off the stack: each row holds its text four times.
		std::unique_ptr< row_t[] > m_rows{ std::make_unique< row_t[] >( row_capacity ) };
		std::size_t                m_row_count{ };

		// the suggestions.
		suggestion_t m_suggestions[ suggestion_capacity ]{ };
		std::size_t  m_suggestion_count{ };
	};
}
