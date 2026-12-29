#include "run/instant_restart.h"

#include "console.h"
#include "find_or_add.h"
#include "recorded_partner/recorded_partner.h"
#include "run/restart.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <utility>

namespace p2sr::instant_restart {
	namespace {
		// percent, hold, out and in: silent while a start is made, and softly back after it or a load.
		constexpr const char* mute_command{ "soundfade 100 10 0 0" };
		constexpr const char* unmute_command{ "soundfade 100 0 0 0.2" };

		// the longest a level's start is held: its savestate should be made long before.
		constexpr float max_wait_seconds{ 10.0f };

		// a landing this soon after the arrival is no savestate of its own: the player waits those ticks longer.
		constexpr std::int32_t soon_ticks{ 4 };
	}

	// -- set-up --

	InstantRestart::InstantRestart( )
	    : Feature{ "instant_restart",
	               "restart from a savestate of the level's start instead of loading the level, in a game with instant "
	               "savestates" } {
		practice_only( );

		// auto-restart asks for one in the frame it falls behind.
		after< restart::Restart >( );

		// a recorded partner hears of a level's start first, so it is there to be put into the start's savestate.
		after< recorded_partner::RecordedPartner >( );
	}

	InstantRestart::~InstantRestart( ) {
		remove( );
	}

	bool InstantRestart::install( const sources_t& sources ) {
		if( m_installed )
			return false;

		m_sources   = sources;
		m_installed = true;

		// the time the player lands before they can go. the longest start of a chamber is 13 s.
		setting_info_t lead{ };
		lead.m_name        = lead_setting;
		lead.m_owner       = "client";
		lead.m_section     = "Practice";
		lead.m_label       = "Wait after a restart";
		lead.m_description = "An instant restart puts you this many seconds before the door or elevator lets you go.";
		lead.m_type        = setting_type_t::decimal;
		lead.m_default     = 3.0;
		lead.m_minimum     = 0.0;
		lead.m_maximum     = 15.0;
		m_lead_setting     = find_or_add( *sources.m_config, lead );

		// the entity inputs and the spawns are only heard while a start is watched.
		Events&    events = *sources.m_events;
		const bool added =
		    events.add_listener< map_loaded_event_t >( member_callback< &InstantRestart::on_map_loaded >, this ) &&
		    events.add_listener< level_start_event_t >( member_callback< &InstantRestart::on_level_start >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &InstantRestart::on_level_end >, this ) &&
		    events.add_listener< frame_event_t >( member_callback< &InstantRestart::on_frame >, this );

		if( added && m_lead_setting != invalid_setting )
			return true;

		remove( );
		return false;
	}

	void InstantRestart::remove( ) {
		if( !m_installed )
			return;

		if( making( ) )
			end_making( );

		m_sources.m_events->remove_listeners( this );
		m_installed = false;
	}

	// -- the restart --

	bool InstantRestart::can_restart( ) const {
		return m_installed && m_sources.m_works( m_sources.m_context );
	}

	// where the player lands with the lead chosen now, in ticks after the spawn. in coop that is the drop, with the
	// run's timer already going.
	std::int32_t InstantRestart::landing( ) const {
		if( m_sources.m_state->m_coop_role != coop_role_t::none )
			return m_moment.ticks( );

		const float        seconds = m_sources.m_config->decimal( m_lead_setting );
		const std::int32_t lead    = restart::margin_ticks( seconds, m_sources.m_state->m_interval_per_tick );

		return landing_ticks( m_moment.ticks( ), lead );
	}

	// another partner's run, or none any more, starts the level at another time.
	bool InstantRestart::moment_known( ) const {
		return m_moment.known( ) && m_run_start == m_sources.m_run_start( m_sources.m_context );
	}

	bool InstantRestart::lands_later( ) const {
		return moment_known( ) && landing( ) > soon_ticks;
	}

