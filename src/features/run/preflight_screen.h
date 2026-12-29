#pragma once

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "menus/screen.h"
#include "run/preflight.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the pre-run check screen: opens from any run badge and lists the lines of preflight.h, each with its fix. it reads
// the setup when it opens, after every fix and whenever the badge changes. it also comes up before a start that could
// be submitted (start( )), holds it, and offers Play anyway and Cancel. game thread only.
namespace p2sr::preflight {
	// what the screen asks of the client. any may be null.
	struct preflight_actions_t {
		void ( *m_read )( void* context, setup_t& setup );

		// carry out a line's fix; feature is the row for feature_off.
		bool ( *m_fix )( void* context, fix_t fix, feature_t feature );

		// rule_value's fix: set a console variable to a value.
		bool ( *m_set_variable )( void* context, const char* name, float value );

		// in a map, the game's UI is still up (the pause menu); null: always.
		bool ( *m_paused )( void* context );

		// the client's pause menu, or a panel, holds the game's pause: a start held in a map waits over it.
		bool ( *m_menu_up )( void* context );

		// a start held in a running map: pause the game under the check, as
		// the run-finished panel does; true when it did. null: such a start
		// isn't held, it runs.
		bool ( *m_pause )( void* context );

		// let the game run again after m_pause, when the start is cancelled
		// or goes ahead.
		bool ( *m_resume )( void* context );
		void* m_context;
	};

	// a start the check may hold: what runs it, and its words, which
	// the screen copies.
	struct start_t {
		bool ( *m_run )( void* context, const char* target, const char* extra );
		void*       m_context;
		const char* m_target;  // a map or a save; may be null
		const char* m_extra;   // may be null

		// it goes on with the run that is going, so what that run had still
		// holds it; any other start begins a new attempt.
		bool m_run_goes_on{ };
	};

	class PreflightScreen : public Screen< PreflightScreen > {
	public:
		struct sources_t {
			const game_state_t* m_state;  // whether a map runs when it opens; null: none does
			preflight_actions_t m_actions;
		};

		PreflightScreen( );
		~PreflightScreen( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		bool install( const sources_t& sources );

		// what the client gives it (preflight_client.cpp), also for a test with nothing to draw on.
		sources_t client_sources( ) const;

		// reads the setup and shows it; true when it is up. closing it drops a held start (Cancel).
		bool open( );

		// the badge changed: read again while open.
		void refresh( );

		// carry out the fix of the line at this index (line_t::m_index);
		// false when it has none or it failed. the setup is read again.
		bool fix( std::int32_t index );

		// a start that could be submitted: it runs now, or, when
		// check_first says so, waits behind the check until Play anyway.
		// true when it ran and started, or is held.
		bool start( const start_t& start );

		// the same for a start of the client's: run gets the client, target and extra.
		bool start_checked( decltype( start_t::m_run ) run, const char* target, const char* extra = nullptr );

		// Play anyway: the held start runs, and its problems are the set the
		// player accepted. false when none is held or it didn't start.
		bool play( );

		// a start waits behind the check.
		bool holding( ) const noexcept {
			return m_held.m_run != nullptr;
		}

		// the check paused the game for a held start (the pause takeover
		// keeps its menu closed meanwhile).
		bool holding_game( ) const noexcept {
			return showing( ) && m_paused_game;
		}

		// keyboard: Up/Down move through the lines with a fix (and Play
		// anyway while a start is held), Enter fixes the focused one or
		// plays, Escape closes.
		void key( std::int32_t key );

		// the focus on Play anyway.
		static constexpr std::int32_t play_focus{ static_cast< std::int32_t >( max_lines ) };

		std::int32_t focus( ) const noexcept {
			return m_focus;
		}

		// every line, the counting ones first.
		std::size_t line_count( ) const noexcept {
			return m_count;
		}

		const line_t& line( std::size_t index ) const noexcept {
			return m_lines[ index ];
		}

		bool legal( ) const noexcept {
			return m_count == 0;
		}

		// p2sr_preflight, for development and the game tests: the setup read
		// again, then one line per line of the check, or that it is legal.
		void print( print_fn_t print, void* context );

	private:
		void bind_values( model_binder_t& bind ) override;
		void prepare( bool again ) override;
		void frame( const frame_event_t& event ) override;
		void closing( ) override;

		// the setup's lines; run_goes_on is the start's they are read for.
		void read( bool run_goes_on = false );
		void read_again( );
		void publish( );
		void move_focus( std::int32_t step );
		void focus_line( std::int32_t index );

		// a line's fix, through the client; false when it couldn't.
		bool carry_out( const line_t& line ) const;

		// puts the check in front of a start, the game paused under it; false when it can't show.
		bool hold( const start_t& start );
		void keep( const start_t& start );
		bool map_running( ) const noexcept;

		// what it does with the client (preflight_client.cpp).
		void read_setup( setup_t& setup );
		void read_mods( setup_t& setup ) const;
		void read_modpacks( setup_t& setup ) const;
		bool apply_fix( fix_t fix, feature_t feature );
		bool switch_mods_off( );
		bool switch_modpacks_off( );
		bool set_game_variable( const char* name, float value );

		// by the pause menu or a workshop map's panel, which a cancelled start goes back to.
		bool paused_below( ) const;

		sources_t m_sources{ };
		bool      m_in_map{ };       // a map ran when it opened
		bool      m_pause_seen{ };   // the game was paused under it
		bool      m_paused_game{ };  // m_pause paused it for a held start

		// the held start, its words copied, and the set of problems
		// last played anyway this session.
		start_t       m_held{ };
		char          m_held_target[ 260 ]{ };
		char          m_held_extra[ 96 ]{ };
		std::uint64_t m_accepted{ };
		run_mode_t    m_mode{ run_mode_t::run };
		bool          m_gate{ };                  // bound: a start is held, Play anyway and Cancel show
		bool          m_play_focused{ };          // bound: the focus is on Play anyway
		std::int32_t  m_play_stop{ play_focus };  // bound: Play anyway's focus, for its mouseover

		// every line, and the two lists bound to the document.
		std::array< line_t, max_lines > m_lines{ };
		std::size_t                     m_count{ };
		std::array< line_t, max_lines > m_counting{ };
		std::size_t                     m_counting_count{ };
		std::array< line_t, max_lines > m_unverified{ };
		std::size_t                     m_unverified_count{ };
		bool                            m_clear{ true };  // nothing to fix: Run is legal
		std::int32_t                    m_focus{ -1 };
	};
}
