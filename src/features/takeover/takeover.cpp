#include "takeover.h"

#include "callback.h"
#include "console.h"
#include "coop/robot_switch.h"
#include "find_or_add.h"
#include "practice/practice_logic.h"
#include "run/instant_restart.h"
#include "server/entities.h"
#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace p2sr::takeover {
	using recorded_partner::follow_t;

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
	}

	// -- set up --

	Takeover::Takeover( )
	    : Feature{ "takeover", "play the WR in your own view up to a point of it, then hand you the controls" } {
		practice_only( );
		after< instant_restart::InstantRestart >( );
	}

	Takeover::~Takeover( ) {
		remove( );
	}

	bool Takeover::install( const takeover_sources_t& sources ) {
		remove( );

		// what it can't do without.
		if( !sources.m_replay.m_set_source || !sources.m_replay.m_place )
			return false;

		m_sources   = sources;
		m_installed = true;

		// on the run's own clock, in the player's own view.
		m_replay.set_sources( sources.m_replay, "takeover" );
		m_replay.set_gives_way( false );
		m_replay.set_own_view( true );
		m_replay.set_exact( true );

		m_other.set_sources( sources.m_replay, "takeover's other robot" );
		m_other.set_gives_way( false );
		m_other.set_exact( true );

		if( add_settings( ) && listen( ) )
			return true;

		remove( );
		return false;
	}

	bool Takeover::add_settings( ) {
		setting_info_t point = practice::practice_setting( point_setting, "Take over at",
		                                                   "Seconds the world record plays before you do. At 0 you press Take over when you want." );
		point.m_type         = setting_type_t::decimal;
		point.m_maximum      = longest_run;
		m_point_setting      = find_or_add( *m_sources.m_config, point );

		setting_info_t map  = practice::practice_setting( point_map_setting, "Take over map", "The map the point was picked on." );
		map.m_type          = setting_type_t::text;
		map.m_default_text  = "";
		map.m_store         = setting_store_t::state;
		m_point_map_setting = find_or_add( *m_sources.m_config, map );

		setting_info_t lead_in = practice::practice_setting( lead_in_setting, "Lead-in",
		                                                     "How many seconds of the run you see before the point." );
		lead_in.m_type         = setting_type_t::decimal;
		lead_in.m_default      = 1.0;
		lead_in.m_minimum      = 0.0;
		lead_in.m_maximum      = 5.0;
		m_lead_in_setting      = find_or_add( *m_sources.m_config, lead_in );

		return m_point_setting != invalid_setting && m_point_map_setting != invalid_setting &&
		       m_lead_in_setting != invalid_setting;
	}

	bool Takeover::listen( ) {
		Events& events = *m_sources.m_events;

		return events.add_listener< frame_event_t >( member_callback< &Takeover::on_frame >, this ) &&
		       events.add_listener< level_start_event_t >( member_callback< &Takeover::on_level_start >, this ) &&
		       events.add_listener< level_end_event_t >( member_callback< &Takeover::on_level_end >, this ) &&
		       events.add_listener< cm_timer_start_event_t >( member_callback< &Takeover::on_timer_start >, this ) &&
		       events.add_listener< timer_finish_event_t >( member_callback< &Takeover::on_timer_finish >, this ) &&
		       events.add_listener< portal_placed_event_t >( member_callback< &Takeover::on_portal >, this ) &&
		       events.add_listener< entity_input_event_t >( member_callback< &Takeover::on_input >, this );
	}

	void Takeover::remove( ) {
		if( !m_installed )
			return;

		stop( );
		m_sources.m_events->remove_listeners( this );
		m_replay.set_sources( { }, "takeover" );
		m_other.set_sources( { }, "takeover's other robot" );

		m_installed = false;
		m_enabled   = false;
		m_sources   = { };
	}

	void Takeover::set_enabled( bool enabled ) {
		m_enabled = enabled && m_installed;

		if( !m_enabled )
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
		if( !m_enabled || running( ) )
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
		m_sources.m_set_run_start( m_sources.m_replay.m_context, -1 );

		m_phase        = phase_t::off;
		m_tried_target = -1;
		m_refused      = false;
		changed( );
	}

	void Takeover::end( const char* why ) {
		stop( );
		m_sources.m_toast( m_sources.m_replay.m_context, why );
		console_detail( "[p2sr] takeover: %s\n", why );
	}

	void Takeover::look_ahead( const char* map, const robots_t& robots ) {
		if( !m_installed )
			return;

		// another chamber or robot: what was on belongs to a level the player left. the same one may be starting.
		if( m_ahead_map != map || m_ahead_robots.m_slot != robots.m_slot || m_ahead_robots.m_both != robots.m_both ) {
			stop( );
			m_ahead_map    = map;
			m_ahead_robots = robots;
			++m_shown_revision;
		}

		// at once, so the points of the one before are never shown for it.
		follow_run( *m_sources.m_state );
	}

	void Takeover::look_away( ) {
		if( m_ahead_map.empty( ) )
			return;

		m_ahead_map.clear( );
		++m_shown_revision;
	}

	bool Takeover::start_ahead( ) {
		const bool read = !m_ahead_map.empty( ) && m_map == m_ahead_map && !m_problem;
		if( !m_enabled || running( ) || !read )
			return false;

		wait_for_level( );
		return true;
	}

	void Takeover::play_again( ) {
		if( !retry( ) )
			restart_chamber( );
	}

	void Takeover::restart_chamber( ) {
		wait_for_level( );

		if( !m_sources.m_restart( m_sources.m_replay.m_context ) )
			end( "The chamber couldn't restart, so the takeover ended." );
	}

	void Takeover::wait_for_level( ) {
		m_phase = phase_t::restarting;

		// both robots' run starts at its own tick, so what moves on the map is as far as in the run.
		if( m_robots.m_both )
			m_sources.m_set_run_start( m_sources.m_replay.m_context, m_replay.demo( ).m_run_start );

		changed( );
	}

	// -- the run --

	void Takeover::follow_run( const game_state_t& state ) {
		if( m_loader.done( ) )
			take_run( );

		// the run stays while it is being played, and nothing is read while the player plays: only from a menu, where
		// its points are picked, or when it is to start.
		const bool ahead  = state.m_map[ 0 ] == '\0' && !m_ahead_map.empty( );
		const bool wanted = m_phase == phase_t::reading || ( !running( ) && ( state.m_paused || ahead ) );

		if( !wanted || m_loader.busy( ) )
			return;

		// is it the run asked for last?
		void*               context  = m_sources.m_replay.m_context;
		const std::uint32_t revision = m_sources.m_run_revision( context );
		const robots_t      robots   = ahead ? m_ahead_robots : m_sources.m_robots( context );
		const bool          swapped  = robots.m_slot != m_robots.m_slot || robots.m_both != m_robots.m_both;

		const bool  offline = state.m_coop_role == coop_role_t::none || state.m_splitscreen;
		const bool  chamber = state.m_challenge_mode && offline && !state.m_demo_playback;
		const char* here    = chamber ? state.m_map : "";
		const char* map     = ahead ? m_ahead_map.c_str( ) : here;

		// the same demo is another run then.
		if( swapped || m_map != map )
			m_path.clear( );

		if( swapped || revision != m_revision || m_map != map ) {
			m_revision = revision;
			m_robots   = robots;
			m_map      = map;
			ask_for_run( );
		}

		// a start goes on, or says why it can't.
		if( m_phase != phase_t::reading || m_loader.busy( ) )
			return;

		if( m_problem )
			end( m_problem );
		else
			play_again( );
	}

	void Takeover::ask_for_run( ) {
		m_demo_state = ghost::demo_state_t::unknown;

		if( m_map.empty( ) ) {
			no_run( not_a_chamber );
			return;
		}

		run_file_t file{ };
		file.m_map               = m_map;
		file.m_robots            = m_robots;
		file.m_user_data         = m_sources.m_user_data;
		file.m_files.m_game_root = m_sources.m_game_root( );

		m_demo_state = m_sources.m_run_demo( m_sources.m_replay.m_context, m_map.c_str( ), m_robots, file.m_files );

		switch( m_demo_state ) {
		case ghost::demo_state_t::ready:
			break;

		case ghost::demo_state_t::downloading:
			no_run( "The run's demo is downloading: try again in a moment." );
			return;

		case ghost::demo_state_t::failed:
			no_run( "The run's demo couldn't be downloaded." );
			return;

		case ghost::demo_state_t::no_demo:
			no_run( m_robots.m_both ? "The world record doesn't have both robots' demos." : "The world record has no demo." );
			return;

		default:
			no_run( "There is no run to take over from yet: the boards haven't given this chamber's world record." );
			return;
		}

		// the same demo is read once.
		if( file.m_files.m_path == m_path && !m_problem )
			return;

		no_run( "The run's demo is being read." );
		m_path      = file.m_files.m_path;
		m_run_ticks = file.m_files.m_ticks;

		if( !m_loader.start( std::move( file ) ) )
			no_run( "The run's demo can't be read." );
	}

	void Takeover::take_run( ) {
		loaded_run_t run{ };
		m_problem = m_loader.take( run );

		if( m_problem ) {
			no_run( m_problem );
			return;
		}

		m_replay.use( run.m_demo, m_robots.m_slot );

		if( m_robots.m_both )
			m_other.use( run.m_other, 1 - m_robots.m_slot );

		m_timeline = std::move( run.m_timeline );
		changed( );
	}

	void Takeover::no_run( const char* why ) {
		m_problem = why;
		m_path.clear( );
		m_replay.clear( );
		m_other.clear( );
		m_timeline = { };
		changed( );
	}

	// -- the point --

	std::int32_t Takeover::point( ) const {
		const Config& config = *m_sources.m_config;

		if( m_map != config.text( m_point_map_setting ) )
			return m_timeline.m_latest / 2;

		const double seconds = config.decimal( m_point_setting );
		return std::clamp( static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) ), 0, m_timeline.m_latest );
	}

	void Takeover::set_point( std::int32_t ticks ) {
		// in hundredths, as the row in Session settings shows it: a tick is longer than that.
		const float seconds = static_cast< float >( std::clamp( ticks, 0, m_timeline.m_latest ) ) / ticks_per_second;

		m_sources.m_config->set_decimal( m_point_setting, std::round( seconds * 100.0f ) / 100.0f );
		m_sources.m_config->set_text( m_point_map_setting, m_map.c_str( ) );
	}

	void Takeover::changed( ) {
		++m_shown_revision;
		m_sources.m_changed( m_sources.m_replay.m_context );
	}

	// -- the events --

	void Takeover::on_frame( const frame_event_t& event ) {
		// in Run mode the Practice screen may still set one up.
		if( !m_enabled && m_ahead_map.empty( ) )
			return;

		follow_run( *event.m_state );

		if( plays( ) )
			play( *event.m_state, event.m_frame_time );
	}

	void Takeover::on_level_start( const level_start_event_t& event ) {
		if( !running( ) || m_phase == phase_t::reading )
			return;

		// every start of the chamber plays the run again. another map ends it, and so does a demo of this one.
		if( !event.m_map || m_map != event.m_map || m_sources.m_state->m_demo_playback ) {
			stop( );
			return;
		}

		if( robots_changed( ) ) {
			end( "Your partner changed, so the takeover ended." );
			return;
		}

		// a level starts with the first robot. a recorded partner that is that one switches itself.
		if( m_robots.m_both && m_robots.m_slot == 1 )
			run( coop::switch_command );

		begin( event.m_tick );
	}

	// a recorded partner came or went since the run was read. without one the player may have either robot by now.
	bool Takeover::robots_changed( ) const {
		const robots_t now = m_sources.m_robots( m_sources.m_replay.m_context );

		if( now.m_both != m_robots.m_both )
			return true;

		return !now.m_both && now.m_slot != m_robots.m_slot;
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
		const bool waits = m_sources.m_run_start_waits( m_sources.m_replay.m_context );

		if( !start_run( waits ? recorded_partner::starts_later : level_tick ) ) {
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
		return m_replay.start( tick ) && ( !m_robots.m_both || m_other.start( tick ) );
	}

	void Takeover::release( ) {
		m_replay.release( );
		m_other.release( );
	}

	void Takeover::aim_at_point( ) {
		const std::int32_t       ticks = point( );
		const run_point_t* const event = point_by( m_timeline, ticks );

		// the row in Session settings shows this run's from here on.
		set_point( ticks );
		copy_text( m_point_name, event && event->m_ticks == ticks ? event->m_name : own_point );

		// theirs to pick while the run plays.
		if( ticks == 0 ) {
			m_target = -1;
			return;
		}

		m_target = takeover_tick( m_replay.demo( ), m_replay.demo( ).m_run_start + ticks );

		const float seconds = m_sources.m_config->decimal( m_lead_in_setting );
		m_lead_in           = m_target - static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) );
	}

	void Takeover::hurry( ) {
		// nobody should see it: without the cover the run plays as it was.
		if( !m_sources.m_can_cover( m_sources.m_replay.m_context ) ) {
			show_run( );
			return;
		}

		m_phase   = phase_t::hurrying;
		m_covered = true;
		speed_up( );
	}

	void Takeover::speed_up( ) {
		void* context = m_sources.m_replay.m_context;
		if( m_fast )
			return;

		// the game's speed is a cheat.
		if( !m_sources.m_cheats_on( context ) ) {
			m_covered = false;
			show_run( );
			return;
		}

		m_sources.m_rush( context, true );
		m_fast = true;
	}

	void Takeover::end_hurry( ) {
		if( std::exchange( m_fast, false ) )
			m_sources.m_rush( m_sources.m_replay.m_context, false );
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
		if( !dead( m_replay.slot( ) ) && !( m_robots.m_both && dead( m_other.slot( ) ) ) ) {
			m_alive = true;
			return false;
		}

		return m_alive;
	}

	bool Takeover::dead( std::int32_t slot ) const {
		const recorded_partner::replay_sources_t& game = m_sources.m_replay;
		std::int64_t                              life{ };

		return game.m_field && game.m_field( game.m_context, slot + 1, "m_lifeState", life ) &&
		       life != sdk::LIFE_ALIVE;
	}

	// a frame ran that many of the run's ticks: does the hurry end, and the cover go?
	void Takeover::come_into_view( std::int32_t ran ) {
		const bool can_cover = m_sources.m_can_cover( m_sources.m_replay.m_context );

		// on a slow computer a hurried frame runs many ticks: two more like it mustn't miss the lead-in.
		if( m_phase == phase_t::hurrying && ( lead_in_within( std::max( settle_ticks, 2 * ran ) ) || !can_cover ) )
			show_run( );

		// the lead-in is kept for the retries before it shows, in the last frame before it: with none, the player gets
		// the controls in the next one.
		const bool begins = lead_in_within( ran + 1 );

		if( begins )
			keep_lead_in( );

		// it shows from there on, or when the HUD goes off and the cover with it.
		if( !can_cover || ( begins && m_savestate != savestate_t::asked ) )
			m_covered = false;
	}

	// one frame of the run in the player's hands.
	void Takeover::play( const game_state_t& state, float frame_time ) {
		if( !can_play( state ) )
			return;

		// where our game has them, then where the run was.
		const player_state_t player   = m_sources.m_player( m_sources.m_replay.m_context, m_replay.slot( ) );
		const follow_t       followed = play_robot( m_replay, player, state, frame_time );
		follow_t             other{ };

		// the other robot's half may end sooner: it stands there.
		if( m_robots.m_both ) {
			const player_state_t partner = m_sources.m_player( m_sources.m_replay.m_context, m_other.slot( ) );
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
		replay.timer_ticks( state.m_tick, m_sources.m_timer_ticks( m_sources.m_replay.m_context ) );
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
			set_point( std::max( m_tick - m_replay.demo( ).m_run_start, 1 ) );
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

		m_sources.m_show( m_sources.m_replay.m_context, view );
	}

	void Takeover::hide( ) {
		m_covered = false;
		m_sources.m_show( m_sources.m_replay.m_context, { } );
	}

	void Takeover::run( const char* command ) {
		m_sources.m_replay.m_run( m_sources.m_replay.m_context, command );
	}
}
