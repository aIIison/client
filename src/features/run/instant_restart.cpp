#include "run/instant_restart.h"

#include "console.h"
#include "find_or_add.h"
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
	}

	// ---- set-up ---------------------------------------------------------------------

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

		if( m_step == step_t::making )
			end_making( );

		m_sources.m_events->remove_listeners( this );
		m_installed = false;
	}

	// ---- the restart ----------------------------------------------------------------

	bool InstantRestart::works( ) const {
		return m_installed && m_sources.m_works( m_sources.m_context );
	}

	// where the player lands with the lead chosen now, in ticks after the spawn. in coop that is the run's
	// start, shortly before the robots drop.
	std::int32_t InstantRestart::landing( ) const {
		if( m_sources.m_state->m_coop_role != coop_role_t::none )
			return m_moment.run_ticks( );

		const float        seconds = m_sources.m_config->decimal( m_lead_setting );
		const std::int32_t lead    = restart::margin_ticks( seconds, m_sources.m_state->m_interval_per_tick );

		return landing_ticks( m_moment.ticks( ), lead );
	}

	// another partner's run, or none any more, starts the level at another time.
	bool InstantRestart::moment_known( ) const {
		return m_moment.known( ) && m_run_start == m_sources.m_run_start( m_sources.m_context );
	}

	bool InstantRestart::start_kept( ) const {
		return moment_known( ) && m_landing == landing( ) && m_sources.m_kept( m_sources.m_context );
	}

	bool InstantRestart::restart( ) {
		if( !works( ) )
			return false;

		m_asked = std::chrono::steady_clock::now( );

		if( start_kept( ) && m_sources.m_load( m_sources.m_context ) ) {
			m_step = step_t::loading;
			return true;
		}

		m_restarting = true;
		return false;
	}

	void InstantRestart::loaded( bool worked, const char* why ) {
		m_step = step_t::idle;

		if( !worked ) {
			console_detail( "[p2sr] instant restart: %s, so the level loads\n", why );
			forget( );
			load_level( );

			return;
		}

		// cut to the start: the picture and the sound come in softly.
		m_sources.m_fade_in( m_sources.m_context );
		m_sources.m_run( m_sources.m_context, unmute_command );

		m_landed = true;
		m_sources.m_let_go( m_sources.m_context );
	}

	void InstantRestart::left( ) {
		if( m_step == step_t::making )
			end_making( );

		m_step       = step_t::idle;
		m_restarting = false;
		forget( );
	}

	void InstantRestart::player_placed( ) {
		if( m_moment.watching( ) )
			stop_watching( );
	}

	void InstantRestart::forget( ) {
		m_landing = none;

		if( m_installed )
			m_sources.m_drop( m_sources.m_context );
	}

	// the key always restarts.
	void InstantRestart::load_level( ) {
		m_restarting = true;
		m_sources.m_run( m_sources.m_context, restart::level_command( *m_sources.m_state ) );
	}

	// ---- the events -----------------------------------------------------------------

	void InstantRestart::on_map_loaded( const map_loaded_event_t& event ) {
		// another map has a start of its own.
		if( std::strcmp( m_map, event.m_map ) != 0 ) {
			copy_text( m_map, event.m_map );
			m_moment.forget( );
			m_refused    = false;
			m_restarting = false;
		}

		if( m_restarting && moment_known( ) && !m_refused && works( ) )
			begin_making( );
	}

	void InstantRestart::on_level_start( const level_start_event_t& event ) {
		const bool restarting = std::exchange( m_restarting, false );

		if( std::exchange( m_landed, false ) ) {
			print_landing( event.m_tick );
			return;
		}

		// out of challenge mode a level may also start from a save, anywhere in the map.
		const bool from_start = restarting || m_sources.m_state->m_challenge_mode;
		if( from_start && !moment_known( ) && works( ) )
			watch_start( );
	}

	void InstantRestart::print_landing( std::int32_t tick ) const {
		using milliseconds_t = std::chrono::duration< double, std::milli >;

		const milliseconds_t took    = std::chrono::steady_clock::now( ) - m_asked;
		const float          seconds = static_cast< float >( m_go_tick - tick ) * m_sources.m_state->m_interval_per_tick;

		console_detail( "[p2sr] instant restart: at the start after %.0f ms, %.2f s before you can go\n", took.count( ),
		                static_cast< double >( seconds ) );
	}

	void InstantRestart::on_level_end( const level_end_event_t& ) {
		stop_watching( );

		if( m_step == step_t::making )
			end_making( );

		// the level goes for good, unless its kept start is on the way. a later load of the map starts anew: in or out
		// of challenge mode it is another level.
		if( m_step == step_t::idle )
			forget( );
	}

	// three branches while there is nothing to do.
	void InstantRestart::on_frame( const frame_event_t& event ) {
		if( m_step == step_t::making )
			make( event );

		// switched off, or Run mode: the memory is of no use any more.
		if( m_landing != none && m_step == step_t::idle && !works( ) )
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

	// ---- when the player can go -----------------------------------------------------

	void InstantRestart::watch_start( ) {
		m_moment.forget( );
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
		m_moment.run_started( event.m_tick );
	}

	// the drop follows the run's start: not if the partner changed since the level started.
	void InstantRestart::on_spawn( const player_spawn_event_t& event ) {
		if( m_run_start == m_sources.m_run_start( m_sources.m_context ) )
			m_moment.drop( event.m_tick );
	}

	// ---- keeping a start ------------------------------------------------------------

	// the level loaded: nobody hears it start, and the player's keys do nothing, until its start is kept.
	void InstantRestart::begin_making( ) {
		m_step      = step_t::making;
		m_player    = m_sources.m_player( m_sources.m_context );
		m_requested = false;
		m_arrived   = false;
		m_waited    = 0.0f;
		m_angles    = { };

		m_sources.m_hold( m_sources.m_context );
		m_sources.m_set_commands( m_sources.m_context, m_player, &stand_still, this );
		m_sources.m_run( m_sources.m_context, mute_command );
	}

	void InstantRestart::make( const frame_event_t& event ) {
		// Run mode came meanwhile: its attempt starts with a level of its own.
		if( !works( ) ) {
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

		// asked for at once, as it takes a few frames before it can run: they pass before the player arrives.
		if( !std::exchange( m_requested, true ) && !m_sources.m_save( m_sources.m_context ) ) {
			give_up( "a savestate is being saved or loaded" );
			return;
		}

		if( !m_arrived && event.m_state->m_player.m_known )
			player_arrived( );

		// the mouse moves the view under the loading screen too.
		if( m_arrived )
			m_sources.m_set_view( m_sources.m_context, m_player, m_angles );
	}

	// the first frame with the player: from here the time to the landing is known.
	void InstantRestart::player_arrived( ) {
		const std::int32_t spawn_tick = m_sources.m_spawn_tick( m_sources.m_context );

		m_arrived = true;
		m_sources.m_view( m_sources.m_context, m_player, m_angles );

		m_landing = landing( );
		m_go_tick = spawn_tick + m_moment.ticks( );
		m_sources.m_hold_until( m_sources.m_context, spawn_tick + m_landing );
	}

	void InstantRestart::saved( bool worked, const char* why ) {
		// it came too late, for a start that was given up.
		if( m_step != step_t::making ) {
			forget( );
			return;
		}

		if( worked ) {
			m_landed = true;
			end_making( );
		}
		else if( works( ) ) {
			give_up( why );
		}
	}

	// the player gets the controls, and the level starts for everyone.
	void InstantRestart::end_making( ) {
		m_step = step_t::idle;
		m_sources.m_set_commands( m_sources.m_context, m_player, nullptr, nullptr );
		m_sources.m_run( m_sources.m_context, unmute_command );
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

	bool InstantRestart::stand_still( void* context, std::int32_t, player_command_t& command ) {
		command.m_angles = static_cast< const InstantRestart* >( context )->m_angles;
		return true;
	}
}
