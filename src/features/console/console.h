#pragma once

#include "config.h"
#include "console_capture.h"
#include "console_logic.h"
#include "events.h"
#include "ui.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// the client's console (#276): its own screen in place of the game's console
// panel, which never shows (frontend/console_takeover.h). It shows the
// game's console output live from the engine's capture (engine/
// console_capture.h), with the engine's colours, a filter and copy, and runs
// what is typed through the engine's command buffer, exactly as the stock
// console does. The input line keeps a history (saved in the user data
// folder) and completes command and variable names with each variable's
// value and help; Ctrl+V, Shift+Insert or a right click pastes into it.
// The console key (whatever toggleconsole or showconsole is
// bound to, ` by default) and the console's own key setting open and close
// it, over the menus and in a map alike; the game keeps running behind it.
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
		Config* m_config;  // the console key setting; null: no own key

		// the captured output; null while there's none (the console doesn't open then).
		ConsoleLog* ( *m_log )( void* context );
		// every command and variable, for completion.
		bool ( *m_commands )( void* context, console_command_visit_fn_t visit, void* visit_context );
		// a variable's value; null for a command.
		const char* ( *m_value )( void* context, const char* name );
		// what an engine key code is bound to; null for nothing.
		const char* ( *m_binding )( void* context, std::int32_t code );
		// runs one line, as typed into the console.
		void ( *m_run )( void* context, const char* line );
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

	class Console {
	public:
		static constexpr const char* screen_id   = "console";
		static constexpr const char* model_name  = "console";
		static constexpr const char* document    = "screens/console/console.rml";
		static constexpr const char* key_setting = "console_key";

		// rows bound: more than the screen shows at once, so it is always full.
		static constexpr std::size_t row_capacity{ 64 };
		static constexpr std::size_t suggestion_capacity{ 8 };
		// lines Page Up and Page Down move, and what still shows scrolled to the top.
		static constexpr std::size_t page_lines{ 20 };
		// how many frames apart the console key's binds are looked up again.
		static constexpr std::uint32_t binding_interval_frames{ 300 };
		// the most lines Copy puts on the clipboard.
		static constexpr std::size_t copy_limit{ 2000 };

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
		bool showing( ) const noexcept {
			return m_open;
		}

		// UiBackend's shortcut listener: the console key and the console's
		// own key toggle it from anywhere. true keeps the key from the game
		// and from the screen under it.
		static bool on_shortcut( void* context, std::int32_t ui_key, bool down );

		// the screen's input, also for the sandbox and p2sr_console. key is
		// RmlUi's key identifier; text is UTF-8 typed text.
		void key( std::int32_t key, bool control, bool shift );
		void text( const char* text );
		void scroll( float lines );
		void set_input( const char* text );
		void set_filter( const char* text );
		// runs what the input line holds, as Enter does.
		void submit( );

		// what the frame last bound, for tests and p2sr_console.
		std::size_t row_count( ) const noexcept {
			return m_row_count;
		}
		const row_t* rows( ) const noexcept {
			return m_rows;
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

		static void on_frame( void* context, const frame_event_t& event );

		LineEditor& editor( ) noexcept {
			return m_field == field_t::filter ? m_filter : m_input;
		}

		// takes m_mutex.
		void insert( const char* text );

		// under m_mutex.
		void input_changed( );
		void cycle( bool back );
		void browse( bool older );
		void scroll_by( std::ptrdiff_t lines );

		// the frame's parts, game thread.
		void refresh_keys( );
		void refresh_commands( );
		void build_suggestions( );
		void build_rows( ConsoleLog& log );
		void copy_lines( ConsoleLog& log );
		void paste( );
		void load_history( );
		void save_history( );
		void publish( );

		bool console_key( std::int32_t code ) const noexcept;

		console_sources_t m_sources{ };
		ui_model_t        m_model{ invalid_model };
		setting_id_t      m_key_setting{ invalid_setting };
		bool              m_installed{ };
		bool              m_open{ };
		std::uint32_t     m_frames{ };

		std::atomic_bool m_enabled{ true };
		std::atomic_bool m_have_log{ };
		std::atomic_bool m_toggle{ };        // the shortcut asked to open or close
		std::atomic_bool m_key_held{ };      // the shortcut's key is down
		std::atomic_bool m_swallow_text{ };  // the shortcut's key may still type its character
		// engine key codes (below 128) that toggle the console.
		std::atomic< std::uint64_t > m_keys[ 2 ]{ };

		// the console's own state, changed by the UI's events.
		std::mutex                 m_mutex;
		LineEditor                 m_input;
		LineEditor                 m_filter;
		std::string                m_draft;  // the line before history browsing
		History                    m_history;
		bool                       m_history_dirty{ };
		field_t                    m_field{ field_t::input };
		std::size_t                m_scroll{ };
		std::uint64_t              m_anchor{ };
		bool                       m_anchored{ };
		std::int32_t               m_selected{ -1 };  // the suggestion Tab chose
		std::string                m_cycle_prefix;    // what was typed before Tab
		bool                       m_cycling{ };
		std::vector< std::string > m_pending;  // lines to run at the next frame
		bool                       m_close{ };
		bool                       m_copy{ };
		bool                       m_paste{ };  // the clipboard goes into the field at the next frame
		bool                       m_clear{ };
		std::uint32_t              m_state_revision{ 1 };

		// the frame's own.
		Completions   m_completions;
		std::uint32_t m_built_revision{ };
		std::uint64_t m_built_log{ ~0ull };
		bool          m_rows_stale{ true };

		// bound values.
		char         m_input_before[ LineEditor::capacity ]{ };
		char         m_input_after[ LineEditor::capacity ]{ };
		char         m_filter_before[ LineEditor::capacity ]{ };
		char         m_filter_after[ LineEditor::capacity ]{ };
		std::int32_t m_focus{ };  // field_t
		bool         m_filtering{ };
		bool         m_scrolled{ };
		char         m_status[ 96 ]{ };
		row_t        m_rows[ row_capacity ]{ };
		std::size_t  m_row_count{ };
		suggestion_t m_suggestions[ suggestion_capacity ]{ };
		std::size_t  m_suggestion_count{ };
	};
}
