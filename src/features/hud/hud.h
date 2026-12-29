#pragma once

#include "run/attempts.h"
#include "config.h"
#include "display_format.h"
#include "events.h"
#include "game_state.h"
#include "hud_connection.h"
#include "hud_layout.h"
#include "hud_movement.h"
#include "hud_options.h"
#include "hud_performance.h"
#include "hud_readouts.h"
#include "hud_registry.h"
#include "run/run_mode.h"
#include "split_pills.h"
#include "store.h"
#include "run/timer.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "ui_bind.h"
#include "workshop/map_names.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

// the in-run HUD: the client's own elements, fed from the game state, the frame times, the timer, the attempt stats and
// the net channel. where they sit and what shows is the registry's (hud_registry.h). game thread only; the frame path
// allocates nothing and pushes only values that changed.
namespace p2sr::coop {
	class Link;
}

namespace p2sr::hud {
	// one row of the timer's split list. its delta is this attempt's time at the split (in coop the later of the two
	// players', when both have one) minus the comparison's. a split not reached yet has no delta; its time is then the
	// comparison's, as the target.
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
		// (gold_flash_seconds). comparing against the golds is the
		// Best segments comparison; the row has no time save.
		bool m_flash;

		// a coop checkpoint's players: each one's pill against
		// the same player in the comparison; neither shown for a split of
		// no player's.
		pill_view_t m_blue{ };
		pill_view_t m_orange{ };
	};

	// whether a split row shows: one the comparison never reached (it has no time there, for either player) is hidden
	// unless this attempt reached it, by either player. a comparison without splits (a WR known by its final time
	// only) hides none, so the whole set shows.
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
	void                   speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical,
	                                     std::int32_t& fill, float full = meter_speed ) noexcept;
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

	// the segments the session reset in, in route order, named after the chamber's PB splits: "End" for the one after
	// the last split, "Segment n" past that or without PB splits. none for a chamber without splits whose resets all
	// came before any split: the total says it all.
	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count,
	                        reset_row_t* rows, std::size_t capacity ) noexcept;

	// the session's finished attempts: "7 of 12"; "—" without attempts.
	std::size_t format_finished( const attempts::attempt_counts_t& counts, char* buffer, std::size_t size ) noexcept;

	// how long the inputs element keeps a press lit at least, by default:
	// a press in one user command (a scroll-wheel jump) lasts one tick,
	// about 15 ms, too short to see.
	inline constexpr std::int32_t default_input_hold_ms{ 100 };

	// one key of the inputs element. a key is lit while the game's commands hold it and until hold seconds after a
	// press began, so every press shows for at least that long and a longer one exactly as long as it is held. hold 0
	// shows the commands as they are.
	struct key_hold_t {
		bool   m_seen;   // the commands held the key at the last update
		double m_until;  // the press started at the last rising edge stays lit until this time
	};

	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept;

	// the connection to the coop partner (EngineBridge::coop_connection).
	using connection_fn_t = coop_connection_t ( * )( void* context );

	// the frames' latencies, from the one source behind p2sr_trace and p2sr_latency_timings: delay and render say
	// which the performance overlay shows (the input delay or its graph, the render time); the source times only
	// those, and stops when both are false. it writes the readings since the last call, max at most.
	using latency_fn_t = std::size_t ( * )( void* context, bool delay, bool render, latency_reading_t* out,
	                                        std::size_t max );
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

		// whether the game shows its own connection warning at the top right
		// (EngineBridge::connection_warning). null: it never does.
		bool ( *m_warning )( void* context ){ };
		void* m_warning_context{ };

		// the recording player at this moment while a demo plays;
		// m_known false, or null here, and the HUD shows no values of theirs.
		player_state_t ( *m_demo_player )( void* context ){ };
		void* m_demo_player_context{ };

		// whether the pause menu stands over the level, which hides the HUD. may be null: it never does.
		bool ( *m_covered )( void* context ){ };
		void* m_covered_context{ };

		// may be null: the performance overlay's latencies stay unknown.
		latency_fn_t m_latency{ };
		void*        m_latency_context{ };

		// the view offset (the eye less the origin) of the player whose values the HUD shows
		// (EngineBridge::player_view_offset), read only while the position element shows and points at the eye. false
		// or null: the eye isn't known, and the element shows no values.
		bool ( *m_view_offset )( void* context, vector_t& offset ){ };
		void* m_view_offset_context{ };

		// the user data folder, where hud_layouts.json is; null: the layouts
		// are never written.
		const char* m_user_data{ };

		workshop::map_names_t m_names{ };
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

		// the status chip: the run badge's text and level (run_mode.h), in the badge's colours (run_mode::level_class).
		// an unchanged one pushes nothing. while a demo plays the chip says "Demo" instead, in practice's colours: the
		// badge is about the game being played.
		void set_badge( const char* text, run_mode::badge_level_t level );

		// the HUD layout editor: the HUD shows over whatever is on screen, with sample splits, resets and chamber name
		// where it has none, so every element has its usual size; the frame path pushes nothing until it ends, and
		// then everything is shown afresh.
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

		// what is compared: "PB", "AngerySnek (WR)", "Rex".
		const char* comparison_text( ) const noexcept {
			return m_comparison;
		}

		// its final time; "" without one.
		const char* comparison_time_text( ) const noexcept {
			return m_comparison_time;
		}

		// the chamber's sum of best with this attempt's golds
		// (Timer::chamber_sum_of_best); "—" without a gold for every split.
		const char* sum_of_best_text( ) const noexcept {
			return m_sum_of_best;
		}

		std::int32_t speed( ) const noexcept {
			return m_speed;
		}

		// the inputs element's keys: forward, left, back, right, jump, duck, primary, secondary, use.
		static constexpr std::size_t key_count{ 9 };
		static constexpr std::size_t key_jump{ 4 };
		static constexpr std::size_t key_use{ 8 };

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

		// the client's elements, in the order they are added: the readouts (position, angles, velocity), the
		// performance overlay, the practice-only movement stats (jump stats, strafe sync), then the coop connection,
		// last.
		static constexpr std::size_t element_count{ 12 };

		// the coop connection element's id: held hidden outside coop.
		static constexpr const char* connection_id{ "coop_connection" };
		static constexpr std::size_t readout_count{ 3 };

		// a readout's axis as shown: x, y, z or pitch, yaw, roll of the position (0), angles (1) or velocity (2).
		// formatted only while its element and the axis show, and only when it reads differently at the element's
		// decimal places; "" before it first showed.
		const char* readout_text( std::size_t readout, std::size_t axis ) const noexcept {
			return readout < readout_count && axis < readout_axes ? m_readouts[ readout ][ axis ].m_text : "";
		}

		// the performance overlay's numbers and graphs as shown.
		const Performance& performance( ) const noexcept {
			return m_performance;
		}

		// the jump stats element's values as shown: the last jump's
		// speed gain, takeoff speed, distance and height; "" before they
		// first showed.
		const char* jump_text( std::size_t value ) const noexcept {
			return value < jump_value_count ? m_movement.m_jump[ value ].m_text : "";
		}

		// the strafe sync element's percentage as shown.
		const char* sync_text( ) const noexcept {
			return m_movement.m_sync.m_text;
		}

		// the coop connection element as shown.
		const connection_view_t& connection( ) const noexcept {
			return m_connection.view( );
		}

	private:
		// hud.cpp
		void push( const char* name );
		bool bind_model( );
		void bind_views( model_binder_t& bind );
		bool add_elements( );
		void begin_preview( );
		void end_preview( );
		void follow_challenge_mode( const game_state_t& state );
		bool show_in_level( const game_state_t& state );
		void update_partner_robot( const game_state_t& state );

		// the player whose values show: during a demo its recording player, nobody when that isn't known.
		player_state_t shown_player( const game_state_t& state ) const;

		// whether one of the client's elements (hud_elements.h) shows in the layout shown.
		bool element_shown( std::size_t element ) const noexcept;

		// an element's options from the registry: pushes the bound values
		// that changed, and has the element work out again what they change.
		void on_options( const char* id, const option_values_t& values );

		// the values' widths: the next narrowing due, and the
		// narrowings due by now.
		void note_widths( );
		void settle_widths( );

		// the mode's layout, shown at once while the HUD is hidden and faded
		// in while it shows; while the editor is open it only remembers it.
		void pick_layout( );

		// the challenge mode timer and the attempts, held hidden in practice
		// out of challenge mode; the editor's preview shows them.
		void hold_chamber( );

		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_mode( const mode_changed_event_t& event );

		// hud_timer.cpp. the timer's texts and split rows as shown come from the
		// full ones, with its decimal places (decimals( )) and splits shown:
		// show_splits the rows, show_timer everything after an option changed.
		void        bind_timer( model_binder_t& bind );
		void        timer_options_changed( const option_values_t& before, const option_values_t& view );
		void        update_timer( );
		void        flash_new_golds( );
		void        show_comparison( );
		void        show_split_delta( const timer::live_split_t* last );
		void        show_partner_delta( const timer::live_split_t* last );
		void        show_pace( );
		void        show_time( );
		void        push_time( );
		std::size_t reached_count( ) const noexcept;
		void        update_splits( );
		void        add_split_row( const char* name, std::size_t live_index, const split_t* reference, bool compare_timed );
		void        name_split_row( const char* name, split_row_t& out ) const;
		std::size_t decimals( ) const noexcept;
		void        trim_into( char* shown, std::size_t size, const char* full ) const noexcept;
		void        show_splits( );
		void        show_timer( );
		void        preview_splits( );
		void        clear_preview_splits( );

		// hud_attempt.cpp: the attempt number from the store and this
		// session's numbers in the current mode. on level start, a mode
		// switch, and the first frame after the session stats counted an attempt.
		void bind_attempt( model_binder_t& bind );
		void refresh_attempts( );
		void preview_attempt( );

		// hud_status.cpp
		void bind_status( model_binder_t& bind );
		void show_status( );
		void update_status( const game_state_t& state );

		// hud_speed.cpp
		void bind_speed( model_binder_t& bind );
		void bind_speed_widths( model_binder_t& bind );
		void speed_options_changed( const option_values_t& before, const option_values_t& view );
		void update_speed( const vector_t& velocity, bool known_changed );

		// hud_inputs.cpp
		void bind_inputs( model_binder_t& bind );
		void move_inputs_hold( Config& config );
		void update_inputs( const player_state_t& player );

		// hud_readouts.cpp. show_readout: a readout's axes from the last game
		// state: the shown axes that read differently, or every axis with force
		// (the editor's preview, where the picker can turn any element on).
		void bind_readouts( model_binder_t& bind );
		void readout_options_changed( std::size_t readout, const option_values_t& before, const option_values_t& view );
		void update_readouts( const player_state_t& player );
		void preview_readouts( );
		void show_readout( std::size_t readout, bool force );
		void settle_readout_widths( );

		// the position element points at the eye, whose offset read_eye reads again.
		bool readout_at_eye( std::size_t readout ) const noexcept;
		void read_eye( );

		// hud_performance.cpp: one frame while the overlay shows (every part in
		// the editor's preview), and the values Performance says changed.
		void bind_performance( model_binder_t& bind );
		void update_performance( float frame_time );
		void refresh_performance( );
		void push_performance( std::uint32_t changed );

		// the overlay stops: its frames start afresh when it shows again,
		// and no latency is timed. measure_latency: the latencies shown
		// (delay, render) are timed, and their readings go to the overlay.
		void stop_performance( );
		void measure_latency( bool delay, bool render );

		// hud_movement.cpp: the jumps followed from the player's ticks while either element shows in Practice, pushed
		// when they read differently. push_movement: the values from the tracker (show_movement), with force all of
		// them; with sample, a sample jump where none was made (the editor's preview).
		void bind_movement( model_binder_t& bind );
		// the HUD scale setting.
		void on_setting( setting_id_t setting );

		void update_movement( const player_state_t& player, std::int32_t tick );
		void push_movement( bool force, bool sample );

		// hud_connection.cpp: held hidden outside coop (one compare a frame
		// there), read every connection_sample_seconds while it shows.
		void bind_connection( model_binder_t& bind );
		void hold_connection( bool held );
		void update_connection( const game_state_t& state );

		// the top right corner makes room for the game's own connection
		// warning; end_warning puts it back.
		void update_warning( const game_state_t& state );
		void end_warning( );

		// the editor's sample.
		void preview_connection( );
		void end_connection_preview( );

		// set_enabled( ): read by update( ).
		std::atomic_bool m_enabled{ true };

		hud_sources_t m_sources{ };
		HudRegistry   m_registry;
		setting_id_t  m_scale{ invalid_setting };  // the size of all of it
		layout_id_t   m_layout{ layout_id_t::fullgame };
		ui_model_t    m_model{ invalid_model };
		bool          m_visible{ };
		bool          m_first{ true };
		bool          m_preview{ };
		bool          m_preview_chamber{ };  // the chamber name is the preview's sample
		std::uint64_t m_pushes{ };

		// the client's elements' indexes in the registry, their options, and the
		// names their values are bound by.
		std::array< std::size_t, element_count >     m_element_index{ };
		std::array< option_values_t, element_count > m_views{ };
		std::array< std::string, element_count >     m_view_names{ };  // <id>_view, a list of one row
		std::size_t                                  m_view_rows{ 1 };

		// timer: the texts as the timer formats them (_full), and as shown.
		char                  m_chamber[ workshop::max_shown_name ]{ };
		bool                  m_challenge_mode{ };
		char                  m_time_full[ 16 ]{ "0.00" };
		char                  m_time[ 16 ]{ "0.00" };
		display::time_parts_t m_time_parts{ };  // m_time as the document shows it
		char                  m_delta_full[ 16 ]{ };
		char                  m_delta[ 16 ]{ };
		bool                  m_delta_ahead{ };
		bool                  m_delta_behind{ };
		char                  m_partner_delta_full[ 16 ]{ };
		char                  m_partner_delta[ 16 ]{ };
		bool                  m_partner{ };
		bool                  m_partner_ahead{ };
		bool                  m_partner_behind{ };
		char                  m_comparison[ 128 ]{ };
		char                  m_comparison_time[ 16 ]{ };
		char                  m_sum_of_best_full[ 16 ]{ "\xE2\x80\x94" };
		char                  m_sum_of_best[ 16 ]{ "\xE2\x80\x94" };
		std::int32_t          m_last_ticks{ -1 };
		std::int32_t          m_last_pace{ no_time };        // Timer::pace( ) m_delta last showed
		std::int32_t          m_last_partner_pb{ no_time };  // the link's partner PB the splits were worked out with
		std::size_t           m_last_split_count{ static_cast< std::size_t >( -1 ) };
		std::int32_t          m_last_timer_state{ -1 };
		std::uint32_t         m_last_timer_revision{ };  // Timer::revision( ) the splits were worked out with
		std::uint32_t         m_last_route_revision{ };  // Matcher::revision( ) the splits were worked out with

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

		// speed, and whether its element showed at the last frame (else the
		// next pushes all of it).
		std::int32_t m_speed{ };
		std::int32_t m_horizontal{ };
		std::int32_t m_vertical{ };
		std::int32_t m_fill{ };
		bool         m_speed_live{ };

		// the speed's numbers' widths: total, horizontal, vertical; and the
		// next of every value's narrowings due (0 for none), worked out again
		// only after a value's text changed.
		std::array< fit_t, 3 > m_speed_fits{ };
		double                 m_narrow_at{ };
		bool                   m_widths_moved{ };

		// inputs: forward, left, back, right, jump, duck, primary, secondary.
		// the clock is the frame times added up since install.
		std::array< bool, key_count >       m_keys{ };
		std::array< key_hold_t, key_count > m_holds{ };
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
		// frame shown.
		std::array< readout_t, readout_count > m_readouts{ };
		std::array< vector_t, readout_count >  m_readings{ };
		bool                                   m_reading_known{ };

		vector_t m_view_offset{ };  // the position's eye less its origin, read only while it shows the eye
		bool     m_eye_known{ };

		// the performance overlay, and whether it took the last frame (else
		// the next starts it afresh).
		Performance m_performance;
		bool        m_performance_live{ };
		bool        m_latency_on{ };  // the latency source was last told to time

		// the movement stats as shown (one row of the "movement" list), and
		// whether they followed the last frame (else the next starts afresh).
		JumpTracker     m_jumps;
		movement_view_t m_movement{ };
		std::size_t     m_movement_rows{ 1 };
		bool            m_movement_live{ };

		// the coop connection as shown (one row of the "connection" list),
		// whether the registry holds it hidden (outside coop), and whether it
		// read the last frame (else the next starts afresh).
		ConnectionMonitor m_connection;
		std::size_t       m_connection_rows{ 1 };
		bool              m_connection_held{ };
		bool              m_connection_live{ };
		bool              m_connection_sample{ };  // the editor's sample shows

		// the game's own connection warning: when it is next asked for, and
		// until when the top right corner stays clear of it (m_clock's time).
		double m_warning_check{ };
		double m_warning_until{ };

		// the splits' partner column or the players' pills, which need a wider
		// panel, and the partner's robot: orange while this player hosts.
		bool m_partner_column{ };
		bool m_split_pills{ };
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
