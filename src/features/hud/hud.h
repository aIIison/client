#pragma once

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "store.h"
#include "timer/timer.h"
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
// from the game state and the timer. Everything on the game thread; the
// frame path allocates nothing and pushes only values that changed.
namespace p2sr::hud {
	// one element: an RML document drawn over gameplay. Its values come from
	// whatever data models it binds (the client's "hud" model, or a mod's own).
	struct hud_element_t {
		std::string m_id;        // snake_case; the settings are hud_<id>_visible, _x and _y
		std::string m_document;  // RML path, relative to the UI folder or absolute
		std::string m_label;     // shown in the settings screen and the HUD editor
		float       m_x{ };      // default top-left corner, fractions of the screen
		float       m_y{ };
		bool        m_visible{ true };
	};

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

	private:
		struct entry_t {
			hud_element_t m_element;
			setting_id_t  m_visible{ invalid_setting };
			setting_id_t  m_x{ invalid_setting };
			setting_id_t  m_y{ invalid_setting };
		};

		void        apply( const entry_t& entry );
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
		char m_delta[ 16 ];  // against the PB; for splits ahead, the PB's time
		bool m_current;      // the next split to reach
		bool m_ahead;        // reached faster than the PB
		bool m_behind;       // reached slower than the PB
	};

	// the speed the element shows: horizontal and vertical in units per
	// second, rounded, and the meter's fill in percent of meter_speed.
	inline constexpr float meter_speed{ 500.0f };
	void                   speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical, std::int32_t& fill ) noexcept;

	struct hud_sources_t {
		Ui*           m_ui;
		Config*       m_config;  // may be null
		Events*       m_events;  // may be null: call update( ) yourself
		Store*        m_store;   // may be null: no attempt numbers
		timer::Timer* m_timer;   // may be null: the timer element shows nothing

		// whether the current setup is legal for runs (the run badge); null: legal.
		bool ( *m_legal )( void* context );
		void* m_context;
	};

	class Hud {
	public:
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
		void update( const game_state_t& state );

		// the attempt element's numbers from the store; on level start,
		// restart and timer stop.
		void refresh_attempts( );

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

		std::int32_t speed( ) const noexcept {
			return m_speed;
		}

		std::size_t split_count( ) const noexcept {
			return m_split_count;
		}

		const split_row_t* splits( ) const noexcept {
			return m_splits.data( );
		}

		const char* status_text( ) const noexcept {
			return m_status;
		}

		bool visible( ) const noexcept {
			return m_visible;
		}

		// values pushed to the UI so far, to check that unchanged values cost nothing.
		std::uint64_t pushes( ) const noexcept {
			return m_pushes;
		}

	private:
		void push( const char* name );
		void update_timer( const game_state_t& state );
		void update_splits( );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_timer_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_mode( void* context, const mode_changed_event_t& event );

		// set_enabled( ): read by update( ).
		std::atomic_bool m_enabled{ true };

		hud_sources_t m_sources{ };
		HudRegistry   m_registry;
		ui_model_t    m_model{ invalid_model };
		bool          m_visible{ };
		bool          m_first{ true };
		std::uint64_t m_pushes{ };

		// timer
		char         m_chamber[ 64 ]{ };
		bool         m_challenge_mode{ };
		char         m_time[ 16 ]{ "0.00" };
		char         m_delta[ 16 ]{ };
		bool         m_delta_ahead{ };
		bool         m_delta_behind{ };
		std::int32_t m_last_ticks{ -1 };
		std::size_t  m_last_split_count{ static_cast< std::size_t >( -1 ) };
		std::int32_t m_last_timer_state{ -1 };

		std::array< split_row_t, max_splits > m_splits{ };
		std::size_t                           m_split_count{ };

		// speed
		std::int32_t m_speed{ };
		std::int32_t m_horizontal{ };
		std::int32_t m_vertical{ };
		std::int32_t m_fill{ };

		// inputs: forward, left, back, right, jump, duck, primary, secondary
		std::array< bool, 8 > m_keys{ };

		// attempt
		std::int32_t m_attempt{ };
		char         m_session_best[ 16 ]{ "-" };

		// status
		char m_status[ 32 ]{ "Run" };
		bool m_status_ok{ true };
		bool m_recording{ };
		bool m_practice{ };
	};
}
