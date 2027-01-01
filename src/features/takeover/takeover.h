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

	// -- what it needs --

	// what the HUD shows of it.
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

	struct takeover_sources_t {
		Events*             m_events;
		Config*             m_config;
		const game_state_t* m_state;

		// the engine's side of the player it plays; its context is every callback's here.
		recorded_partner::replay_sources_t m_replay;

		// a player as the server has them, and the ticks the challenge mode timer has counted (-1: not running).
		player_state_t ( *m_player )( void* context, std::int32_t slot );
		std::int32_t ( *m_timer_ticks )( void* context );

		// the challenge mode run of the level is still to start; and starts a coop run at that server tick, -1 at its
		// own. with a recorded partner that is the partner's to say.
		bool ( *m_run_start_waits )( void* context );
		void ( *m_set_run_start )( void* context, std::int32_t tick );

		// the game goes many times as fast, without its sound, until the hurry ends (rush_t::takeover).
		void ( *m_rush )( void* context, bool rushes );

		// what a hurry needs: sv_cheats on, which leaving Practice puts back, and a HUD that shows the cover.
		bool ( *m_cheats_on )( void* context );
		bool ( *m_can_cover )( void* context );

		// the robots it plays on the map, the demos of their run there and its time, and a number that changes when
		// the answer may.
		robots_t ( *m_robots )( void* context );
		ghost::demo_state_t ( *m_run_demo )( void* context, const char* map, const robots_t& robots,
		                                     recorded_partner::run_files_t& files );
		std::uint32_t ( *m_run_revision )( void* context );

		// where the trigger sets and the game are.
		const char* m_user_data;
		std::string ( *m_game_root )( );

		// lets the game run on and restarts the chamber; false when it can't.
		bool ( *m_restart )( void* context );

		// a savestate at the lead-in for the retries: whether this game has savestates, asking for one to be made or
		// loaded (false when it can't be asked for now), and letting go of it. kept( ) or loaded( ) hears how it went.
		bool ( *m_can_keep )( void* context );
		bool ( *m_keep )( void* context );
		bool ( *m_load )( void* context );
		void ( *m_drop )( void* context );

		// what the player sees: the picture's fade after a load, the HUD, the row and button in Session settings, and a
		// short message. m_changed also tells when the takeover starts and ends (started( )).
		void ( *m_fade_in )( void* context );
		void ( *m_show )( void* context, const takeover_view_t& view );
		void ( *m_changed )( void* context );
		void ( *m_toast )( void* context, const char* text );
	};

	// -- the feature --

	class Takeover : public Feature< Takeover > {
	public:
		Takeover( );
		~Takeover( ) override;

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// adds its settings and listens to the events. false when any of that failed.
		bool install( const takeover_sources_t& sources );

		// off (the row, or Run mode) ends it and costs a branch a frame.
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

		// how the savestate asked for went; why is the reason it didn't work.
		void kept( bool worked, const char* why );
		void loaded( bool worked, const char* why );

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

		bool add_settings( );
		bool listen( );

		void report_phase( Report& report ) const;

		// takeover_client.cpp: what it asks of the client.
		takeover_sources_t client_sources( );
		bool               request_lead_in( bool load );
		bool               ask_to_keep( );
		bool               ask_to_load( );
		void               lead_in_done( const savestate_done_t& result );
		void               show_state( );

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
		void wait_for_level( );

		bool                       robots_changed( ) const;
		void                       begin( std::int32_t level_tick );
		bool                       start_run( std::int32_t tick );
		void                       release( );
		void                       aim_at_point( );
		void                       hurry( );
		void                       speed_up( );
		void                       end_hurry( );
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
		void                       run( const char* command );

		// -- the retries (takeover_retry.cpp) --

		void keep_lead_in( );
		bool resume_run( );
		void forget_lead_in( );
		void count_try( );

		takeover_sources_t m_sources{ };
		bool               m_installed{ };
		bool               m_enabled{ };
		phase_t            m_phase{ phase_t::off };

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
