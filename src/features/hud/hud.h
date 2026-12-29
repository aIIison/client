#pragma once

#include "config.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "hud_layout.h"
#include "hud_registry.h"
#include "ui.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// the HUD as a whole: when it shows, the layout the mode picks, the editor's preview, and the frame each element gets.
// what an element shows is its own (hud_element.h), and where it sits is the registry's (hud_registry.h). game thread
// only; the frame path allocates nothing.
namespace p2sr::hud {
	// how often an online session asks for the game's own connection warning, and how long the HUD stays clear of it
	// after the last answer that it shows: the engine's lines stay for a second after nothing sends them any more.
	inline constexpr double warning_check_seconds{ 0.25 };
	inline constexpr double warning_hold_seconds{ 1.5 };

	// a frame as an element gets it.
	struct hud_frame_t {
		const game_state_t&   m_state;
		const player_state_t& m_player;   // whose values show: a demo's own player while one plays
		double                m_clock;    // seconds the HUD has run
		float                 m_seconds;  // this frame's
		bool                  m_shown;    // the HUD shows, or its editor does
		bool                  m_editing;  // the editor is open: an element with nothing of its own shows a sample
		bool                  m_practice;
		bool                  m_challenge_mode;  // a watched run's, too
	};

	class Hud : public Feature< Hud > {
	public:
		Hud( );
		~Hud( ) override;

		void install( ) override;
		void first_frame( ) override;  // its commands and the editor's (hud_commands.cpp)

		// listens to the frame, level and mode events; the elements join after it. user_data is the folder with
		// hud_layouts.json; null: the layouts are never written.
		bool install( const services_t& services, const char* user_data );
		void remove( ) override;

		void report( Report& report ) const override;

		// off: the HUD layer stays hidden and nothing is pushed.
		void set_enabled( bool enabled ) override {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// once per frame, from the frame event. frame_time in seconds.
		void update( const game_state_t& state, float frame_time );

		// the HUD layout editor: the HUD shows over whatever is on screen, and an element with nothing of its own shows
		// a sample, so every element has its usual size.
		void set_preview( bool preview );

		bool preview( ) const noexcept {
			return m_preview;
		}

		HudRegistry& registry( ) noexcept {
			return m_registry;
		}

		const HudRegistry& registry( ) const noexcept {
			return m_registry;
		}

		// an element comes and goes: from then on it gets the HUD's frames.
		bool join( HudElementBase& element, const hud_element_t& info, const layout_t& placed_before );
		void leave( HudElementBase& element, const char* id );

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

		bool visible( ) const noexcept {
			return m_visible;
		}

		// whose values show, as of the last frame; nobody while the HUD is hidden.
		const player_state_t& player( ) const noexcept {
			return m_player;
		}

	protected:
		// -- what it asks the client; tests and ui_sandbox answer with made-up data --

		// a demo's own player at this moment; not known when the client didn't start the demo.
		virtual player_state_t demo_player( ) const;

		// the pause menu stands over the level, which hides the HUD.
		virtual bool covered( );

		// the game shows its own connection warning at the top right.
		virtual bool warning_shows( );

	private:
		void pick_layout( );
		void follow_challenge_mode( const game_state_t& state );
		void show_in_level( const game_state_t& state );

		// the top right corner makes room for the game's own connection warning; end_warning puts it back.
		void update_warning( const game_state_t& state );
		void end_warning( );

		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_mode( const mode_changed_event_t& event );
		void on_setting( setting_id_t setting );

		std::atomic_bool m_enabled{ true };

		services_t                     m_services{ };
		HudRegistry                    m_registry;
		std::vector< HudElementBase* > m_elements;

		setting_id_t m_scale{ invalid_setting };  // the size of all of it
		layout_id_t  m_layout{ layout_id_t::fullgame };
		bool         m_visible{ };
		bool         m_preview{ };
		bool         m_practice{ };
		bool         m_challenge_mode{ };
		bool         m_pause_menu_up{ };
		double       m_clock{ };

		player_state_t m_player{ };

		// the game's own connection warning: when it is next asked for, and
		// until when the top right corner stays clear of it (m_clock's time).
		double m_warning_check{ };
		double m_warning_until{ };
	};
}
