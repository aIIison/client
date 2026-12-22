#pragma once

#include "attempts/attempts.h"
#include "config.h"
#include "events.h"
#include "game_state.h"
#include "hud_connection.h"
#include "hud_layout.h"
#include "hud_layouts_file.h"
#include "hud_movement.h"
#include "hud_options.h"
#include "hud_performance.h"
#include "hud_readouts.h"
#include "run_mode/run_mode.h"
#include "screen_fade.h"
#include "split_pills.h"
#include "store.h"
#include "timer/timer.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the in-run HUD (docs/mockups/hud.png): a registry of HUD elements whose
// visibility, position and options (#500) live in hud_layouts.json, one layout
// per mode picked automatically (#336), and the client's own
// elements (timer with splits, speed, inputs, attempt, status chips, the
// position, angles and velocity readouts, the performance overlay, the
// practice layout's jump stats and strafe sync, and the coop connection) fed
// from the game state, the frame times, the timer, the session's attempt
// stats and the engine's net channel.
// Everything on the game thread; the frame path allocates nothing and
// pushes only values that changed.
namespace p2sr::coop {
	class Link;
}

namespace p2sr::hud {
	// how far the client's elements sit in from the screen's edges: 2.5% of
	// the width and 40 of 900 pixels (safe_margin_share), each anchored to
	// the corner or edge it sits at. A feature's own element in a corner uses
	// them too, so it lines up with the built-in ones.
	inline constexpr float margin_x{ 0.025f };
	inline constexpr float margin_y{ 0.044f };

	// shows an element's own options: its values in the layout shown (the
	// common ones first, hud_options.h, which the registry applies through
	// the UI). the id is the element's.
	using options_fn_t = void ( * )( void* context, const char* id, const option_values_t& values );

	// one element: an RML document drawn over gameplay. Its values come from
	// whatever data models it binds (the client's "hud" model, or a mod's own).
	struct hud_element_t {
		std::string m_id;        // snake_case; its key in each layout of hud_layouts.json (HudRegistry)
		std::string m_document;  // RML path, relative to the UI folder or absolute
		std::string m_label;     // shown in the HUD editor
		float       m_x{ };      // default offset from the anchor, fractions of the screen
		float       m_y{ };
		bool        m_visible{ true };

		// the default anchor: the screen point the element stays attached to
		// as it grows or shrinks. an element at the right edge grows to the
		// left only when it is anchored there. top left (m_x and m_y its
		// top-left corner) for a mod's element, as the mod API places them.
		anchor_t m_anchor{ anchor_t::top_left };

		// the layouts it is wrong for (layout_bit): hidden there by default,
		// and when a single layout is moved into the layouts. none for a mod's.
		std::uint32_t m_hidden_in{ };

		// its own options (valid_options), listed under the common ones in
		// the editor's options panel; none for a mod's.
		const option_t* m_options{ };
		std::size_t     m_option_count{ };

		// called whenever its values in the layout shown changed, and once
		// when it is added; null for an element without options of its own
		// (a mod's). the common ones (size, opacity, background) need no
		// help from it: the registry applies them to every element through
		// Ui::set_hud_element_style (#512).
		options_fn_t m_apply{ };
		void*        m_apply_context{ };

		// who adds it, the group the editor's picker lists it under (#585):
		// empty for the client's own, else the mod's name.
		std::string m_source{ };

		// shown only in the practice layout, so never in Run mode (#615): the
		// other layouts read it as hidden and refuse to show it, and the
		// editor's picker lists it only while the practice layout is edited.
		bool m_practice_only{ };
	};

	// an element's default place: its default anchor and offset.
	inline layout_t default_layout( const hud_element_t& element ) noexcept {
		return { element.m_anchor, element.m_x, element.m_y };
	}

	// an element's default in one layout.
	inline placement_t default_placement( const hud_element_t& element, layout_id_t layout ) noexcept {
		return { default_layout( element ), element.m_visible && ( element.m_hidden_in & layout_bit( layout ) ) == 0 };
	}

