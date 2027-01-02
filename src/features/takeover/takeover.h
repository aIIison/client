#pragma once

#include "bridge/savestate_service.h"
#include "chamber_run.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "practice/practice.h"

#include <cstdint>
#include <string>

// takeover: in Practice a run plays in the player's own view up to a point, then they have the controls, with its
// place, view, speed and portals; in Solo Co-op the other robot goes along on the same run. while it is on, every start
// of the chamber plays up to the point again, and a retry only its lead-in. game thread only.
namespace p2sr::takeover {
	// -- settings --

	// the point to take over at, in seconds into the run, and the map it was picked on.
	inline constexpr const char* point_setting{ "takeover_point" };
	inline constexpr const char* point_map_setting{ "takeover_point_map" };

	// how long the run shows before it, in seconds.
	inline constexpr const char* lead_in_setting{ "takeover_lead_in" };

	// -- on the HUD --

	// what it shows of the takeover.
	struct takeover_view_t {
		bool m_line;     // the line with the point and the countdown
		bool m_covered;  // the picture is covered, while the run hurries to the lead-in

		// the point's name, and the ticks until the player takes over; no_time when they pick the moment themselves.
		const char*  m_name;
		std::int32_t m_ticks;

		// how often the player took over there before, and the least they finished behind the run; no_time for none.
		std::int32_t m_tries;
		std::int32_t m_best_gap;
	};

	// -- the feature --

	class Takeover : public Feature< Takeover > {
	public:
		Takeover( );

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// off (the row, or Run mode) ends it.
		void set_enabled( bool enabled ) override;

		// the Take over key: starts it, takes the controls while the run plays, and after that plays up to the point
		// again.
		void press( );

		// the Start or Stop button.
		void start( );
		void stop( );

		// the chamber picked in the Practice screen, at the main menu or over a paused map: its run is read before the
		// level is there, until the screen looks away. a takeover in play on that map goes on.
		void look_ahead( const char* map, const robots_t& robots );
		void look_away( );

		// that chamber is about to start, and the run plays as soon as it does. it ends a takeover in play. false while
		// there is no run to play.
		bool start_ahead( );

		// the Restart key while it is on: the lead-in again. false when the level has to load for that.
		bool retry( );

		// one goes on, from its start to its end.
		bool running( ) const noexcept {
			return m_phase != phase_t::off;
		}

		// the run has the controls: what the game holds of the player is only lent to it.
		bool plays( ) const noexcept {
			return m_phase == phase_t::hurrying || m_phase == phase_t::playing;
		}

		// its run is read and the chamber is the takeover's: from here on the splits compare with that run.
		bool started( ) const noexcept {
			return running( ) && m_phase != phase_t::reading;
		}

		// the run has the robots, or gets them back with the level or savestate on its way.
		bool in_run( ) const noexcept {
			return started( ) && m_phase != phase_t::yours;
		}

		// the player's own robot while it plays both; -1 otherwise.
		std::int32_t own_slot( ) const noexcept {
			return running( ) && m_run->robots( ).m_both ? m_run->robots( ).m_slot : -1;
		}

		// -- the run of the chamber the Practice screen shows, or of this map --

		// why there is none to take over from; null when there is one.
		const char* run_problem( ) const noexcept {
			return shown( ).problem( );
		}

		// how far its demo got; and a number that changes when that, the problem or the points may.
		ghost::demo_state_t demo_state( ) const noexcept {
			return shown( ).demo_state( );
		}

		std::uint32_t revision( ) const noexcept {
			return m_shown_revision;
		}

		// it from start to end; empty while there is none.
		const run_timeline_t& timeline( ) const noexcept {
			return shown( ).timeline( );
		}

		// the moment of it the player takes over at, in ticks since its start: its middle until they pick one. 0 is the
		// one at which they press the key.
		std::int32_t point( ) const;
		void         set_point( std::int32_t ticks );

	private:
		enum class phase_t : std::uint8_t {
			off,
			reading,     // started, but the run's demo is still being read
			restarting,  // the chamber is about to start
			hurrying,    // the run plays fast, covered
			playing,     // the run plays in view
			yours,       // the player has the controls
			loading,     // the lead-in's savestate is on its way
		};

		enum class savestate_t : std::uint8_t {
			none,
			asked,
			kept,
		};

		// in Run mode the Practice screen may still set one up.
		bool hears( ) const noexcept override {
			return on( ) || !m_ahead_map.empty( );
		}

		bool add_settings( );
		void report_phase( Report& report ) const;

		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_timer_start( const cm_timer_start_event_t& event );
		void on_timer_finish( const timer_finish_event_t& event );
		void on_portal( const portal_placed_event_t& event );
		void on_input( const entity_input_event_t& event );