	bool InstantRestart::landing_kept( ) const {
		return lands_later( ) && m_landing == landing( ) && m_sources.m_kept( m_sources.m_context, start_t::landing );
	}

	// another partner's run starts at another time: that is still to come, unless the run had started before.
	bool InstantRestart::arrival_kept( ) const {
		const bool same_run = m_arrival_run_start == m_sources.m_run_start( m_sources.m_context );

		return m_has_arrival && ( same_run || m_run_later ) &&
		       m_sources.m_kept( m_sources.m_context, start_t::arrival );
	}

	bool InstantRestart::restart( ) {
		if( !can_restart( ) )
			return false;

		m_asked = std::chrono::steady_clock::now( );

		if( load_start( ) ) {
			m_step = step_t::loading;
			return true;
		}

		m_restarting = true;
		return false;
	}

	bool InstantRestart::load_start( ) {
		const bool lands = landing_kept( );
		if( !lands && !arrival_kept( ) )
			return false;

		// a landing that is out of date goes while the level that may come from it still runs.
		if( !lands )
			drop_landing( );

		m_loads = lands ? start_t::landing : start_t::arrival;
		return m_sources.m_load( m_sources.m_context, m_loads );
	}

	void InstantRestart::loaded( bool worked, const char* why ) {
		m_step = step_t::idle;

		if( !worked ) {
			console_detail( "[p2sr] instant restart: %s, so the level loads\n", why );
			forget( );
			load_level( );

			return;
		}

		// cut to the start: the picture comes in softly.
		m_sources.m_fade_in( m_sources.m_context );

		// the player lands later: the arrival stays on screen until then.
		if( m_loads == start_t::arrival && lands_later( ) ) {
			m_sources.m_hold_picture( m_sources.m_context, true );
			hold_player( );
			make_landing( );

			return;
		}

		// so does the sound.
		m_sources.m_fade_sound( m_sources.m_context, unmute_command );

		m_restarted = true;
		m_sources.m_let_go( m_sources.m_context );
	}

	void InstantRestart::left( ) {
		if( making( ) )
			end_making( );

		m_step       = step_t::idle;
		m_restarting = false;
		m_restarted  = false;
		forget( );
	}

	void InstantRestart::player_placed( ) {
		if( m_moment.watching( ) )
			stop_watching( );
	}

	void InstantRestart::forget( ) {
		if( !m_installed )
			return;

		m_has_arrival = false;
		m_sources.m_drop( m_sources.m_context, start_t::arrival );
		drop_landing( );
	}

	void InstantRestart::drop_landing( ) {
		m_landing = none;
		m_sources.m_drop( m_sources.m_context, start_t::landing );
	}

	// the key always restarts.
	void InstantRestart::load_level( ) {
		m_restarting = true;
		m_sources.m_run( m_sources.m_context, restart::level_command( *m_sources.m_state ) );
	}

	// -- the events --

	void InstantRestart::on_map_loaded( const map_loaded_event_t& event ) {
		// another map has a start of its own.
		if( std::strcmp( m_map, event.m_map ) != 0 ) {
			copy_text( m_map, event.m_map );
			m_moment.forget( );
			m_refused    = false;
			m_restarting = false;
			m_run_later  = false;
		}

		// out of challenge mode a level may also start from a save, anywhere in the map.
		m_from_start = m_restarting || m_sources.m_state->m_challenge_mode || m_sources.m_fresh( m_sources.m_context );

		if( m_from_start && !m_refused && can_restart( ) )
			begin_making( );
	}

	void InstantRestart::on_level_start( const level_start_event_t& event ) {
		m_restarting  = false;
		m_level_start = event.m_tick;

		if( std::exchange( m_restarted, false ) )
			print_restart( event.m_tick );

		if( m_from_start && !moment_known( ) && can_restart( ) )
			watch_start( );
	}