	// elements with a placement in each layout (#336), kept in
	// <user data>/hud_layouts.json (hud_layouts_file.h) with each layout's
	// name, and applied when the selected layout or a placement changes.
	// The file is read at install and written by save_file( ), which the
	// editor's Done and Cancel call. Mods add elements the same way as the
	// client does (an RML document and bound values). Nothing here runs per
	// frame but tick( ), and that only during a switch or while the lift moves.
	class HudRegistry {
	public:
		HudRegistry( ) = default;
		~HudRegistry( );
		HudRegistry( const HudRegistry& )            = delete;
		HudRegistry& operator=( const HudRegistry& ) = delete;

		// reads the layouts from folder's hud_layouts.json; folder may be
		// null or empty: the layouts are kept here and never written. Without
		// the file the config's older values move in once (migrating( )):
		// hud.<layout>.<id> and hud_name.<layout> (#1330), and from before
		// those the single layout's hud_<id>_visible, _anchor, _x and _y
		// (#336). config may be null: nothing moves.
		void install( Ui& ui, Config* config, const char* folder = nullptr );

		// writes what changed first.
		void remove( );

		// false for a bad id, an id already taken, or a document the UI refused.
		// while migrating( ), the element's values from the config move in:
		// each layout's hud.<layout>.<id>, else the single layout's if they
		// hold anything but its default or old_default (an older default
		// place, not the player's), except that it stays hidden in a layout
		// it is wrong for. the file is written then, unless writes are held.
		bool add( const hud_element_t& element, const layout_t* old_default = nullptr );
		bool remove_element( const char* id );

		// the selected layout's placements, for one element or all.
		void apply( );

		std::size_t count( ) const noexcept {
			return m_elements.size( );
		}

		// the layout shown, which the index functions below read and edit.
		layout_id_t selected( ) const noexcept {
			return m_layout;
		}

		// shows another layout. with fade, the elements that go or move fade
		// out, and screen_fade_seconds later (tick( )) every element takes
		// its new place, the ones that come or moved fading in; without, all
		// at once (a hidden HUD).
		void select( layout_id_t layout, double now, bool fade );

		// a switch is waiting for its second half.
		bool switching( ) const noexcept {
			return m_switching;
		}

		// the lift (set_lifted) is on its way.
		bool lifting( ) const noexcept {
			return m_lifting;
		}

		// while switching( ): ends the switch once its time came. while
		// lifting( ): the elements at the bottom edge move one step on.
		void tick( double now );

		// the HUD layout editor's view of the selected layout, by index in
		// the order elements were added (mods' elements included). an index
		// past count( ) reads the defaults and changes nothing.
		const hud_element_t* element( std::size_t index ) const noexcept;
		layout_t             layout( std::size_t index ) const noexcept;
		bool                 visible( std::size_t index ) const noexcept;

		// drawn now: visible, and neither held hidden (hold) nor away.
		bool drawn( std::size_t index ) const noexcept;

		// saved in the element's setting for the selected layout (kept here
		// without a config) and shown. false for a bad index or an offset
		// the settings refuse.
		bool set_layout( std::size_t index, const layout_t& layout );
		bool set_visible( std::size_t index, bool visible );

		// any layout's placement, for the editor's Cancel.
		placement_t placement( std::size_t index, layout_id_t layout ) const noexcept;
		bool        set_placement( std::size_t index, layout_id_t layout, const placement_t& placement );

		// the element's options (#500): its table, and its values in the
		// selected layout or any. an index past count( ) has no options.
		option_table_t  options( std::size_t index ) const noexcept;
		option_values_t values( std::size_t index ) const noexcept;
		option_values_t values( std::size_t index, layout_id_t layout ) const noexcept;

		// what the UI's style and the element's m_apply were last handed: the
		// values shown, the defaults for a bad index.
		option_values_t applied( std::size_t index ) const noexcept;

		// one option in the selected layout, saved like a placement and
		// shown; or every value in any layout, for the editor's Cancel.
		// false for a bad index or a value the option doesn't take.
		bool set_value( std::size_t index, std::size_t option, std::int32_t value );
		bool set_values( std::size_t index, layout_id_t layout, const option_values_t& values );

		// the element's place, visibility and options in the selected layout,
		// or in any, back to that layout's defaults.
		void reset( std::size_t index );
		void reset( std::size_t index, layout_id_t layout );

		// shown without saving, while the editor drags an element; apply( )
		// puts the saved state back.
		void show( std::size_t index, const layout_t& layout, bool visible );

