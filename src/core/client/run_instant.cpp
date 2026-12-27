#include "run_part.h"

#include "console.h"
#include "coop_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "loading_part.h"
#include "part_callbacks.h"
#include "practice/practice.h"
#include "savestates/savestates.h"
#include "tools_part.h"
#include "ui.h"

// instant restarts: the savestates of a level's start, and what else they ask of the client.
namespace p2sr {

	namespace {
		// no takeover is on while a landing is kept, so its lead-in's slot is free.
		constexpr std::size_t start_slot( instant_restart::start_t start ) noexcept {
			return start == instant_restart::start_t::landing ? savestates::lead_in_slot : savestates::level_start_slot;
		}
	}

	void RunPart::install_instant_restart( ) {
		const bool installed = m_instant_restart.install( instant_restart_sources( ) );

		m_client->require( feature_t::instant_restart, installed,
		                   "instant_restart unavailable: its setting or listeners couldn't be added" );
	}

	instant_restart::sources_t RunPart::instant_restart_sources( ) {
		instant_restart::sources_t sources{ };
		sources.m_context = m_client;
		sources.m_events  = &m_client->events( );
		sources.m_config  = &m_client->config( );
		sources.m_state   = &m_client->game_state( );

		// the savestates.
		sources.m_works = run_callback< &RunPart::restarts_instantly >;
		sources.m_kept  = run_callback< &RunPart::start_kept >;
		sources.m_drop  = []( void*, instant_restart::start_t start ) { savestates::drop( start_slot( start ) ); };
		sources.m_save  = run_callback< &RunPart::save_start >;
		sources.m_load  = run_callback< &RunPart::load_start >;

		// the level while it is made, and the player in it.
		sources.m_hold         = engine_callback< &EngineBridge::start_hold, &StartHold::hold >;
		sources.m_hold_until   = engine_callback< &EngineBridge::start_hold, &StartHold::hold_until >;
		sources.m_let_go       = engine_callback< &EngineBridge::start_hold, &StartHold::let_go >;
		sources.m_fresh        = engine_callback< &EngineBridge::fresh_level >;
		sources.m_run_start    = engine_callback< &EngineBridge::run_start >;
		sources.m_run_waits    = engine_callback< &EngineBridge::run_start_waits >;
		sources.m_player       = run_callback< &RunPart::own_player >;
		sources.m_spawn_tick   = engine_callback< &EngineBridge::start_hold, &StartHold::spawn_tick >;
		sources.m_noclip       = tools_part_callback< &ToolsPart::m_practice_tools, &practice::Practice::noclipping >;
		sources.m_view         = engine_callback< &EngineBridge::client_view >;
		sources.m_set_view     = engine_callback< &EngineBridge::set_view_angles >;
		sources.m_set_commands = engine_callback< &EngineBridge::set_command_source >;

		// what the player sees of it.
		sources.m_run          = member_callback< &Client::run_command >;
		sources.m_fade_sound   = loading_callback< &LoadingPart::fade_sound >;
		sources.m_fade_in      = member_callback< &Client::ui, &Ui::fade_in_picture >;
		sources.m_hold_picture = member_callback< &Client::ui, &Ui::hold_picture >;
		sources.m_notice       = &show_toast< toast_t::warning >;

		return sources;
	}

	// in practice, with nobody online, in a game with instant savestates. not during a takeover, whose run plays from
	// the level's very start.
	bool RunPart::restarts_instantly( ) const {
		if( m_takeover.on( ) )
			return false;

		// a full run's hub has to load again: that load is a visit of its own.
		if( m_client->coop( ).m_partner_session.in_hub( ) )
			return false;

		const game_state_t& state   = m_client->game_state( );
		const bool          offline = state.m_coop_role == coop_role_t::none || state.m_splitscreen;

		return offline && !state.m_demo_playback && m_client->feature_active( feature_t::instant_restart ) &&
		       !m_client->tools( ).instant_problem( );
	}

	// a takeover goes back to its lead-in, anything else to the level's start. false when the level has to load.
	bool RunPart::restart_at_once( ) {
		return m_takeover.on( ) ? m_takeover.retry( ) : m_instant_restart.restart( );
	}

	// a recorded partner that is the first player leaves the person the second, and a takeover of both robots the one
	// they started it with.
	std::int32_t RunPart::own_player( ) const {
		if( const std::int32_t taken = m_takeover.own_slot( ); taken >= 0 )
			return taken;

		return m_client->coop( ).m_recorded_partner.slot( ) == 0 ? 1 : 0;
	}

	bool RunPart::start_kept( instant_restart::start_t start ) const {
		return m_client->game( ).m_engine.savestate_saved( start_slot( start ) );
	}

	bool RunPart::save_start( instant_restart::start_t start ) {
		GamePart&  game = m_client->game( );
		const auto done = run_callback< &RunPart::start_done >;

		if( !game.m_engine.request_savestate( savestate_op_t::save, start_slot( start ), done, m_client ) )
			return false;

		// the multicore fix leaves the render mode alone until it is done.
		game.m_fixes.hold_render_threading( true );
		return true;
	}

	bool RunPart::load_start( instant_restart::start_t start ) {
		GamePart&  game = m_client->game( );
		const auto done = run_callback< &RunPart::start_done >;

		if( !game.m_engine.request_restart( start_slot( start ), done, m_client ) )
			return false;

		// the snap for the level's start is set before the player is there, as in a real restart.
		m_client->tools( ).m_viewsnaps.level_loads( );
		m_client->coop( ).m_robot_switch.level_restarts( );

		game.m_fixes.hold_render_threading( true );
		return true;
	}

	void RunPart::start_done( const savestate_done_t& result ) {
		const bool loaded  = result.m_op == savestate_op_t::load;
		const bool landing = result.m_slot == start_slot( instant_restart::start_t::landing );

		m_client->tools( ).savestate_ran( loaded && result.m_worked );

		if( result.m_worked )
			console_detail( "[p2sr] instant restart: the level's %s %s in %.0f ms (%u MB)\n",
			                landing ? "landing" : "arrival", loaded ? "loaded" : "was kept", result.m_ms,
			                static_cast< unsigned >( result.m_bytes >> 20 ) );

		if( result.m_level_gone )
			m_instant_restart.left( );
		else if( loaded )
			m_instant_restart.loaded( result.m_worked, result.m_error );
		else
			m_instant_restart.saved( result.m_worked, result.m_error );
	}
}