	void InstantRestart::print_restart( std::int32_t tick ) const {
		using milliseconds_t = std::chrono::duration< double, std::milli >;

		const milliseconds_t took = std::chrono::steady_clock::now( ) - m_asked;

		if( !moment_known( ) ) {
			console_detail( "[p2sr] instant restart: at the start after %.0f ms\n", took.count( ) );
			return;
		}

		const std::int32_t go_tick = m_sources.m_spawn_tick( m_sources.m_context ) + m_moment.ticks( );
		const float        seconds = static_cast< float >( go_tick - tick ) * m_sources.m_state->m_interval_per_tick;

		console_detail( "[p2sr] instant restart: at the start after %.0f ms, %.2f s before you can go\n", took.count( ),
		                static_cast< double >( seconds ) );
	}

	void InstantRestart::on_level_end( const level_end_event_t& ) {
		stop_watching( );

		if( making( ) )
			end_making( );

		// the level goes for good, unless its kept start is on the way. a later load of the map starts anew: in or out
		// of challenge mode it is another level.
		if( m_step == step_t::idle && m_has_arrival )
			forget( );
	}

	// three branches while there is nothing to do.
	void InstantRestart::on_frame( const frame_event_t& event ) {
		if( making( ) )
			make( event );

		// switched off, or Run mode: the memory is of no use any more.
		if( m_has_arrival && m_step == step_t::idle && !can_restart( ) )
			forget( );

		if( !m_moment.watching( ) )
			return;

		// flying out of an elevator is no walk.
		if( m_sources.m_noclip( m_sources.m_context ) ) {
			stop_watching( );
			return;
		}

		m_moment.frame( event.m_state->m_player, m_sources.m_spawn_tick( m_sources.m_context ) );
		if( !m_moment.watching( ) )
			stop_watching( );
	}

	// -- when the player can go --

	void InstantRestart::watch_start( ) {
		// what was known, and the landing made for it, is another run's.
		m_moment.forget( );
		drop_landing( );
		m_run_start = m_sources.m_run_start( m_sources.m_context );

		Events&    events = *m_sources.m_events;
		const bool heard =
		    events.add_listener< entity_input_event_t >( member_callback< &InstantRestart::on_input >, this ) &&
		    events.add_listener< cm_timer_start_event_t >( member_callback< &InstantRestart::on_run_start >, this ) &&
		    events.add_listener< player_spawn_event_t >( member_callback< &InstantRestart::on_spawn >, this );

		if( !heard ) {
			stop_watching( );
			return;
		}

		m_moment.watch( m_sources.m_state->m_coop_role != coop_role_t::none );
	}

	void InstantRestart::stop_watching( ) {
		m_moment.stop( );

		Events& events = *m_sources.m_events;
		events.remove_listener< entity_input_event_t >( member_callback< &InstantRestart::on_input >, this );
		events.remove_listener< cm_timer_start_event_t >( member_callback< &InstantRestart::on_run_start >, this );
		events.remove_listener< player_spawn_event_t >( member_callback< &InstantRestart::on_spawn >, this );
	}

	void InstantRestart::on_input( const entity_input_event_t& event ) {
		m_moment.input( event );
	}

	void InstantRestart::on_run_start( const cm_timer_start_event_t& event ) {
		if( event.m_tick > m_level_start )
			m_run_later = true;
	}

	// the drop follows the run's start: not if the partner changed since the level started.
	void InstantRestart::on_spawn( const player_spawn_event_t& event ) {
		if( m_run_start == m_sources.m_run_start( m_sources.m_context ) )
			m_moment.drop( event.m_tick );
	}

	// -- keeping a start --

	bool InstantRestart::making( ) const noexcept {
		return m_step == step_t::arriving || m_step == step_t::landing;
	}

	// the player's keys do nothing, and nothing is heard.
	void InstantRestart::hold_player( ) {
		m_player  = m_sources.m_player( m_sources.m_context );
		m_arrived = false;
		m_waited  = 0.0f;
		m_angles  = { };

		m_sources.m_set_commands( m_sources.m_context, m_player, member_callback< &InstantRestart::stand_still >, this );
		m_sources.m_fade_sound( m_sources.m_context, mute_command );
	}