		// every element faded out, whatever the layout says, and back in (a
		// demo's hidden UI, #717).
		void set_away( bool away );

		bool away( ) const noexcept {
			return m_away;
		}

		// the elements at the bottom edge move up, clear of the demo
		// playback bar while it shows, or back in their places once it is
		// hidden (#948). the move starts at the next tick( ) and tweens over
		// screen_fade_seconds, eased out, from wherever they are.
		void set_lifted( bool lifted );

		bool lifted( ) const noexcept {
			return m_lifted;
		}

		// how far up they are now: 0 in their places, 1 clear of the bar.
		float lift( ) const noexcept {
			return m_lift_share;
		}

		// an element kept hidden whatever the layout says, while its owner
		// has nothing to show (the fullgame timer while it is off).
		void hold( const char* id, bool held );

		// a layout's name, the one it is shared under (#616); "" for none.
		const std::string& name( layout_id_t layout ) const noexcept;
		void               set_name( layout_id_t layout, const std::string& name );

		// writes hud_layouts.json when something changed since the last write
		// or the file is missing; false when the write failed. the config's
		// old values that moved in go back to their defaults once written.
		bool save_file( );

		// the config's older values move in during this run (install).
		bool migrating( ) const noexcept {
			return m_migrating;
		}

		// while held, add( ) leaves the write to save_file( ) (the HUD's
		// install, which adds its elements at once); release writes.
		void hold_writes( bool held );

		// an old setting whose value moved in, reset once the file is written.
		void moved( setting_id_t setting );

	private:
		struct entry_t {
			hud_element_t m_element;

			// each layout's placement and options.
			placement_t     m_places[ layout_count ]{ };
			option_values_t m_values[ layout_count ]{ };
			bool            m_held{ };

			// what the UI's style and m_apply were last handed, so only a
			// change reaches them.
			option_values_t m_applied{ };
			bool            m_styled{ };
		};

		option_table_t table( const entry_t& entry ) const noexcept {
			return { entry.m_element.m_options, entry.m_element.m_option_count };
		}

		void        apply( entry_t& entry );
		void        step_lift( double now );
		void        style( entry_t& entry );
		bool        shown( const entry_t& entry, layout_id_t layout ) const noexcept;
		static bool allowed( const entry_t& entry, layout_id_t layout ) noexcept;
		bool        migrate( entry_t& entry, const layout_t* old_default );
		bool        migrate_single( entry_t& entry, const layout_t* old_default );
		void        migrate_names( );
		bool        save( entry_t& entry, layout_id_t layout, const placement_t& placement, const option_values_t& values );
		void        store( const entry_t& entry );

		Ui*     m_ui{ };
		Config* m_config{ };

		// the file's folder ("" for none), what it holds for elements not
		// added (a mod's not loaded), each layout's name, and the config's
		// old values to reset once written.
		std::string                 m_folder;
		stored_layouts_t            m_stored{ };
		std::string                 m_names[ layout_count ];
		std::vector< setting_id_t > m_moved;
		bool                        m_dirty{ };
		bool                        m_file{ };
		bool                        m_migrating{ };
		bool                        m_holding{ };

		layout_id_t            m_layout{ layout_id_t::challenge_mode };
		bool                   m_switching{ };
		bool                   m_away{ };
		bool                   m_lifted{ };
		bool                   m_lifting{ };
		bool                   m_lift_started{ };
		screen_fade_t          m_lift{ };
		float                  m_lift_share{ };
		double                 m_switch_at{ };
		std::vector< entry_t > m_elements;
	};

	// one row of the timer's split list. Its delta is only ever a delta
	// (#1127): the time this attempt reached the split (in coop the later
	// of the two players, when both have) minus the comparison's time for
	// it. A split not reached yet has none; its time column shows the
	// comparison's time as the target instead.
	struct split_row_t {
		char m_name[ 64 ];
		char m_time[ 16 ];   // this attempt's time at the split; not reached, the comparison's (m_target) or "—"
		char m_delta[ 16 ];  // reached: against the comparison (Timer::compare_splits), "—" without one; else ""
		bool m_target;       // m_time is the comparison's time, for a split not reached yet
		bool m_current;      // the next split to reach
		bool m_ahead;        // reached faster than the comparison
		bool m_behind;       // reached slower than the comparison
		bool m_gold;         // this attempt's segment beat the gold

