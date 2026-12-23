#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "map_triggers.h"
#include "hud/share_panel.h"
#include "trigger_editor.h"
#include "ui.h"
#include "ui_bind.h"
#include "world/world_draw.h"
#include "world/world_view.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the trigger editor and the trigger view (task 3.13), both practice only:
// - the editor (row trigger_editor): p2sr_trigger zone, bound on the Controls
//   page, drops a split zone where the player stands, p2sr_trigger
//   edit opens the editor panel (screens/triggers/
//   editor.rml), where zone faces are dragged with the mouse in the world,
//   entity inputs that just fired become splits, and rules are renamed,
//   reordered and set to start, split or stop; Undo and Ctrl+Z take a
//   change back, Stop editing with unsaved changes asks Save / Discard /
//   Cancel, and the panel moves to either side or folds to its title bar,
//   dimming the world labels under it while it shows. The Triggers
//   page's Edit opens it too (Client::open_trigger_editor). Saving writes
//   <user data>/triggers/user/<map>.triggers.json and has the matcher read
//   it at once, so the next attempt uses it. p2sr_trigger does the same
//   from the console. Share (hud/share_panel.h) exports the edited
//   set as a code or a file under a name, and imports one for the loaded
//   map: its zones show in the world at once, and Import saves it as the
//   player's own set, like Save and test. Importing is part of the editor,
//   so it is practice only like making a set by hand, and a set imported
//   is the player's own file afterwards, matched like any other.
// - the view (row trigger_view): the loaded map's zones and their names
//   drawn in the world from the map's load, hit or not, and the map's own
//   triggers its entity rules are tied to (map_triggers.h), read from the
//   server once the level starts; with the "every map trigger" setting,
//   all of the map's triggers.
// Both draw into WorldDraw's triggers layer, whose shapes stay until cleared: the overlay
// is redrawn only when the set, the selection or a switch changes or a map
// loads, and cleared when the level ends, so nothing of a map shows over
// the menu, a loading screen or the next map. It has no per-frame work at
// all (but one flag a frame while a read waits for the server's first frame
// of a level), and while both are off nothing is drawn or listened to but
// map loads, level starts and ends and the setting. All calls on the game
// thread.
namespace p2sr::triggers {
	// the toggle that shows every trigger of the map in the view, not only
	// the ones the splits use.
	inline constexpr const char* every_trigger_setting{ "trigger_view_every_trigger" };

	// how near a drag handle a click must be, in pixels.
	inline constexpr float handle_pick_radius{ 16.0f };

	// how much of the screen's side the editor's panel covers, in dp, with
	// its margin (editor.rml): the world labels there are dimmed. (The
	// inputs' panel beside it is short, so the labels below it stay.)
	inline constexpr float panel_cover{ 504.0f };

	// what Stop editing's prompt was answered, with unsaved changes.
	enum class stop_answer_t : std::uint8_t {
		save,     // save, then stop
		discard,  // stop, dropping them
		cancel,   // keep editing
	};

	// one rule in the panel's list.
	struct editor_rule_row_t {
		std::int32_t m_index;
		bool         m_selected;
		bool         m_zone;
		bool         m_missing;  // an entity rule whose entity isn't in the level now
		char         m_name[ 64 ];
		char         m_kind[ 16 ];
		char         m_action[ 16 ];
	};

	// one input that just fired, in the panel's list.
	struct editor_input_row_t {
		std::int32_t m_index;
		char         m_name[ 120 ];    // target (or class) and input
		char         m_detail[ 120 ];  // class and parameter
	};

	struct tools_sources_t {
		Events*             m_events;
		Ui*                 m_ui;     // the panel; null: the console command only
		const game_state_t* m_state;  // where the player stands and the coop role
		const char*         m_user_data;
		WorldDraw*          m_draw;    // the overlay; null draws nothing
		Config*             m_config;  // the "every map trigger" setting; null: off

		// the command the game binds to an engine key code, so the keys bound
		// to p2sr_trigger edit and zone work in the open panel; null: Escape only.
		const char* ( *m_binding )( void* context, std::int32_t code );

		// the engine's view, for dragging with the mouse; null: no dragging.
		bool ( *m_view )( void* context, view_matrix_t& matrix, float& width, float& height );

		// the current mode, for the practice-only message.
		run_mode_t ( *m_mode )( void* context );

		// the trigger_view row switched from p2sr_trigger view; false when refused.
		bool ( *m_set_view )( void* context, bool on );

		// the matcher reads the map's set again: a saved edit applies to the next attempt.
		void ( *m_reload )( void* context );

		// the server's entities, for the map's own triggers; false with the
		// reason when they can't be read. null: map triggers are never drawn.
		bool ( *m_map_entities )( void* context, map_entities_t& entities, const char*& reason );
		void* m_context;
	};