		// -- the run --

		// does the Practice screen show a chamber other than the one in play?
		bool shows_ahead( ) const noexcept {
			return !m_ahead_map.empty( ) && !m_run->is( m_ahead_map, m_ahead_robots );
		}

		const ChamberRun& shown( ) const noexcept {
			return shows_ahead( ) ? *m_ahead : *m_run;
		}

		// its demo is read again when another run or map takes its place.
		void follow_runs( const game_state_t& state );
		void follow_own_run( const game_state_t& state );
		void take_run( );
		void changed( );

		std::int32_t point_of( const ChamberRun& run ) const;
		void         set_point_of( const ChamberRun& run, std::int32_t ticks );

		// -- playing it --

		// from the lead-in where that is kept, else from the chamber's start.
		void play_again( );
		void restart_chamber( );
		bool load_chamber( );
		void wait_for_level( );
		void start_run_at( std::int32_t tick );

		robots_t                   robots_here( ) const;
		bool                       robots_changed( ) const;
		void                       begin( std::int32_t level_tick );
		bool                       start_run( std::int32_t tick );
		void                       release( );
		void                       aim_at_point( );
		void                       hurry( );
		void                       speed_up( );
		void                       end_hurry( );
		bool                       can_cover( ) const;
		void                       show_run( );
		bool                       lead_in_within( std::int32_t ticks ) const;
		void                       come_into_view( std::int32_t ran );
		void                       play( const game_state_t& state, float frame_time );
		recorded_partner::follow_t play_robot( recorded_partner::Replay& replay, const player_state_t& player,
		                                       const game_state_t& state, float frame_time );
		bool                       can_play( const game_state_t& state );
		bool                       player_died( );
		bool                       dead( std::int32_t slot ) const;
		void                       hand_over( const player_state_t& player );
		void                       show( );
		void                       hide( );
		void                       end( const char* why );

		// -- the retries (takeover_retry.cpp) --

		void keep_lead_in( );
		bool can_keep_lead_in( ) const;
		bool request_lead_in( savestate_op_t operation );
		void lead_in_done( const savestate_done_t& result );

		// how the savestate asked for went; why is the reason it didn't work.
		void kept( bool worked, const char* why );
		void loaded( bool worked, const char* why );

		bool resume_run( );
		void forget_lead_in( );
		void count_try( );

		phase_t m_phase{ phase_t::off };

		setting_id_t m_point_setting{ invalid_setting };
		setting_id_t m_point_map_setting{ invalid_setting };
		setting_id_t m_lead_in_setting{ invalid_setting };

		// the run in play, which the replays have the demos of, the other robot's half when both are played; and the one
		// of another chamber that the Practice screen shows. they change places when that one starts.
		ChamberRun               m_runs[ 2 ];
		ChamberRun*              m_run{ &m_runs[ 0 ] };
		ChamberRun*              m_ahead{ &m_runs[ 1 ] };
		recorded_partner::Replay m_replay;
		recorded_partner::Replay m_other;
		std::uint32_t            m_shown_revision{ };

		// the chamber the screen shows, and the robots it would be played with; empty for none.
		std::string m_ahead_map;
		robots_t    m_ahead_robots;

		// the point picked there beside a takeover in play, whose own stays until the chamber starts; -1 for none.
		std::int32_t m_ahead_point{ -1 };

		// the run's tick the player is at, and those they take over on and the lead-in starts on. a target of -1 is
		// theirs to pick.
		std::int32_t m_tick{ };
		std::int32_t m_target{ -1 };
		std::int32_t m_lead_in{ };
		bool         m_picked{ };  // the key was pressed for it, and the next frame hands over
		bool         m_alive{ };   // the robots it plays were alive in this run
		char         m_point_name[ max_store_split_name ]{ };

		bool m_fast{ };  // the game is rushed
		bool m_covered{ };

		// the savestate at the lead-in, the point and lead-in it is for, and the run's clocks in it.
		savestate_t                    m_savestate{ savestate_t::none };
		std::int32_t                   m_kept_target{ -1 };
		std::int32_t                   m_kept_lead_in{ };
		recorded_partner::clock_save_t m_kept_clock;
		recorded_partner::clock_save_t m_kept_other;
		bool                           m_refused{ };  // none could be kept: the retries play the run again

		// what is kept with it besides the game.
		practice::Practice::instant_slot_t m_lead_in_attempt{ };

		// how often the player took over at a point, and the least they finished behind the run from there.
		std::int32_t m_tried_target{ -1 };
		std::int32_t m_tries{ };
		std::int32_t m_best_gap{ no_time };
	};
}