		// the coop partner's delta at a reached split against their own PB
		// (coop::Link::partner_delta), shown under this player's; m_partner
		// is false without a linked partner or their PB time there.
		char m_partner_delta[ 16 ];
		bool m_partner;
		bool m_partner_ahead;
		bool m_partner_behind;

		// lights the row up for a moment after its segment set a gold
		// (gold_flash_seconds, #613). comparing against the golds is the
		// Best segments comparison; the row has no time save (#1211).
		bool m_flash;

		// a coop checkpoint's players (#723, #1101): each one's pill against
		// the same player in the comparison; neither shown for a split of
		// no player's.
		pill_view_t m_blue{ };
		pill_view_t m_orange{ };
	};

	// whether a split row shows (#1127): one the comparison never reached
	// (it has no time there, for either player) is hidden unless this
	// attempt reached it, by either player. a comparison without splits (a
	// WR known by its final time only) hides none, so the whole set shows.
	constexpr bool split_row_shown( bool reached, bool compared, bool comparison_has_splits ) noexcept {
		return reached || compared || !comparison_has_splits;
	}

	// how long a split that just set a gold keeps its highlight: the
	// gold-flash animation's length (components.rcss), after which the
	// class goes so the next gold plays it again.
	inline constexpr double gold_flash_seconds{ 1.2 };

