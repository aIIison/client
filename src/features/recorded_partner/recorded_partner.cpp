#include "recorded_partner.h"

#include "console.h"
#include "text.h"
#include "display_format.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace p2sr::recorded_partner {
	namespace {
		// the setting stores the partner's robot (its key's meaning since
		// #797); its row reads from the player's side (#855): You play Blue
		// is a partner playing orange.
		constexpr setting_choice_t robots[]{
		    { "orange", "Blue (Atlas)" },
		    { "blue", "Orange (P-body)" },
		};
		constexpr setting_choice_t timings[]{
		    { "adaptive", "Adaptive" },
		    { "strict", "Exact" },
		};

		// what the cue says a link waits for; false for a link it doesn't
		// say (a gel's words wait for AT6 to build it).
		bool sync_wait( const link_t& link, partner_sync::wait_t& wait ) noexcept {
			if( link.m_side == link_side_t::hold ) {
				wait = partner_sync::wait_t::come_through;
				return true;
			}
			if( link.m_side == link_side_t::ready ) {
				wait = partner_sync::wait_t::pass;
				return true;
			}
			switch( link.m_kind ) {
			case link_kind_t::portal:
				wait = partner_sync::wait_t::portal;
				return true;
			case link_kind_t::gate:
				wait = link.m_gates[ 0 ].m_kind == demos::gate_kind_t::fizzler ? partner_sync::wait_t::fizzler : partner_sync::wait_t::door;
				return true;
			case link_kind_t::press:
				wait = partner_sync::wait_t::press;
				return true;
			case link_kind_t::object:
				wait = partner_sync::wait_t::object;
				return true;
			case link_kind_t::join:
				wait = partner_sync::wait_t::join;
				return true;
			case link_kind_t::contact:
				wait = partner_sync::wait_t::contact;
				return true;
			case link_kind_t::carrier:
				wait = link.m_funnel ? partner_sync::wait_t::funnel : partner_sync::wait_t::bridge;
				return true;
			case link_kind_t::gel:
				wait = partner_sync::wait_t::gel;
				return true;
			}
			return false;
		}

		// what the cue says the body stands for.
		partner_sync::wait_t stand_wait( body_reason_t reason ) noexcept {
			switch( reason ) {
			case body_reason_t::none:
			case body_reason_t::portals:
				break;
			case body_reason_t::runner:
				return partner_sync::wait_t::way;
			case body_reason_t::door:
				return partner_sync::wait_t::door;
			case body_reason_t::bridge:
				return partner_sync::wait_t::blocked;
			case body_reason_t::floor:
				return partner_sync::wait_t::floor;
			case body_reason_t::funnel:
				return partner_sync::wait_t::funnel;
			case body_reason_t::ready:
				return partner_sync::wait_t::contact;
			}
			return partner_sync::wait_t::portal;
		}

		// a map the partner can play: coop, and its name fits.
		bool partner_map( const char* map ) noexcept {
			return map && std::strncmp( map, "mp_coop", 7 ) == 0 && std::strlen( map ) < max_map_name;
		}
	}

	replay_sources_t replay_sources( const sources_t& sources ) noexcept {
		return { sources.m_set_source, sources.m_teleport, sources.m_run, sources.m_entity, sources.m_move, sources.m_problem, sources.m_context,
		         sources.m_set_view, sources.m_place, sources.m_fade, sources.m_field, sources.m_paint, sources.m_sweep, sources.m_players_collide };
	}

	RecordedPartner::~RecordedPartner( ) {
		remove( );
	}

	setting_info_t timing_setting_info( ) noexcept {
		setting_info_t info{ timing_setting,
		                     "client",
		                     "Practice",
		                     "Partner timing",
		                     "Adaptive waits where the run needed you. Exact never waits.",
		                     setting_type_t::choice,
		                     0.0,
		                     0.0,
		                     0.0,
		                     "adaptive" };
		info.m_choices      = timings;
		info.m_choice_count = std::size( timings );
		return info;
	}

	setting_id_t RecordedPartner::find_or_add( const setting_info_t& info ) {
		Config&            config  = *m_sources.m_config;
		const setting_id_t setting = config.find( info.m_name );
		return setting != invalid_setting ? setting : config.add( info );
	}

	bool RecordedPartner::install( const sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_config || !sources.m_demo || !sources.m_set_source || !sources.m_teleport || !sources.m_run || !sources.m_place )
			return false;

		m_sources = sources;
		m_replay.set_sources( replay_sources( sources ), "recorded_partner" );
		setting_info_t robot{ robot_setting, "client", "Practice", "You play",
		                      "Your robot when practising a coop map with a recorded partner; the partner plays the other one from its runner's demo.", setting_type_t::choice, 0.0, 0.0, 0.0,
		                      "orange" };
		robot.m_choices      = robots;
		robot.m_choice_count = std::size( robots );
		m_robot_setting      = find_or_add( robot );
		m_pings_setting      = find_or_add( { pings_setting, "client", "Practice", "Partner pings and taunts",
		                                      "The recorded partner pings, counts down and taunts where its runner did in the run.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
		m_timing_setting     = find_or_add( timing_setting_info( ) );
		m_row_setting        = find_or_add( { row_setting, "client", "Practice", "Recorded partner",
		                                      "Replays a board run's partner as the other robot while on. Switching it on starts this coop chamber again with it.",
		                                      setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		m_track_files        = { sources.m_meetings_folder ? sources.m_meetings_folder : "", "" };

		Events&    events = *m_sources.m_events;
		const bool ok     = m_robot_setting != invalid_setting && m_pings_setting != invalid_setting &&
		                m_timing_setting != invalid_setting && m_row_setting != invalid_setting &&
		                events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) && events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		                events.add_listener< mode_changed_event_t >( &on_mode, this ) && events.add_listener< frame_event_t >( &on_frame, this ) &&
		                events.add_listener< portal_placed_event_t >( &on_portal, this ) && events.add_listener< cm_timer_start_event_t >( &on_timer_start, this ) &&
		                events.add_listener< entity_input_event_t >( &on_input, this ) && events.add_listener< cm_timer_stop_event_t >( &on_timer_stop, this );
		m_installed = ok;
		if( !ok )
			remove( );
		return ok;
	}

	void RecordedPartner::remove( ) {
		stop( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_installed = false;
		m_sources   = { };
		m_replay.set_sources( { }, "recorded_partner" );
	}

	void RecordedPartner::set_enabled( bool enabled ) {
		m_enabled = enabled;
		if( !enabled )
			stop( );
	}

	bool RecordedPartner::arm( const char* map ) {
		if( !m_installed || !m_enabled || !partner_map( map ) )
			return false;

		stop( );
		m_session = true;
		return arm_map( map );
	}

	// the partner for one map of the session, its run chosen as for the
	// first: the Board tab's, else the WR.
	bool RecordedPartner::arm_map( const char* map ) {
		drop( );
		copy_text( m_map, sizeof( m_map ), map );
		const char* robot = m_sources.m_config->text( m_robot_setting );
		m_robot           = robot && std::strcmp( robot, "blue" ) == 0 ? robot_t::blue : robot_t::orange;
		m_fetching        = true;
		m_replay.set_slot( robot_slot( m_robot ) );
		fetch( );
		return true;
	}

	void RecordedPartner::stop( ) {
		report_view( );
		drop( );
		unname( );
		m_session = m_session_started = m_left_to_menu = false;
	}

	// the partner in play goes; the session stays.
	void RecordedPartner::drop( ) {
		m_replay.clear( );
		m_map[ 0 ] = '\0';
		m_fetching = false;
		m_demo_path.clear( );
		m_cued = m_countdown = m_wait_link = -1;
		m_stand_cued                       = body_reason_t::none;
		m_told.clear( );
	}

	bool RecordedPartner::run_clock( const char* map, std::int32_t& run_start, std::int32_t& last_command ) const noexcept {
		if( !map || !m_replay.ready( ) || std::strcmp( map, m_map ) != 0 )
			return false;

		run_start    = m_replay.demo( ).m_run_start;
		last_command = m_replay.last_command( );
		return true;
	}

	// an orange partner is the second splitscreen player: the coop
	// scoreboard shows its runner's name once the level has that player. a
	// blue one is the first, whose name is the player's own Steam name
	// (docs/re/coop.md, "The second player's name").
	void RecordedPartner::name_partner( ) {
		if( !m_sources.m_name || m_replay.start_tick( ) < 0 || !m_replay.ready( ) )
			return;
		const char* runner = m_replay.demo( ).m_runner;
		if( m_robot != robot_t::orange || !runner[ 0 ] ) {
			unname( );
			return;
		}
		m_named = m_sources.m_name( m_sources.m_context, runner ) || m_named;
	}

	void RecordedPartner::unname( ) {
		if( m_named && m_sources.m_name )
			m_sources.m_name( m_sources.m_context, nullptr );
		m_named = false;
	}

	void RecordedPartner::sync( const partner_sync::event_t& event ) {
		if( m_sources.m_sync )
			m_sources.m_sync( m_sources.m_context, event );
	}

	void RecordedPartner::say( const char* text ) {
		console_print( "[p2sr] recorded_partner: %s\n", text );
		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, text );
	}

	// asks the boards for the partner's demo until it is there; then reads
	// it on a thread of its own.
	void RecordedPartner::fetch( ) {
		char path[ 512 ];
		if( !m_demo_path.empty( ) ) {
			fetch_other( );
			return;
		}
		std::int32_t       ticks{ };
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, m_robot, path, sizeof( path ), &ticks );
		switch( state ) {
		case demo_state_t::unknown:
		case demo_state_t::downloading:
			return;
		case demo_state_t::no_demo:
			say( "The board run has no demo of the partner's robot, so there is no recorded partner" );
			m_fetching = false;
			unname( );
			return;
		case demo_state_t::failed:
			say( "The partner's demo couldn't be downloaded, so there is no recorded partner" );
			m_fetching = false;
			unname( );
			return;
		case demo_state_t::ready:
			break;
		}

		m_demo_path  = path;
		m_demo_ticks = ticks;
		fetch_other( );
	}

	// the other robot's demo of the run, for the run's timer when the
	// partner's hasn't it (#954): a guest's demo can begin after the timer
	// started. without it the partner plays all the same, placed by the
	// run's time.
	void RecordedPartner::fetch_other( ) {
		char               path[ 512 ];
		const robot_t      other = m_robot == robot_t::blue ? robot_t::orange : robot_t::blue;
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, other, path, sizeof( path ), nullptr );
		if( state == demo_state_t::unknown || state == demo_state_t::downloading )
			return;

		const bool usable = state == demo_state_t::ready && m_demo_path != path;
		m_fetching        = false;
		if( m_sources.m_game_root )
			m_track_files.m_game_root = m_sources.m_game_root( );
		m_replay.load( m_demo_path, robot_slot( m_robot ), m_demo_ticks, usable ? std::string{ path } : std::string{ }, m_track_files );
		m_demo_path.clear( );
	}

	void RecordedPartner::take_loaded( ) {
		if( !m_replay.take( ) ) {
			say( "The partner's demo couldn't be read, so there is no recorded partner" );
			drop( );
			unname( );
			return;
		}

		const replay_demo_t& demo = m_replay.demo( );
		console_detail( "[p2sr] recorded_partner: %s plays %s from %s's demo of %zu commands, its run from server tick %d (%s) to %d, its first command at %d, "
		                "its commands %d ticks late%s, %zu pings and taunts, %zu drops, its board time %d ticks\n",
		                m_map, m_robot == robot_t::blue ? "blue" : "orange", demo.m_runner[ 0 ] ? demo.m_runner : "a runner", demo.m_commands.size( ), demo.m_run_start,
		                demo.m_shared_timer ? "the timer's start in the other robot's demo" : demo.m_timer_start >= 0 ? "its timer's start"
		                                                                                                              : "placed by the run's time",
		                m_replay.last_command( ), demo.m_commands.front( ).m_tick, std::max( demo.m_lag, 0 ), demo.m_lag < 0 ? " (no packet tells)" : "", demo.m_signals.size( ),
		                demo.m_drops.size( ), m_demo_ticks );
		console_detail( "[p2sr] recorded_partner: its track has %zu meeting points and %zu links\n", demo.m_meetings.size( ), demo.m_links.size( ) );
		for( const track_meeting_t& meeting : demo.m_meetings )
			console_detail( "[p2sr] recorded_partner: meeting point %s: arrives at run tick %d, meets at %d%s; met by %s %s\n", meeting.m_name, meeting.m_arrive,
			                meeting.m_meet, meeting.m_placed ? " (stands in its box from its last command)" : "", meeting.m_input, meeting.m_target );
		for( const link_t& link : demo.m_links )
			console_detail( "[p2sr] recorded_partner: %s %s link: made %d, used %d, ends %d, blocks at %d (loiters from %d), lag %d (%s)\n", link_kind_name( link.m_kind ),
			                link_side_name( link.m_side ), link.m_made, link.m_used, link.m_end, link.m_block, link.m_loiter, link.m_lag,
			                link.m_gates[ 0 ].m_name[ 0 ] ? link.m_gates[ 0 ].m_name : link.m_target );
		name_partner( );
	}

	bool RecordedPartner::is_exact( ) const noexcept {
		const char* timing = m_sources.m_config->text( m_timing_setting );
		return timing && std::strcmp( timing, "strict" ) == 0;
	}

	// a link the partner stands at (#1429): once it has stood cue_after the
	// HUD says what it waits for, and when it is freed, how long it stood
	// (ours: our run's time).
	void RecordedPartner::cue_wait( std::int32_t ours ) {
		const std::vector< link_t >&       links   = m_replay.demo( ).m_links;
		const std::vector< link_state_t >& states  = m_replay.link_states( );
		const std::int32_t                 blocked = m_replay.blocked_link( );
		partner_sync::wait_t               wait{ };
		if( m_wait_link >= 0 && m_wait_link != blocked ) {
			const auto ended = static_cast< std::size_t >( m_wait_link );
			if( ended < links.size( ) && states[ ended ].m_free && sync_wait( links[ ended ], wait ) )
				sync( { partner_sync::kind_t::waited, 0, nullptr, states[ ended ].m_blocked, ours, wait } );
			m_wait_link  = -1;
			m_stand_cued = body_reason_t::none;
		}
		// a committed link that wasn't there when the partner used it: said once.
		if( m_told.size( ) != links.size( ) )
			m_told.assign( links.size( ), 0 );
		for( std::size_t index = 0; index < links.size( ); ++index ) {
			if( states[ index ].m_missed && !m_told[ index ] && sync_wait( links[ index ], wait ) ) {
				m_told[ index ] = 1;
				console_print( "[p2sr] recorded_partner: Partner didn't wait %s\n", partner_sync::waits_for( wait ) );
				sync( { partner_sync::kind_t::missed, 0, nullptr, 0, 0, wait } );
			}
		}
		if( blocked < 0 )
			return;
		m_wait_link             = blocked;
		const link_state_t& now = states[ static_cast< std::size_t >( blocked ) ];
		if( m_stand_cued != body_reason_t::none || blocked == m_cued || now.m_blocked < cue_after || !sync_wait( links[ static_cast< std::size_t >( blocked ) ], wait ) )
			return;
		m_cued = blocked;
		console_print( "[p2sr] recorded_partner: Partner waiting %s\n", partner_sync::waits_for( wait ) );
		sync( { partner_sync::kind_t::waiting, 0, nullptr, 0, 0, wait } );
	}

	// its body stands (partner_body.h), at a link or not: the HUD says why as
	// soon as it counts as a wait, and how long it stood once it goes on (a
	// link's wait is said by cue_wait).
	void RecordedPartner::cue_stand( std::int32_t ours ) {
		const body_reason_t reason = m_replay.stand( );
		if( reason == body_reason_t::none ) {
			if( m_stand_cued != body_reason_t::none )
				sync( { partner_sync::kind_t::waited, 0, nullptr, m_replay.stood( ), ours, stand_wait( m_stand_cued ) } );
			m_stand_cued = body_reason_t::none;
			return;
		}
		const std::int32_t blocked = m_replay.blocked_link( );
		const std::int32_t stood   = blocked >= 0 ? m_replay.link_states( )[ static_cast< std::size_t >( blocked ) ].m_blocked : m_replay.stood( );
		if( reason == m_stand_cued || stood < partner_sync::min_wait_ticks )
			return;
		m_stand_cued = reason;
		console_print( "[p2sr] recorded_partner: %s\n", partner_sync::stands_for( stand_wait( reason ) ) );
		partner_sync::event_t event{ partner_sync::kind_t::waiting, 0, nullptr, 0, 0, stand_wait( reason ) };
		event.m_stand = true;
		sync( event );
	}

	void RecordedPartner::body_status( char* text, std::size_t size ) const noexcept {
		if( !armed( ) || !m_replay.started( ) )
			copy_text( text, size, "none" );
		else if( m_replay.exact( ) )
			copy_text( text, size, "exact" );
		else if( m_replay.stand( ) == body_reason_t::none )
			copy_text( text, size, "on track" );
		else
			std::snprintf( text, size, "stands (%s)", body_reason_name( m_replay.stand( ) ) );
	}

	// the runner is at a meeting point before the partner: when the partner
	// gets there, counting down while it does.
	void RecordedPartner::cue_arriving( std::int32_t server_tick ) {
		std::int32_t       ticks{ };
		const std::int32_t meeting = m_replay.arriving( server_tick, ticks );
		if( meeting < 0 && m_countdown < 0 )
			return;
		if( meeting >= 0 && meeting != m_countdown ) {
			char time[ 16 ];
			display::format_time( ticks, time, sizeof( time ) );
			console_print( "[p2sr] recorded_partner: Partner in %s\n", ticks >= 0 ? time : "a while" );
		}
		m_countdown = meeting;
		sync( { partner_sync::kind_t::arriving, meeting, nullptr, ticks } );
	}

	// the runner got to the next meeting point: our run's time there against
	// the recording runner's (#1429), once a meeting point.
	void RecordedPartner::cue_meeting( const game_state_t& state, std::int32_t ours ) {
		const std::vector< track_meeting_t >& meetings = m_replay.demo( ).m_meetings;
		if( !state.m_player.m_known )
			return;
		for( std::size_t index = m_next_meeting; index < meetings.size( ); ++index ) {
			const track_meeting_t& meeting = meetings[ index ];
			if( !in_box( meeting.m_runner_box, state.m_player.m_position ) )
				continue;
			std::size_t number{ }, of{ };
			for( std::size_t other = 0; other < meetings.size( ); ++other ) {
				if( meetings[ other ].m_kind == meeting.m_kind ) {
					++of;
					number += other <= index;
				}
			}
			char name[ 24 ];
			partner_sync::meeting_label( meeting.m_kind, number, of, name, sizeof( name ) );
			const std::int32_t reference = meeting.m_runner_arrive >= 0 ? meeting.m_runner_arrive - m_replay.demo( ).m_run_start : no_time;
			console_detail( "[p2sr] recorded_partner: the runner got to %s at %d ticks into the run, the recording's at %d\n", name, ours, reference );
			sync( { partner_sync::kind_t::meeting, static_cast< std::int32_t >( index ), name, ours, reference } );
			m_next_meeting = index + 1;
			return;
		}
	}

	void RecordedPartner::savestate_done( bool load, std::size_t slot, bool ok ) {
		if( !ok || slot < 1 || slot > std::size( m_saved ) )
			return;
		clock_save_t& kept = m_saved[ slot - 1 ];
		char*         map  = m_saved_map[ slot - 1 ];
		if( !load ) {
			if( armed( ) && m_replay.ready( ) ) {
				m_replay.save_clock( kept );
				copy_text( map, max_map_name, m_map );
			} else {
				kept = { };
			}
			return;
		}
		if( armed( ) && m_replay.ready( ) && kept.m_kept && std::strcmp( map, m_map ) == 0 ) {
			m_replay.load_clock( kept );
			m_cued = m_countdown = m_wait_link = -1;
			m_stand_cued                       = body_reason_t::none;
			m_told.clear( );
			m_rewound = true;
		}
	}

	// in a session every coop map arms the partner for it (the same map, a
	// restart, keeps it); any other map ends the session.
	void RecordedPartner::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto& partner          = *static_cast< RecordedPartner* >( context );
		partner.m_left_to_menu = false;
		if( !partner.m_session )
			return;
		if( !partner_map( event.m_map ) ) {
			partner.stop( );
			return;
		}
		if( std::strcmp( event.m_map, partner.m_map ) == 0 )
			return;

		console_detail( "[p2sr] recorded_partner: the session goes on to %s\n", event.m_map );
		partner.arm_map( event.m_map );
	}

	// the level's start is the timeline's: the run's start in the demo. the
	// player takes the other robot (a map load gives the first one back).
	void RecordedPartner::on_level_start( void* context, const level_start_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) || !event.m_map || std::strcmp( event.m_map, partner.m_map ) != 0 )
			return;

		partner.m_session_started = true;
		partner.m_end_said        = false;
		partner.m_cued = partner.m_countdown = partner.m_wait_link = -1;
		partner.m_stand_cued                                       = body_reason_t::none;
		partner.m_told.clear( );
		partner.m_run_origin   = event.m_tick;
		partner.m_next_meeting = 0;
		partner.m_rewound      = false;
		partner.sync( { partner_sync::kind_t::level, 0, nullptr, 0, 0, { }, partner.m_robot == robot_t::orange } );
		if( partner.m_robot == robot_t::blue )
			partner.m_sources.m_run( partner.m_sources.m_context, "p2sr_switch_robot" );
		partner.m_replay.set_exact( partner.is_exact( ) );
		if( !partner.m_replay.start( event.m_tick ) ) {
			partner.say( "The partner can't be played in this game, so there is no recorded partner" );
			partner.stop( );
			return;
		}
		partner.name_partner( );
	}

	// the run's time is ours: it starts where our timer starts (#916).
	void RecordedPartner::on_timer_start( void* context, const cm_timer_start_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) )
			return;
		partner.m_replay.timer_started( event.m_tick );
		partner.m_run_origin = event.m_tick;
	}

	void RecordedPartner::on_mode( void* context, const mode_changed_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( event.m_mode != run_mode_t::practice )
			partner.stop( );
	}

	void RecordedPartner::on_frame( void* context, const frame_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.m_session && event.m_state )
			partner.frame( *event.m_state, event.m_frame_time );
	}

	// the chamber is done: how long the partner waited for the player,
	// when it did, if its run's end didn't say so already (the run's demo
	// goes on a little past the finish).
	void RecordedPartner::on_timer_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) && event.m_finished && !partner.m_end_said && partner.m_replay.waited( ) > 0 )
			partner.say_end( "The run is done" );
	}

	void RecordedPartner::say_end( const char* first ) {
		const std::int32_t waited = m_replay.waited( );
		if( m_end_said || waited <= 0 ) {
			say( first );
			return;
		}
		m_end_said = true;
		char time[ 32 ];
		char text[ 160 ];
		display::format_time( waited, time, sizeof( time ) );
		std::snprintf( text, sizeof( text ), "%s. The recorded partner waited %s for you", first, time );
		say( text );
	}

	bool RecordedPartner::test_hold( std::int32_t into, std::int32_t ticks ) {
		if( !armed( ) || !m_replay.ready( ) || into < 0 || ticks <= 0 ) {
			console_print( "[p2sr] recorded_partner: can't wait %d ticks at %d into its run: no partner's demo in play\n", ticks, into );
			return false;
		}
		const std::int32_t tick = m_replay.demo( ).m_run_start + into;
		m_replay.hold( tick, ticks );
		console_print( "[p2sr] recorded_partner: waits %d ticks at run tick %d (%d into the run), for a test\n", ticks, tick, into );
		return true;
	}

	// a gate the partner waits for opened in our game, or one of its run's
	// outcomes happened there (#1004).
	void RecordedPartner::on_input( void* context, const entity_input_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( !partner.armed( ) || !event.m_target_name || !event.m_class_name || !event.m_input_name )
			return;
		const char* parameter = event.m_parameter ? event.m_parameter : "";
		partner.m_replay.heard( event.m_target_name, event.m_input_name, parameter, event.m_tick );
	}

	// where the partner's portals land, to compare with the run's; the
	// player's open the portal gates it waits for (#965).
	void RecordedPartner::on_portal( void* context, const portal_placed_event_t& event ) {
		auto& partner = *static_cast< RecordedPartner* >( context );
		if( partner.armed( ) )
			partner.m_replay.portal( event );
	}

	// the menu ends a session once a level of it started (a start from a
	// map passes the menu before its own load). once per server tick the
	// partner follows its run: a skip ahead (#967) and the run's end are
	// said; a placement the game refuses ends the partner (fail closed).
	void RecordedPartner::frame( const game_state_t& state, float frame_time ) {
		if( m_session_started && !state.m_map[ 0 ] && !state.m_loading ) {
			console_detail( "[p2sr] recorded_partner: the session ended at the menu\n" );
			stop( );
			m_left_to_menu = true;
			return;
		}
		if( m_fetching )
			fetch( );
		if( m_replay.done( ) )
			take_loaded( );
		if( !armed( ) )
			return;

		if( m_sources.m_timer_ticks )
			m_replay.timer_ticks( state.m_tick, m_sources.m_timer_ticks( m_sources.m_context ) );
		const Config& config = *m_sources.m_config;
		// Partner timing, for the next level start.
		m_replay.set_exact( is_exact( ) );
		m_replay.watch( state.m_player );
		const follow_t did = m_replay.follow( state.m_tick, state.m_partner, config.toggle( m_pings_setting ) );
		if( did == follow_t::failed ) {
			say( "The game refused to place the partner on its run, so there is no recorded partner" );
			stop( );
			return;
		}
		check_view( state, m_replay.view( state.m_tick, frame_time ) );
		// our run's time, as the recording's counts from its start.
		const std::int32_t ours = state.m_tick - m_run_origin;
		if( m_rewound ) {
			m_rewound = false;
			// the meeting points the loaded clock hasn't met are to come again.
			m_next_meeting = 0;
			for( std::size_t meeting = 0; meeting < m_replay.demo( ).m_meetings.size( ); ++meeting ) {
				if( m_replay.met( meeting ) )
					m_next_meeting = meeting + 1;
			}
			sync( { partner_sync::kind_t::rewind, 0, nullptr, ours } );
		}
		cue_meeting( state, ours );
		cue_wait( ours );
		cue_stand( ours );
		cue_arriving( state.m_tick );
		if( did == follow_t::ended ) {
			say_end( "The recorded partner's run has ended" );
			report_view( );
		} else if( did == follow_t::caught_up ) {
			console_print( "[p2sr] recorded_partner: Partner caught up\n" );
			sync( { partner_sync::kind_t::caught_up } );
		}
	}

	// test mode (#931), once a server tick while the run plays: the
	// partner's view on the server (its newest command's) and as the server
	// sent it, against the run's at the partner's tick; the client's own
	// view of it against the run's where the client draws it.
	void RecordedPartner::check_view( const game_state_t& state, double drawn ) {
		if( !m_sources.m_client_view || drawn < 0.0 || state.m_tick == m_view_checked )
			return;
		m_view_checked                 = state.m_tick;
		const replay_demo_t& demo      = m_replay.demo( );
		const std::int32_t   player    = slot( );
		const double         player_at = static_cast< double >( m_replay.player_tick( state.m_tick ) );
		vector_t             angles{ };
		if( state.m_partner.m_known )
			recorded_partner::check_view( m_views[ 0 ], demo, state.m_partner.m_angles, player_at );
		if( m_sources.m_client_view( m_sources.m_context, player, angles ) )
			recorded_partner::check_view( m_views[ 1 ], demo, angles, drawn );
		if( m_sources.m_sent_eye_angles && m_sources.m_sent_eye_angles( m_sources.m_context, player, angles ) )
			recorded_partner::check_view( m_views[ 2 ], demo, angles, player_at );
	}

	// the checks' lines, once.
	void RecordedPartner::report_view( ) {
		if( m_view_checked < 0 )
			return;
		print_view_check( "recorded_partner", "its view on the server", m_views[ 0 ] );
		print_view_check( "recorded_partner", "the client's view of it", m_views[ 1 ] );
		print_view_check( "recorded_partner", "the eye angles the server sent for it", m_views[ 2 ] );
		m_view_checked = -1;
		for( view_check_t& check : m_views )
			check = view_check_t{ };
	}
}