	// the level loaded: nobody hears it start until its start is kept. that is asked for at once: from the level's first
	// frame on the game then goes no further than the player's arrival.
	void InstantRestart::begin_making( ) {
		m_step = step_t::arriving;
		m_sources.m_hold( m_sources.m_context );
		hold_player( );

		if( !m_sources.m_save( m_sources.m_context, start_t::arrival ) )
			give_up( "a savestate is being saved or loaded" );
	}

	void InstantRestart::make( const frame_event_t& event ) {
		// Run mode came meanwhile: its attempt starts with a level of its own.
		if( !can_restart( ) ) {
			abandon( );
			load_level( );

			return;
		}

		if( !event.m_state->m_paused )
			m_waited += event.m_frame_time;

		if( m_waited > max_wait_seconds ) {
			give_up( "it took too long" );
			return;
		}

		if( !m_arrived && event.m_state->m_player.m_known )
			player_arrived( );

		// the mouse moves the view under the loading screen too.
		if( m_arrived )
			m_sources.m_set_view( m_sources.m_context, m_player, m_angles );
	}

	// the first frame with the player.
	void InstantRestart::player_arrived( ) {
		m_arrived = true;
		m_sources.m_view( m_sources.m_context, m_player, m_angles );
	}

	void InstantRestart::saved( bool worked, const char* why ) {
		// it came too late, for a start that was given up.
		if( !making( ) ) {
			forget( );
			return;
		}

		if( m_step == step_t::landing )
			landed( worked );
		else if( worked )
			arrived( );
		else if( can_restart( ) )
			give_up( why );
	}

	// the arrival is kept.
	void InstantRestart::arrived( ) {
		m_has_arrival       = true;
		m_arrival_run_start = m_sources.m_run_start( m_sources.m_context );

		if( m_sources.m_run_waits( m_sources.m_context ) )
			m_run_later = true;

		// a restart's level goes on to where the player lands.
		if( m_restarting && lands_later( ) ) {
			make_landing( );
			return;
		}

		m_restarted = m_restarting;
		end_making( );
	}

	// from the arrival on, faster, until the player lands.
	void InstantRestart::make_landing( ) {
		m_step    = step_t::landing;
		m_landing = landing( );

		const std::int32_t spawn_tick = m_sources.m_spawn_tick( m_sources.m_context );
		m_sources.m_hold_until( m_sources.m_context, spawn_tick + m_landing );

		if( !m_sources.m_save( m_sources.m_context, start_t::landing ) )
			landed( false );
	}

	// the player is there. where it wasn't kept, the next restart comes from the arrival again.
	void InstantRestart::landed( bool kept ) {
		if( !kept )
			drop_landing( );

		m_restarted = true;
		end_making( );
	}

	// the player gets the controls, and the level starts for everyone.
	void InstantRestart::end_making( ) {
		m_step = step_t::idle;
		m_sources.m_set_commands( m_sources.m_context, m_player, nullptr, nullptr );
		m_sources.m_fade_sound( m_sources.m_context, unmute_command );
		m_sources.m_hold_picture( m_sources.m_context, false );
		m_sources.m_let_go( m_sources.m_context );
	}

	void InstantRestart::abandon( ) {
		forget( );
		end_making( );
	}

	// said once on a map: its restarts load the level.
	void InstantRestart::give_up( const char* why ) {
		m_refused = true;
		abandon( );

		char text[ 256 ];
		std::snprintf( text, sizeof( text ), "Restarts load the level here: %s", why );
		m_sources.m_notice( m_sources.m_context, text );
		console_detail( "[p2sr] %s\n", text );
	}

	bool InstantRestart::stand_still( std::int32_t, player_command_t& command ) const {
		command.m_angles = m_angles;
		return true;
	}
}
