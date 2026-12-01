#pragma once

#include "attempts/attempts.h"
#include "config.h"
#include "events.h"
#include "game_state.h"
#include "hud_layout.h"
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
// visibility and position live in the config, and the client's own
// elements (timer with splits, speed, inputs, attempt, status chips) fed
// from the game state, the timer and the session's attempt stats.
// Everything on the game thread; the frame path allocates nothing and
// pushes only values that changed.
namespace p2sr::coop {
	class Link;
}

namespace p2sr::hud {
	// one element: an RML document drawn over gameplay. Its values come from
	// whatever data models it binds (the client's "hud" model, or a mod's own).
	struct hud_element_t {
		std::string m_id;        // snake_case; the settings are hud_<id>_visible, _anchor, _x and _y
		std::string m_document;  // RML path, relative to the UI folder or absolute
		std::string m_label;     // shown in the settings screen and the HUD editor
		float       m_x{ };      // default offset from the anchor, fractions of the screen
		float       m_y{ };
		bool        m_visible{ true };

		// the default anchor: the screen point the element stays attached to
		// as it grows or shrinks. an element at the right edge grows to the
		// left only when it is anchored there. top left (m_x and m_y its
		// top-left corner) for a mod's element, as the mod API places them.
		anchor_t m_anchor{ anchor_t::top_left };
	};

	// an element's default place: its default anchor and offset.
	inline layout_t default_layout( const hud_element_t& element ) noexcept {
		return { element.m_anchor, element.m_x, element.m_y };
	}

	// elements with their settings: toggled and positioned through the
	// config, applied whenever a setting changes. Mods add elements the same
	// way as the client does (an RML document and bound values).
	class HudRegistry {
	public:
		HudRegistry( ) = default;
		~HudRegistry( );
		HudRegistry( const HudRegistry& )            = delete;
		HudRegistry& operator=( const HudRegistry& ) = delete;

		// config may be null: elements then keep their defaults.
		void install( Ui& ui, Config* config );
		void remove( );

		// false for a bad id, an id already taken, or a document the UI refused.
		bool add( const hud_element_t& element );
		bool remove_element( const char* id );

		// visibility and position from the config, for one element or all.
		void apply( );

		std::size_t count( ) const noexcept {
			return m_elements.size( );
		}

		// the HUD layout editor's view, by index in the order elements were
		// added (mods' elements included). an index past count( ) reads the
		// defaults and changes nothing.
		const hud_element_t* element( std::size_t index ) const noexcept;
		layout_t             layout( std::size_t index ) const noexcept;
		bool                 visible( std::size_t index ) const noexcept;

		// saved in the element's settings (kept here without a config) and
		// shown. false for a bad index or an offset the settings refuse.
		bool set_layout( std::size_t index, const layout_t& layout );
		bool set_visible( std::size_t index, bool visible );

		// the element's place and visibility back to its defaults.
		void reset( std::size_t index );

		// shown without saving, while the editor drags an element or shows a
		// hidden one; apply( ) puts the saved state back.
		void show( std::size_t index, const layout_t& layout, bool visible );

	private:
		struct entry_t {
			hud_element_t m_element;
			setting_id_t  m_visible{ invalid_setting };
			setting_id_t  m_anchor{ invalid_setting };
			setting_id_t  m_x{ invalid_setting };
			setting_id_t  m_y{ invalid_setting };

			// without a config: what set_layout and set_visible saved.
			layout_t m_layout;
			bool     m_shown{ true };
		};

		void        apply( const entry_t& entry );
		layout_t    layout( const entry_t& entry ) const noexcept;
		bool        visible( const entry_t& entry ) const noexcept;
		static void on_setting( void* context, setting_id_t setting );

		Ui*                    m_ui{ };
		Config*                m_config{ };
		bool                   m_listening{ };
		std::vector< entry_t > m_elements;
	};

