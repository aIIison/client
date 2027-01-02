#include "takeover.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "console.h"
#include "coop/robot_switch.h"
#include "find_or_add.h"
#include "practice/practice_logic.h"
#include "recorded_partner/recorded_partner.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run/timer.h"
#include "server/entities.h"
#include "settings/open_settings.h"
#include "takeover_hud.h"
#include "text.h"
#include "ui.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace p2sr::takeover {
	using recorded_partner::follow_t;
	using recorded_partner::RecordedPartner;

	namespace {
		// the run hurries up to the lead-in when there is at least this much of it, in ticks.
		constexpr std::int32_t worth_hurrying{ static_cast< std::int32_t >( ticks_per_second ) };

		// the run is back at the game's own speed this long before the lead-in, so its savestate is made on time.
		constexpr std::int32_t settle_ticks{ static_cast< std::int32_t >( ticks_per_second ) / 2 };

		// a map command may set challenge mode only once the level runs: by this far into the run it has.
		constexpr std::int32_t challenge_ticks{ static_cast< std::int32_t >( ticks_per_second ) / 4 };

		constexpr const char* unplayable{ "The run can't be played in this game." };

		// the longest run a point is kept for, in seconds.
		constexpr double longest_run{ 3600.0 };

		// what the line calls a moment nothing happens at.
		constexpr const char* own_point{ "Your point" };

		// what the line says while the player is to pick the moment.
		constexpr const char* pick_moment{ "Press Take over to take the controls" };

		// what the Take over bind runs.
		void takeover_command( const sdk::CCommand& ) {
			g_client.get< Takeover >( ).press( );
		}
	}

	// -- set up --

	Takeover::Takeover( )
	    : Feature{ "takeover", "play the WR in your own view up to a point of it, then hand you the controls" } {
		practice_only( );
		after< instant_restart::InstantRestart >( );
	}

	void Takeover::install( ) {
		// the player it plays, as the recorded partner is played.
		const auto player = recorded_partner::replay_sources( get< RecordedPartner >( ).client_sources( ) );

		// on the run's own clock, in the player's own view.
		m_replay.set_sources( player, "takeover" );
		m_replay.set_gives_way( false );
		m_replay.set_own_view( true );
		m_replay.set_exact( true );

		m_other.set_sources( player, "takeover's other robot" );
		m_other.set_gives_way( false );
		m_other.set_exact( true );

		if( !add_settings( ) ) {
			fail( "its settings were refused" );
			return;
		}

		listen< &Takeover::on_frame >( );
		listen< &Takeover::on_level_start >( );
		listen< &Takeover::on_level_end >( );
		listen< &Takeover::on_timer_start >( );
		listen< &Takeover::on_timer_finish >( );
		listen< &Takeover::on_portal >( );
		listen< &Takeover::on_input >( );
	}

	void Takeover::first_frame( ) {
		game( ).add_command( "p2sr_takeover",
		                     "Practice: start a takeover, take the controls, or play up to the point again",
		                     &takeover_command );
	}

	bool Takeover::add_settings( ) {
		setting_info_t point = practice::practice_setting( point_setting, "Take over at",
		                                                   "Seconds the world record plays before you do. At 0 you press Take over when you want." );
		point.m_type         = setting_type_t::decimal;
		point.m_maximum      = longest_run;
		m_point_setting      = find_or_add( config( ), point );

		setting_info_t map  = practice::practice_setting( point_map_setting, "Take over map", "The map the point was picked on." );
		map.m_type          = setting_type_t::text;
		map.m_default_text  = "";
		map.m_store         = setting_store_t::state;
		m_point_map_setting = find_or_add( config( ), map );

		setting_info_t lead_in = practice::practice_setting( lead_in_setting, "Lead-in",
		                                                     "How many seconds of the run you see before the point." );
		lead_in.m_type         = setting_type_t::decimal;
		lead_in.m_default      = 1.0;
		lead_in.m_minimum      = 0.0;
		lead_in.m_maximum      = 5.0;
		m_lead_in_setting      = find_or_add( config( ), lead_in );

		return m_point_setting != invalid_setting && m_point_map_setting != invalid_setting &&
		       m_lead_in_setting != invalid_setting;
	}

	void Takeover::remove( ) {
		stop( );
		m_replay.set_sources( { }, "takeover" );
		m_other.set_sources( { }, "takeover's other robot" );
	}

	void Takeover::set_enabled( bool enabled ) {
		if( !enabled )
			stop( );
	}

	// -- the key and the button --

	void Takeover::press( ) {
		switch( m_phase ) {
		case phase_t::off:
			start( );
			break;

		case phase_t::playing:
			if( m_covered )
				break;

			// this very moment, on the next frame.
			m_picked = true;
			m_target = m_tick;
			break;

		case phase_t::yours:
			play_again( );
			break;

		default:
			break;
		}
	}

	void Takeover::start( ) {
		if( !on( ) || running( ) )
			return;

		// the next frame looks for the run and goes on once it is read (follow_run).
		m_phase = phase_t::reading;
		changed( );
	}

	void Takeover::stop( ) {
		if( !running( ) )
			return;

		release( );
		end_hurry( );
		hide( );
		forget_lead_in( );
		start_run_at( -1 );

		m_phase        = phase_t::off;
		m_tried_target = -1;
		m_refused      = false;
		changed( );
	}

	void Takeover::end( const char* why ) {
		stop( );
		ui( ).toast( why );
		console_detail( "[p2sr] takeover: %s\n", why );
	}

	void Takeover::look_ahead( const char* map, const robots_t& robots ) {
		if( !works( ) )
			return;

		const game_state_t& state = client( ).game_state( );

		if( m_ahead_map != map || m_ahead_robots.m_slot != robots.m_slot || m_ahead_robots.m_both != robots.m_both ) {
			// at the main menu, what was on belongs to a level the player left. the same chamber may be starting.
			if( !state.m_map[ 0 ] )
				stop( );

			m_ahead_map    = map;
			m_ahead_robots = robots;
			m_ahead_point  = -1;
			++m_shown_revision;
		}

		// at once, so the run of the one before is never shown for it.
		follow_runs( state );
	}

	void Takeover::look_away( ) {
		if( m_ahead_map.empty( ) )
			return;

		m_ahead_map.clear( );
		++m_shown_revision;
	}

	bool Takeover::start_ahead( ) {
		const bool read = !m_ahead_map.empty( ) && shown( ).is( m_ahead_map, m_ahead_robots ) && !run_problem( );
		if( !on( ) || !read )
			return false;

		const std::int32_t picked = point( );
		stop( );

		// it is the one in play from here on.
		if( shows_ahead( ) ) {
			std::swap( m_run, m_ahead );
			take_run( );
			m_ahead->clear( );
			set_point( picked );
		}

		wait_for_level( );
		return true;
	}

	void Takeover::play_again( ) {
		if( !retry( ) )
			restart_chamber( );
	}

	void Takeover::restart_chamber( ) {
		wait_for_level( );

		if( !load_chamber( ) )
			end( "The chamber couldn't restart, so the takeover ended." );
	}

	// the level loads: the run plays from its very start, not from a kept one. started from the pause menu, the game
	// has to run first.
	bool Takeover::load_chamber( ) {
		return !get< instant_restart::InstantRestart >( ).busy( ) &&
		       get< restart::Restart >( ).request_checked( restart::restart_t::resume_and_reload );
	}

	void Takeover::wait_for_level( ) {
		m_phase = phase_t::restarting;

		// both robots' run starts at its own tick, so what moves on the map is as far as in the run.
		if( m_run->robots( ).m_both )
			start_run_at( m_replay.demo( ).m_run_start );

		changed( );
	}

	// a coop run starts at that server tick, -1 at its own. with a recorded partner that is the partner's to say.
	void Takeover::start_run_at( std::int32_t tick ) {
		if( get< RecordedPartner >( ).slot( ) < 0 )
			game( ).set_run_start( tick );
	}

	// -- the runs --

	void Takeover::follow_runs( const game_state_t& state ) {
		if( shows_ahead( ) ) {
			if( m_ahead->follow( client( ), m_ahead_map, m_ahead_robots ) )
				changed( );

			return;
		}

		// the run in play stays while it is played. it is read from a menu, where its point is picked, or when it is to
		// start.
		if( m_phase == phase_t::reading || ( !running( ) && ( state.m_paused || !m_ahead_map.empty( ) ) ) )
			follow_own_run( state );
	}

	void Takeover::follow_own_run( const game_state_t& state ) {
		std::string map    = m_run->map( );
		robots_t    robots = m_run->robots( );

		// at the main menu it stays the last one's.
		if( state.m_map[ 0 ] ) {
			const bool offline = state.m_coop_role == coop_role_t::none || state.m_splitscreen;
			const bool chamber = state.m_challenge_mode && offline && !state.m_demo_playback;
			map                = chamber ? state.m_map : "";
			robots             = robots_here( );
		}

		if( m_run->follow( client( ), map, robots ) )
			take_run( );

		// a start goes on, or says why it can't.
		if( m_phase != phase_t::reading || m_run->busy( ) )
			return;

		if( m_run->problem( ) )
			end( m_run->problem( ) );
		else
			play_again( );
	}

	// the run in play is another one now, or none.
	void Takeover::take_run( ) {
		m_replay.clear( );
		m_other.clear( );

		if( !m_run->problem( ) )
			m_run->give( m_replay, m_other );

		changed( );
	}

	// -- the point --

	std::int32_t Takeover::point( ) const {
		return shows_ahead( ) && m_ahead_point >= 0 ? m_ahead_point : point_of( shown( ) );
	}

	void Takeover::set_point( std::int32_t ticks ) {
		if( shows_ahead( ) && running( ) )
			m_ahead_point = std::clamp( ticks, 0, m_ahead->timeline( ).m_latest );
		else
			set_point_of( shown( ), ticks );
	}

	std::int32_t Takeover::point_of( const ChamberRun& run ) const {
		const std::int32_t latest = run.timeline( ).m_latest;

		if( run.map( ) != config( ).text( m_point_map_setting ) )
			return latest / 2;

		const double seconds = config( ).decimal( m_point_setting );
		return std::clamp( static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) ), 0, latest );
	}

	void Takeover::set_point_of( const ChamberRun& run, std::int32_t ticks ) {
		// in hundredths, as the row in Session settings shows it: a tick is longer than that.
		const float seconds = static_cast< float >( std::clamp( ticks, 0, run.timeline( ).m_latest ) ) / ticks_per_second;

		config( ).set_decimal( m_point_setting, std::round( seconds * 100.0f ) / 100.0f );
		config( ).set_text( m_point_map_setting, run.map( ).c_str( ) );
	}

	// the splits, the ghost and the route line are the WR's while it is on, and its row lists the run's points.
	void Takeover::changed( ) {
		++m_shown_revision;
		get< timer::Timer >( ).compare_with_record( started( ) );
		get< settings::OpenSettings >( ).screen( ).show_changes( );
	}

	// -- the events --

	void Takeover::on_frame( const frame_event_t& event ) {
		follow_runs( *event.m_state );

		if( plays( ) )
			play( *event.m_state, event.m_frame_time );
	}

	void Takeover::on_level_start( const level_start_event_t& event ) {
		if( !running( ) || m_phase == phase_t::reading )
			return;

		// every start of the chamber plays the run again. another map ends it, and so does a demo of this one.
		if( !event.m_map || m_run->map( ) != event.m_map || client( ).game_state( ).m_demo_playback ) {
			stop( );
			return;
		}

		if( robots_changed( ) ) {
			end( "Your partner changed, so the takeover ended." );
			return;
		}

		// a level starts with the first robot. a recorded partner that is that one switches itself.
		if( m_run->robots( ).m_both && m_run->robots( ).m_slot == 1 )
			client( ).run_command( coop::switch_command );

		begin( event.m_tick );
	}

	// in Solo Co-op a recorded partner plays the other robot; without one the takeover plays both, and the player's own
	// is the one they control.
	robots_t Takeover::robots_here( ) const {
		robots_t robots{ };

		if( !cm::coop_map( client( ).game_state( ).m_map ) )
			return robots;

		const std::int32_t partner = get< RecordedPartner >( ).slot( );
		robots.m_both              = partner < 0;
		robots.m_slot              = robots.m_both ? game( ).controlled_slot( ) : 1 - partner;

		return robots;
	}

	// a recorded partner came or went since the run was read. without one the player may have either robot by now.
	bool Takeover::robots_changed( ) const {
		const robots_t now = robots_here( );

		if( now.m_both != m_run->robots( ).m_both )
			return true;

		return !now.m_both && now.m_slot != m_run->robots( ).m_slot;
	}

	void Takeover::on_level_end( const level_end_event_t& ) {
		if( !running( ) || m_phase == phase_t::reading )
			return;

		release( );
		end_hurry( );
		hide( );
		m_phase = phase_t::restarting;

		// a savestate from before the level loads again can hang the game (docs/re/savestates.md).
		forget_lead_in( );
	}

	// the run's time is ours: it starts where our timer starts.
	void Takeover::on_timer_start( const cm_timer_start_event_t& event ) {
		m_replay.timer_started( event.m_tick );
		m_other.timer_started( event.m_tick );
	}

	void Takeover::on_portal( const portal_placed_event_t& event ) {
		m_replay.portal( event );
		m_other.portal( event );
	}

	void Takeover::on_input( const entity_input_event_t& event ) {
		m_replay.heard( event.m_target_name, event.m_input_name, event.m_parameter, event.m_tick );
		m_other.heard( event.m_target_name, event.m_input_name, event.m_parameter, event.m_tick );
	}

	// -- playing it --

	void Takeover::begin( std::int32_t level_tick ) {
		// from here, or from where the timer starts.
		if( !start_run( game( ).run_start_waits( ) ? recorded_partner::starts_later : level_tick ) ) {
			end( unplayable );
			return;
		}

		m_tick   = m_replay.demo( ).m_run_start;
		m_picked = false;
		m_alive  = false;
		aim_at_point( );

		// is there enough of it before the lead-in to hurry through?
		if( m_target >= 0 && m_lead_in - m_tick > worth_hurrying )
			hurry( );
		else
			show_run( );

		show( );
	}

	bool Takeover::start_run( std::int32_t tick ) {
		return m_replay.start( tick ) && ( !m_run->robots( ).m_both || m_other.start( tick ) );
	}

	void Takeover::release( ) {
		m_replay.release( );
		m_other.release( );
	}

	void Takeover::aim_at_point( ) {
		const std::int32_t       ticks = point_of( *m_run );
		const run_point_t* const event = point_by( m_run->timeline( ), ticks );

		// the row in Session settings shows this run's from here on.
		set_point_of( *m_run, ticks );
		copy_text( m_point_name, event && event->m_ticks == ticks ? event->m_name : own_point );

		// theirs to pick while the run plays.
		if( ticks == 0 ) {
			m_target = -1;
			return;
		}

		m_target = takeover_tick( m_replay.demo( ), m_replay.demo( ).m_run_start + ticks );

		const float seconds = config( ).decimal( m_lead_in_setting );
		m_lead_in           = m_target - static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) );
	}

	void Takeover::hurry( ) {
		// nobody should see it: without the cover the run plays as it was.
		if( !can_cover( ) ) {
			show_run( );
			return;
		}

		m_phase   = phase_t::hurrying;
		m_covered = true;
		speed_up( );
	}

	// the cover is part of the HUD, which the player may have switched off.
	bool Takeover::can_cover( ) const {
		return get< TakeoverHud >( ).works( ) && get< hud::Hud >( ).on( );
	}

	void Takeover::speed_up( ) {
		if( m_fast )
			return;

		// the game's speed is a cheat, which leaving Practice puts back.
		if( !get< practice::Practice >( ).cheats_on( nullptr, nullptr ) ) {
			m_covered = false;
			show_run( );
			return;
		}

		game( ).rush( ).set( rush_t::takeover, true );
		m_fast = true;
	}

	void Takeover::end_hurry( ) {
		if( std::exchange( m_fast, false ) )
			game( ).rush( ).set( rush_t::takeover, false );
	}

	void Takeover::show_run( ) {
		end_hurry( );
		m_phase = phase_t::playing;
	}

	// is the lead-in at most that many ticks away? it never begins before the run does, however early the point is.
	bool Takeover::lead_in_within( std::int32_t ticks ) const {
		return m_target >= 0 && m_tick + ticks >= std::max( m_lead_in, m_replay.demo( ).m_run_start );
	}

	// false when the run can't go on, which it says.
	bool Takeover::can_play( const game_state_t& state ) {
		if( !state.m_challenge_mode && m_tick - m_replay.demo( ).m_run_start > challenge_ticks ) {
			end( not_a_chamber );
			return false;
		}

		// it would die there each time. before a coop run's start the players come and go.
		if( state.m_tick >= m_replay.start_tick( ) && player_died( ) ) {
			end( "You died while the run played, so the takeover ended." );
			return false;
		}

		return true;
	}

	// a coop run starts before its robots are dropped in: nobody is alive until then.
	bool Takeover::player_died( ) {
		if( !dead( m_replay.slot( ) ) && !( m_run->robots( ).m_both && dead( m_other.slot( ) ) ) ) {
			m_alive = true;
			return false;
		}

		return m_alive;
	}

	bool Takeover::dead( std::int32_t slot ) const {
		std::int64_t life{ };

		return game( ).server_entity_field( slot + 1, "m_lifeState", life ) && life != sdk::LIFE_ALIVE;
	}

	// a frame ran that many of the run's ticks: does the hurry end, and the cover go?
	void Takeover::come_into_view( std::int32_t ran ) {
		const bool covers = can_cover( );

		// on a slow computer a hurried frame runs many ticks: two more like it mustn't miss the lead-in.
		if( m_phase == phase_t::hurrying && ( lead_in_within( std::max( settle_ticks, 2 * ran ) ) || !covers ) )
			show_run( );

		// the lead-in is kept for the retries before it shows, in the last frame before it: with none, the player gets
		// the controls in the next one.
		const bool begins = lead_in_within( ran + 1 );

		if( begins )
			keep_lead_in( );

		// it shows from there on, or when the HUD goes off and the cover with it.
		if( !covers || ( begins && m_savestate != savestate_t::asked ) )
			m_covered = false;
	}

	// one frame of the run in the player's hands.
	void Takeover::play( const game_state_t& state, float frame_time ) {
		if( !can_play( state ) )
			return;

		// where our game has them, then where the run was.
		const player_state_t player   = game( ).server_player( m_replay.slot( ) );
		const follow_t       followed = play_robot( m_replay, player, state, frame_time );
		follow_t             other{ };

		// the other robot's half may end sooner: it stands there.
		if( m_run->robots( ).m_both ) {
			const player_state_t partner = game( ).server_player( m_other.slot( ) );
			other                        = play_robot( m_other, partner, state, frame_time );
		}

		if( followed == follow_t::failed || other == follow_t::failed ) {
			end( unplayable );
			return;
		}

		if( followed == follow_t::ended ) {
			end( "The run is over. Press Take over while it plays to pick your point." );
			return;
		}

		// a coop run is still to start.
		if( state.m_tick < m_replay.start_tick( ) )
			return;

		if( m_phase == phase_t::hurrying )
			speed_up( );

		const std::int32_t before = std::exchange( m_tick, m_replay.player_tick( state.m_tick ) );
		come_into_view( m_tick - before );

		// the game runs two ticks a frame, so the point may lie between this one and the next. without a lead-in the
		// savestate for the retries may still be on its way: it goes first.
		const bool at_point = m_target >= 0 && m_tick + 1 >= m_target;

		if( at_point && m_savestate != savestate_t::asked )
			hand_over( player );
		else
			show( );
	}

	// one frame of one robot's part.
	follow_t Takeover::play_robot( recorded_partner::Replay& replay, const player_state_t& player,
	                               const game_state_t& state, float frame_time ) {
		replay.timer_ticks( state.m_tick, game( ).cm_timer_ticks( ) );
		const follow_t followed = replay.follow( state.m_tick, player );
		replay.view( state.m_tick, frame_time );

		return followed;
	}

	void Takeover::hand_over( const player_state_t& player ) {
		release( );
		end_hurry( );
		hide( );
		m_phase = phase_t::yours;

		// the moment they picked is the tick they got the controls on: a retry comes back to that one.
		if( m_picked ) {
			set_point_of( *m_run, std::max( m_tick - m_replay.demo( ).m_run_start, 1 ) );
			aim_at_point( );
		}

		count_try( );

		// how near our game came to the run by itself on the last tick; the player was then put on it.
		recorded_partner::path_t place{ };
		path_at( m_replay.demo( ).m_moments, m_tick, place );

		console_detail( "[p2sr] takeover: yours at run tick %d (%s, %d into the run), our game %.2f units off, at "
		                "%.2f %.2f %.2f\n",
		                m_tick, m_point_name, m_tick - m_replay.demo( ).m_run_start,
		                static_cast< double >( apart( player.m_position, place.m_position ) ),
		                static_cast< double >( player.m_position.m_x ), static_cast< double >( player.m_position.m_y ),
		                static_cast< double >( player.m_position.m_z ) );
	}

	// -- what the player sees --

	void Takeover::show( ) {
		takeover_view_t view{ };
		view.m_covered = m_covered;
		view.m_line    = !m_covered;
		view.m_name    = m_target >= 0 ? m_point_name : pick_moment;
		view.m_ticks   = m_target >= 0 ? std::max( m_target - m_tick, 0 ) : no_time;

		// how it went so far, at the same point.
		const bool again = m_target >= 0 && m_target == m_tried_target;
		view.m_tries     = again ? m_tries : 0;
		view.m_best_gap  = again ? m_best_gap : no_time;

		get< TakeoverHud >( ).show( view );
	}

	void Takeover::hide( ) {
		m_covered = false;
		get< TakeoverHud >( ).show( { } );
	}
}