	// an action as the panel shows it; inherit is the set's default.
	const char* action_label( action_t action, action_t fallback ) noexcept;

	class TriggerTools {
	public:
		static constexpr const char* screen_id  = "trigger_editor";
		static constexpr const char* model_name = "trigger_editor";
		static constexpr const char* document   = "screens/triggers/editor.rml";

		TriggerTools( ) = default;
		~TriggerTools( );
		TriggerTools( const TriggerTools& )            = delete;
		TriggerTools& operator=( const TriggerTools& ) = delete;

		// listens for map loads and registers the panel when there is a Ui.
		// false when the listener or the panel was refused.
		bool install( const tools_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the rows, from the client's apply_enabled_state. turning the
		// editor off stops editing (unsaved changes are dropped).
		void set_editor_enabled( bool enabled );
		void set_view_enabled( bool enabled );

		// opens the editor panel on the loaded map's set, starting an edit
		// when none runs. refuses in run mode with the practice message.
		bool edit( );

		// drops a split zone at the player, starting an edit when none runs.
		bool drop_zone( );

		// adds a split on the player's crouch fly, starting an edit when none runs.
		bool add_crouch_fly( );

		// the selected rule.
		bool rename( const char* name );
		bool set_action( action_t action );
		bool rotate( float degrees );
		bool reorder( std::int32_t by );
		bool remove_selected( );

		// a logged input (0 is the newest) as a new split. false, with the
		// reason in message( ), when inputs can't be seen (a coop guest).
		bool pick_input( std::size_t index );

		// the fired inputs' own panel, beside the editor's.
		void show_inputs( bool open );

		// writes the user's file and reloads it into the matcher.
		bool save( );

		// takes the set back to before the last change (Ctrl+Z, the Undo
		// button). false with nothing to undo or while the Share panel shows.
		bool undo( );

		// stops editing; unsaved changes are dropped.
		void stop( );

		// Stop editing in the panel: stops at once when nothing is unsaved,
		// else asks Save / Discard / Cancel (stop_prompt( )). true when it stopped.
		bool request_stop( );
		void answer_stop( stop_answer_t answer );

		bool stop_prompt( ) const noexcept {
			return m_stop_prompt;
		}

		// the panel on the screen's left instead of its right, and folded to
		// its title bar; both slide or fade, and the world labels under it dim.
		void set_panel_left( bool left );
		void set_collapsed( bool collapsed );

		bool panel_left( ) const noexcept {
			return m_panel_left;
		}

		bool collapsed( ) const noexcept {
			return m_collapsed;
		}

		// the Share panel, on the editor panel.
		share::SharePanel& share_panel( ) noexcept {
			return m_share;
		}

		// the loaded map's set changed on disk (the Triggers page reverted
		// it): the view reads it again.
		void refresh_view( );

		// the panel's mouse in the world. a press picks a handle of the
		// selected zone, else the rule whose label or box is there, the
		// nearest one first; a map trigger no rule is tied to only says what
		// it is, and empty world selects nothing. a move drags the handle.
		void press( float x, float y );
		void drag( float x, float y );
		void release( ) noexcept;

		// where the selected zone's handle (right, left, front, back, top,
		// bottom, centre) is on the screen now, in pixels: p2sr_test_pointer
		// aims there. false when nothing is edited or it is off screen.
		bool handle_on_screen( const char* name, float& x, float& y ) const;

		// the panel, unfolded; edit( ) is the way in for the menus
		// (Client::open_trigger_editor) and the keys.
		bool open( );
		void close( );

		// whether entity inputs can be picked; reason says why not.
		bool inputs_available( const char*& reason ) const noexcept;

		// p2sr_trigger edit|zone [name]|crouchfly|inputs|pick <n>|rename <name>|action
		// start|split|stop|rotate <degrees>|list|save|done|view 0|1|every 0|1|state
		// (every: the "Show every map trigger" setting; state: what the view
		// holds and draws; both for the game tests).
		// arguments counts the command's name, as the console's does.
		void command( int arguments, const char* const* argument, print_fn_t print, void* context );

		const Editor& editor( ) const noexcept {
			return m_editor;
		}

		const InputLog& inputs( ) const noexcept {
			return m_inputs;
		}

		// the selected rule's place or input, or what the map trigger clicked is.
		const char* selected_detail( ) const noexcept {
			return m_zone_text;
		}

		// the rows in the inputs' panel: filled only while it is open.
		std::size_t input_rows( ) const noexcept {
			return m_input_count;
		}

		const char* message( ) const noexcept {
			return m_message;
		}

		// whether the overlay holds shapes of ours.
		bool drawing( ) const noexcept {
			return m_drawn;
		}

		// the map triggers drawn now, and the server's entities they came from.
		const std::vector< map_pick_t >& map_picks( ) const noexcept {
			return m_picks;
		}

		const map_entities_t& map_entities( ) const noexcept {
			return m_entities;
		}

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_setting( void* context, setting_id_t setting );
		static void on_entity_input( void* context, const entity_input_event_t& event );

		// the Share panel's actions (share::panel_actions_t).
		static void share_name( void* context, std::string& name );
		static bool share_export( void* context, const std::string& name, std::string& payload, std::string& error );
		static bool share_preview( void* context, const std::string& payload, std::string& name, std::string& summary,
		                           std::string& error );
		static bool share_keep( void* context, const std::string& name, std::string& error );
		static void share_drop( void* context );

		// trigger_tools.cpp
		bool begin( );
		bool allowed( );
		void load_view( );
		void load_entities( );
		void forget_entities( );
		void stop_waiting( );
		void redraw( );
		void select_at( const view_matrix_t& view, float width, float height, float x, float y );

		// tells which rule was just added, and draws and lists it.
		void show_added( const char* where );

		// trigger_panel.cpp
		bool bind_panel( );
		void bind_events( model_binder_t& bind );
		void key( std::int32_t key, bool control );
		void publish( );
		void publish_inputs( );
		void publish_selection( );
		void say( const char* text );

		// the message from the last action goes: a new selection or an
		// import makes it stale.
		void quiet( );

		// the world labels under the panel dim while it shows unfolded.
		void update_shade( );

		// trigger_command.cpp
		bool run_command( const char* verb, const char* value, bool& done );
		void print_state( print_fn_t print, void* context ) const;
		void print_inputs( print_fn_t print, void* context ) const;
		void print_rules( print_fn_t print, void* context ) const;

		tools_sources_t  m_sources{ };
		bool             m_installed{ };
		std::atomic_bool m_editor_enabled{ };
		std::atomic_bool m_view_enabled{ };
		char             m_map[ max_map_name ]{ };  // the map loaded last

		Editor        m_editor;
		InputLog      m_inputs;
		bool          m_logging{ };  // the entity_input listener is in, while editing
		trigger_set_t m_view_set;    // the loaded map's set, while the view is on
		bool          m_view_loaded{ };
		bool          m_drawn{ };  // our shapes are in the overlay
		handle_t      m_drag{ handle_t::count };

		// the Share panel, and the set edited before an import's preview.
		share::SharePanel m_share;
		trigger_set_t     m_before;
		bool              m_before_dirty{ };

		// the map's own triggers: the server's entities, read once the level
		// starts while the view or the editor is on, and what is drawn of them.
		map_entities_t            m_entities;
		bool                      m_entities_read{ };
		const char*               m_entities_reason{ "" };  // why they couldn't be read
		bool                      m_level_running{ };       // between level_start and level_end
		bool                      m_waiting{ };             // the frame listener is in until the server runs the level
		std::vector< map_pick_t > m_picks;
		std::int32_t m_clicked{ -1 };  // the entity of the map trigger clicked last, when no rule is tied to it
		setting_id_t m_every_setting{ invalid_setting };
		bool         m_every{ };
		bool         m_listening{ };  // the setting listener is in

		// the panel's data model; the rows are made at install and never
		// resized, so the UI's pointers to them stay valid.
		ui_model_t                        m_model{ invalid_model };
		std::vector< editor_rule_row_t >  m_rule_rows;
		std::size_t                       m_rule_count{ };
		std::vector< editor_input_row_t > m_input_rows;
		std::size_t                       m_input_count{ };
		std::int32_t                      m_input_total{ };  // how many are logged, on the Inputs button
		bool         m_inputs_open{ };  // the inputs' panel, for the session; its rows are filled only then
		char         m_title[ 160 ]{ };
		char         m_origin[ 96 ]{ };
		char         m_message[ 256 ]{ };
		char         m_inputs_reason[ 160 ]{ };
		char         m_selected_name[ 64 ]{ };
		char         m_selected_kind[ 32 ]{ };
		char         m_zone_text[ 128 ]{ };   // an input rule's input, or the map trigger clicked
		char         m_zone_centre[ 48 ]{ };  // the selected zone's readout, each part labelled in the panel
		char         m_zone_size[ 48 ]{ };
		char         m_zone_turn[ 16 ]{ };
		std::int32_t m_selected_action{ };
		bool         m_dirty{ };
		bool         m_has_selection{ };
		bool         m_selected_zone{ };
		bool         m_can_pick{ };
		bool         m_can_undo{ };
		bool         m_stop_prompt{ };
		bool         m_panel_left{ };
		bool         m_collapsed{ };
		bool         m_open{ };  // the panel shows
	};
}