	// one row of the timer's split list.
	struct split_row_t {
		char m_name[ 64 ];
		char m_time[ 16 ];   // this attempt's time at the split; "—" when not reached
		char m_delta[ 16 ];  // against the comparison (Timer::compare_splits); for splits ahead, its time; "-" without one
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
	};

	// the speed the element shows: horizontal and vertical in units per
	// second, rounded, and the meter's fill in percent of meter_speed.
	inline constexpr float meter_speed{ 500.0f };
	void                   speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical, std::int32_t& fill ) noexcept;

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

	// the session's finished attempts: "7/12 · 58%"; "-" without attempts.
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

	struct hud_sources_t {
		Ui*                           m_ui;
		Config*                       m_config;    // may be null
		Events*                       m_events;    // may be null: call update( ) yourself
		Store*                        m_store;     // may be null: no attempt number
		timer::Timer*                 m_timer;     // may be null: the timer element shows nothing
		const attempts::SessionStats* m_attempts;  // may be null: no session numbers
		const coop::Link*             m_link;      // may be null: no coop partner's deltas
		// the loaded map's split triggers, listed from the map's load; null or
		// without a set, the splits panel lists the comparison's splits and this attempt's.
		const triggers::Matcher* m_triggers;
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

		// the status chip: the run badge's text (run_mode.h) and whether it
		// says legal. the client hands it over only when it changed, and an
		// unchanged one pushes nothing.
		void set_badge( const char* text, bool legal );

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

	private:
		void push( const char* name );
		void update_timer( const game_state_t& state );
		void update_splits( );

		// the attempt element: the attempt number from the store and this
		// session's numbers in the current mode. on level start, a mode
		// switch, and the first frame after the session stats counted an attempt.
		void refresh_attempts( );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );

		// set_enabled( ): read by update( ).
		std::atomic_bool m_enabled{ true };

		hud_sources_t m_sources{ };
		HudRegistry   m_registry;
		ui_model_t    m_model{ invalid_model };
		bool          m_visible{ };
		bool          m_first{ true };
		bool          m_preview{ };
		bool          m_preview_chamber{ };  // the chamber name is the preview's sample
		std::uint64_t m_pushes{ };

		// timer
		char          m_chamber[ 64 ]{ };
		bool          m_challenge_mode{ };
		char          m_time[ 16 ]{ "0.00" };
		char          m_delta[ 16 ]{ };
		bool          m_delta_ahead{ };
		bool          m_delta_behind{ };
		char          m_partner_delta[ 16 ]{ };
		bool          m_partner{ };
		bool          m_partner_ahead{ };
		bool          m_partner_behind{ };
		char          m_comparison[ 128 ]{ };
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

		std::array< split_row_t, max_splits > m_splits{ };
		std::size_t                           m_split_count{ };

		// speed
		std::int32_t m_speed{ };
		std::int32_t m_horizontal{ };
		std::int32_t m_vertical{ };
		std::int32_t m_fill{ };

		// inputs: forward, left, back, right, jump, duck, primary, secondary.
		// the clock is the frame times added up since install.
		std::array< bool, key_count >       m_keys{ };
		std::array< key_hold_t, key_count > m_holds{ };
		double                              m_clock{ };
		setting_id_t                        m_hold{ invalid_setting };  // hud_inputs_hold, in milliseconds

		// attempt: the session's numbers are those of the current mode.
		std::int32_t                          m_attempt{ };
		char                                  m_session_best[ 16 ]{ "-" };
		char                                  m_finished[ 32 ]{ "-" };
		std::int32_t                          m_resets{ };
		std::array< reset_row_t, max_splits > m_reset_rows{ };
		std::size_t                           m_reset_row_count{ };
		std::uint32_t                         m_attempts_revision{ };  // the session stats' revision last shown
		bool                                  m_practice_mode{ };

		// status
		char m_status[ 32 ]{ "Run" };
		bool m_status_ok{ true };
		bool m_recording{ };
	};
}