	// the speed the element shows: horizontal and vertical in units per
	// second, rounded, and the meter's fill in percent of full (the speed
	// element's "Meter full at", meter_speed by default).
	inline constexpr float meter_speed{ 500.0f };
	void                   speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical, std::int32_t& fill, float full = meter_speed ) noexcept;
	std::int32_t           meter_fill( double speed, float full ) noexcept;

	// a time or delta as the timer formats it ("1:02.37", "-0.04") cut to
	// decimals places ("1:02.3", "-0.0"); text without a '.' stays as it is.
	void trim_decimals( char* text, std::size_t decimals ) noexcept;

	// the first of shown rows out of count, so the focus row (the next split
	// to reach; count once all are reached) and the one after it stay in
	// view; 0 when every row fits.
	std::size_t split_window( std::size_t count, std::size_t focus, std::size_t shown ) noexcept;

	// one row of the attempt element's resets: a segment, named by the split
	// it heads for, and the session's resets in it.
	struct reset_row_t {
		char         m_name[ max_store_split_name ];
		std::int32_t m_count;
	};

	// the segments the session reset in, in route order, named after the
	// chamber's PB splits: "End" for the one after the last split, "Segment
	// n" past that or without PB splits. none for a chamber without splits
	// whose resets all came before any split: the total says it all.
	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count, reset_row_t* rows, std::size_t capacity ) noexcept;

	// the session's finished attempts: "7 / 12 · 58%"; "—" without attempts.
	std::size_t format_finished( const attempts::attempt_counts_t& counts, char* buffer, std::size_t size ) noexcept;

	// how long the inputs element keeps a press lit at least, by default:
	// a press in one user command (a scroll-wheel jump) lasts one tick,
	// about 15 ms, too short to see.
	inline constexpr std::int32_t default_input_hold_ms{ 100 };

	// one key of the inputs element. a key is lit while the game's commands
	// hold it and until hold seconds after a press began, so every press
	// shows for at least that long and a longer one exactly as long as it
	// is held. hold 0 shows the commands as they are.
	struct key_hold_t {
		bool   m_seen;   // the commands held the key at the last update
		double m_until;  // the press started at the last rising edge stays lit until this time
	};
	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept;

	// the connection to the coop partner (EngineBridge::coop_connection, #612).
	using connection_fn_t = coop_connection_t ( * )( void* context );

	// the frames' latencies (#1207), from the one source behind p2sr_trace
	// and p2sr_latency_timings: delay and render say which the performance
	// overlay shows (the input delay or its graph, the render time); the
	// source times only those, and stops when both are false. it writes the
	// readings since the last call, max at most.
	using latency_fn_t = std::size_t ( * )( void* context, bool delay, bool render, latency_reading_t* out, std::size_t max );
	inline constexpr std::size_t max_latency_readings{ 96 };

	struct hud_sources_t {
		Ui*                           m_ui;
		Config*                       m_config;    // may be null: no older values move into the layouts
		Events*                       m_events;    // may be null: call update( ) yourself
		Store*                        m_store;     // may be null: no attempt number
		timer::Timer*                 m_timer;     // may be null: the timer element shows nothing
		const attempts::SessionStats* m_attempts;  // may be null: no session numbers
		const coop::Link*             m_link;      // may be null: no coop partner's deltas
		// the loaded map's split triggers, listed from the map's load; null or
		// without a set, the splits panel lists the comparison's splits and this attempt's.
		const triggers::Matcher* m_triggers;
		// may be null: the coop connection element stays hidden.
		connection_fn_t m_connection;
		void*           m_connection_context;
		// the recording player at this moment while a demo plays (#717);
		// m_known false, or null here, and the HUD shows no values of theirs.
		player_state_t ( *m_demo_player )( void* context ){ };
		void* m_demo_player_context{ };
		// may be null: the performance overlay's latencies stay unknown.
		latency_fn_t m_latency{ };
		void*        m_latency_context{ };
		// the view offset (the eye less the origin) of the player whose
		// values the HUD shows (EngineBridge::player_view_offset, #1405), read
		// only while the position element shows and points at the eye. false
		// or null: the eye isn't known, and the element shows no values.
		bool ( *m_view_offset )( void* context, vector_t& offset ){ };
		void* m_view_offset_context{ };
		// the user data folder, where hud_layouts.json is; null: the layouts
		// are never written.
		const char* m_user_data{ };
	};

	class Hud {
	public:
		static constexpr const char* model_name{ "hud" };
		static constexpr std::size_t max_splits{ 16 };

		Hud( ) = default;
		~Hud( );
		Hud( const Hud& )            = delete;
		Hud& operator=( const Hud& ) = delete;

		// registers the client's elements and the "hud" data model, and
		// listens to the frame, level and mode events.
		bool install( const hud_sources_t& sources );
		void remove( );

		// off: the HUD layer stays hidden and nothing is pushed.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// once per frame, from the frame event: pushes what changed.
		// frame_time, in seconds, runs the inputs element's hold.
		void update( const game_state_t& state, float frame_time );

		// the status chip: the run badge's text and level (run_mode.h). the
		// chip takes the level's class (run_mode::level_class), as every
		// screen's badge does, so it shows the badge's colours. the client
		// hands it over only when it changed, and an unchanged one pushes
		// nothing. while a demo plays the chip says "Demo" instead (#875), in
		// practice's colours: the badge is about the game being played.
		void set_badge( const char* text, run_mode::badge_level_t level );

		// the HUD layout editor: the HUD shows over whatever is on screen, with
		// sample splits, resets and chamber name where it has none, so every
		// element has its usual size; the frame path pushes nothing until it
		// ends, and then everything is shown afresh.
		void set_preview( bool preview );

		bool preview( ) const noexcept {
			return m_preview;
		}

		HudRegistry& registry( ) noexcept {
			return m_registry;
		}

		// the layout the mode uses (choose_layout), picked again on a mode
		// change and when the map's challenge mode flag changes. the HUD
		// shows it, except while the editor shows another.
		layout_id_t layout( ) const noexcept {
			return m_layout;
		}

		// seconds of frames since install, the time layout switches fade by.
		double clock( ) const noexcept {
			return m_clock;
		}

		// what the HUD currently shows, for tests and tools.
		const char* time_text( ) const noexcept {
			return m_time;
		}

		const char* delta_text( ) const noexcept {
			return m_delta;
		}

		// the coop partner's pace under this player's; "" without one.
		const char* partner_delta_text( ) const noexcept {
			return m_partner ? m_partner_delta : "";
		}

		// the splits panel's label: what is compared and its final time,
		// "vs PB 17.02", "vs AngerySnek (WR) 16.31", "vs Rex (#2) 16.33".
		const char* comparison_text( ) const noexcept {
			return m_comparison;
		}

		// the chamber's sum of best with this attempt's golds (#613,
		// Timer::chamber_sum_of_best); "—" without a gold for every split.
		const char* sum_of_best_text( ) const noexcept {
			return m_sum_of_best;
		}

		std::int32_t speed( ) const noexcept {
			return m_speed;
		}

		// the inputs element's keys: forward, left, back, right, jump, duck,
		// primary, secondary.
		static constexpr std::size_t key_count{ 8 };
		static constexpr std::size_t key_jump{ 4 };

		bool key( std::size_t index ) const noexcept {
			return index < key_count && m_keys[ index ];
		}

		std::size_t split_count( ) const noexcept {
			return m_split_count;
		}

		const split_row_t* splits( ) const noexcept {
			return m_splits.data( );
		}

		// the splits panel in a line, for tests and p2sr_hud_splits: each
		// row's name, then " x" when reached or " -" when not, and "*" on the
		// next to reach: "Entry x, Button -*, Exit -". "" without rows.
		void format_splits( char* line, std::size_t size ) const noexcept;

		const char* status_text( ) const noexcept {
			return m_status;
		}

		// the chip's level class, as the badge's: "legal", "unverified",
		// "not-legal" or "practice".
		const char* status_level( ) const noexcept {
			return m_status_level;
		}

		bool visible( ) const noexcept {
			return m_visible;
		}

		const char* session_best_text( ) const noexcept {
			return m_session_best;
		}

		const char* finished_text( ) const noexcept {
			return m_finished;
		}

		std::int32_t resets( ) const noexcept {
			return m_resets;
		}

		std::size_t reset_row_count( ) const noexcept {
			return m_reset_row_count;
		}

		const reset_row_t* reset_rows( ) const noexcept {
			return m_reset_rows.data( );
		}

		// values pushed to the UI so far, to check that unchanged values cost nothing.
		std::uint64_t pushes( ) const noexcept {
			return m_pushes;
		}

		// one of the client's elements' options as its document shows its
		// own (a list of this one row, <id>_view, read as view.<option id>);
		// null for another id.
		const option_values_t* view( const char* id ) const noexcept;

		// the client's elements, in the order they are added: the readouts
		// (position, angles, velocity), the performance overlay, the
		// practice-only movement stats (jump stats, strafe sync), then the
		// coop connection, last.
		static constexpr std::size_t element_count{ 12 };

		// the coop connection element's id: held hidden outside coop.
		static constexpr const char* connection_id{ "coop_connection" };
		static constexpr std::size_t readout_count{ 3 };

		// a readout's axis as shown: x, y, z or pitch, yaw, roll of the
		// position (0), angles (1) or velocity (2). formatted only while its
		// element and the axis show, and only when it reads differently at
		// the element's decimal places; "" before it first showed.
		const char* readout_text( std::size_t readout, std::size_t axis ) const noexcept {
			return readout < readout_count && axis < readout_axes ? m_readouts[ readout ][ axis ].m_text : "";
		}

		// the performance overlay's numbers and graphs as shown.
		const Performance& performance( ) const noexcept {
			return m_performance;
		}

		// the jump stats element's values as shown (#615): the last jump's
		// speed gain, takeoff speed, distance and height; "" before they
		// first showed.
		const char* jump_text( std::size_t value ) const noexcept {
			return value < jump_value_count ? m_movement.m_jump[ value ].m_text : "";
		}

		// the strafe sync element's percentage as shown.
		const char* sync_text( ) const noexcept {
			return m_movement.m_sync.m_text;
		}

		// the coop connection element as shown (#612).
		const connection_view_t& connection( ) const noexcept {
			return m_connection.view( );
		}

	private:
		void push( const char* name );
		void update_timer( );
		void update_splits( );

		// the timer's texts and split rows as shown, from the full ones, with
		// its decimal places (decimals( )) and splits shown: show_splits the
		// rows, show_timer everything after an option changed.
		std::size_t decimals( ) const noexcept;
		void        trim_into( char* shown, std::size_t size, const char* full ) const noexcept;
		void        show_splits( );
		void        show_timer( );

		// a readout's axes from the last game state: the shown axes that read
		// differently, or every axis with force (the editor's preview, where
		// the picker can turn any element on).
		void show_readout( std::size_t readout, bool force );
		// the view offset again, for a position element pointing at the eye (#1405).
		void read_eye( );

		// the performance overlay: one frame while it shows (every part in
		// the editor's preview), and the values Performance says changed.
		void update_performance( float frame_time );
		void push_performance( std::uint32_t changed );

		// the overlay stops: its frames start afresh when it shows again,
		// and no latency is timed. measure_latency: the latencies shown
		// (delay, render) are timed, and their readings go to the overlay.
		void stop_performance( );
		void measure_latency( bool delay, bool render );

		// the values' widths (#1206): the next narrowing due, and the
		// narrowings due by now.
		void note_widths( );
		void settle_widths( );

		// the movement stats: the jumps followed from the player's ticks
		// while either element shows in Practice, pushed when they read
		// differently.
		void update_movement( const player_state_t& player, std::int32_t tick );

		// the movement stats' values from the tracker (show_movement), with
		// force all of them; with sample, a sample jump where none was made
		// (the editor's preview).
		void push_movement( bool force, bool sample );

		// the coop connection: held hidden outside coop (one compare a frame
		// there), read every connection_sample_seconds while it shows.
		void update_connection( const game_state_t& state );
		void show_status( );

		// an element's options from the registry: pushes the bound values
		// that changed, and works out again what they change.
		static void on_options( void* context, const char* id, const option_values_t& values );

		// the attempt element: the attempt number from the store and this
		// session's numbers in the current mode. on level start, a mode
		// switch, and the first frame after the session stats counted an attempt.
		void refresh_attempts( );
		void move_inputs_hold( Config& config );

		// the mode's layout, shown at once while the HUD is hidden and faded
		// in while it shows; while the editor is open it only remembers it.
		void pick_layout( );

		// the challenge mode timer and the attempts, held hidden in practice
		// out of challenge mode; the editor's preview shows them.
		void hold_chamber( );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );

		// set_enabled( ): read by update( ).
		std::atomic_bool m_enabled{ true };

		hud_sources_t m_sources{ };
		HudRegistry   m_registry;
		layout_id_t   m_layout{ layout_id_t::fullgame };
		ui_model_t    m_model{ invalid_model };
		bool          m_visible{ };
		bool          m_first{ true };
		bool          m_preview{ };
		bool          m_preview_chamber{ };  // the chamber name is the preview's sample
		std::uint64_t m_pushes{ };

		// the client's elements' options, and the names their values are bound by.
		std::array< option_values_t, element_count > m_views{ };
		std::array< std::string, element_count >     m_view_names{ };  // <id>_view, a list of one row
		std::size_t                                  m_view_rows{ 1 };

		// timer: the texts as the timer formats them (_full), and as shown.
		char          m_chamber[ 64 ]{ };
		bool          m_challenge_mode{ };
		char          m_time_full[ 16 ]{ "0.00" };
		char          m_time[ 16 ]{ "0.00" };
		char          m_delta_full[ 16 ]{ };
		char          m_delta[ 16 ]{ };
		bool          m_delta_ahead{ };
		bool          m_delta_behind{ };
		char          m_partner_delta_full[ 16 ]{ };
		char          m_partner_delta[ 16 ]{ };
		bool          m_partner{ };
		bool          m_partner_ahead{ };
		bool          m_partner_behind{ };
		char          m_comparison[ 128 ]{ };
		char          m_sum_of_best_full[ 16 ]{ "\xE2\x80\x94" };
		char          m_sum_of_best[ 16 ]{ "\xE2\x80\x94" };
		std::int32_t  m_last_ticks{ -1 };
		std::int32_t  m_last_pace{ no_time };        // Timer::pace( ) m_delta last showed
		std::int32_t  m_last_partner_pb{ no_time };  // the link's partner PB the splits were worked out with
		std::size_t   m_last_split_count{ static_cast< std::size_t >( -1 ) };
		std::int32_t  m_last_timer_state{ -1 };
		std::uint32_t m_last_timer_revision{ };  // Timer::revision( ) the splits were worked out with
		std::uint32_t m_last_route_revision{ };  // Matcher::revision( ) the splits were worked out with
		// a level started with no attempt running: the last attempt's splits
		// aren't marked as reached until the next one starts.
		bool m_hits_stale{ };

		// a split that just set a gold lights its row up (split_row_t::m_flash)
		// until m_flash_until on the HUD's clock: the timer's split by index.
		bool        m_flashing{ };
		std::size_t m_flash_split{ };
		std::size_t m_last_checkpoint_count{ };
		double      m_flash_until{ };

		// every row as worked out (m_rows), and those shown (m_splits).
		std::array< split_row_t, max_splits > m_rows{ };
		std::size_t                           m_row_count{ };
		std::array< split_row_t, max_splits > m_splits{ };
		std::size_t                           m_split_count{ };

		// speed, its element's index in the registry, and whether it showed
		// at the last frame (else the next pushes all of it).
		std::int32_t m_speed{ };
		std::int32_t m_horizontal{ };
		std::int32_t m_vertical{ };

		// the speed's numbers' widths: total, horizontal, vertical; and the
		// next of every value's narrowings due (0 for none), worked out again
		// only after a value's text changed.
		std::array< fit_t, 3 > m_speed_fits{ };
		double                 m_narrow_at{ };
		bool                   m_widths_moved{ };
		std::int32_t           m_fill{ };
		std::size_t            m_speed_index{ static_cast< std::size_t >( -1 ) };
		bool                   m_speed_live{ };

		// inputs: forward, left, back, right, jump, duck, primary, secondary.
		// the clock is the frame times added up since install.
		std::array< bool, key_count >       m_keys{ };
		std::array< key_hold_t, key_count > m_holds{ };
		std::size_t                         m_inputs_index{ static_cast< std::size_t >( -1 ) };
		bool                                m_inputs_live{ };
		double                              m_clock{ };

		// attempt: the session's numbers are those of the current mode.
		std::int32_t                          m_attempt{ };
		char                                  m_session_best[ 16 ]{ "\xE2\x80\x94" };
		char                                  m_finished[ 32 ]{ "\xE2\x80\x94" };
		std::int32_t                          m_resets{ };
		std::array< reset_row_t, max_splits > m_reset_rows{ };
		std::size_t                           m_reset_row_count{ };
		std::uint32_t                         m_attempts_revision{ };  // the session stats' revision last shown
		bool                                  m_practice_mode{ };

		// readouts: the player's position, angles and velocity at the last
		// frame shown, and each element's index in the registry.
		std::array< readout_t, readout_count >   m_readouts{ };
		std::array< vector_t, readout_count >    m_readings{ };
		bool                                     m_reading_known{ };
		vector_t                                 m_view_offset{ };  // the position's eye less its origin, read only while it shows the eye
		bool                                     m_eye_known{ };
		std::array< std::size_t, readout_count > m_readout_index{ };

		// the performance overlay, its index in the registry, and whether it
		// took the last frame (else the next starts it afresh).
		Performance m_performance;
		std::size_t m_performance_index{ static_cast< std::size_t >( -1 ) };
		bool        m_performance_live{ };
		bool        m_latency_on{ };  // the latency source was last told to time

		// the movement stats as shown (one row of the "movement" list), their
		// elements' indexes in the registry, and whether they followed the
		// last frame (else the next starts afresh).
		JumpTracker     m_jumps;
		movement_view_t m_movement{ };
		std::size_t     m_movement_rows{ 1 };
		std::size_t     m_jump_index{ static_cast< std::size_t >( -1 ) };
		std::size_t     m_sync_index{ static_cast< std::size_t >( -1 ) };
		bool            m_movement_live{ };

		// the coop connection as shown (one row of the "connection" list),
		// its element's index in the registry, whether the registry holds it
		// hidden (outside coop), and whether it read the last frame (else the
		// next starts afresh).
		ConnectionMonitor m_connection;
		std::size_t       m_connection_rows{ 1 };
		std::size_t       m_connection_index{ static_cast< std::size_t >( -1 ) };
		bool              m_connection_held{ };
		bool              m_connection_live{ };
		bool              m_connection_sample{ };  // the editor's sample shows, dimmed (#875)

		// the splits' partner column, and the partner's robot: orange while
		// this player hosts (#875).
		bool m_partner_column{ };
		bool m_partner_orange{ };

		// status: the badge as the client handed it, and as shown (with
		// "Demo" during a demo's playback).
		char                    m_badge[ 32 ]{ "Run" };
		run_mode::badge_level_t m_badge_level{ run_mode::badge_level_t::legal };
		bool                    m_playback{ };
		char                    m_status[ 32 ]{ "Run" };
		char                    m_status_level[ 12 ]{ "legal" };
		bool                    m_recording{ };
	};
}
