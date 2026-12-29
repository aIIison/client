#include "run/instant_restart.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "console.h"
#include "coop/robot_switch.h"
#include "fps/multicore.h"
#include "loading/startup_film_client.h"
#include "partner_session/partner_session.h"
#include "practice/practice.h"
#include "practice/practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "report.h"
#include "savestates/savestates.h"
#include "takeover/takeover.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"

// what instant restarts ask of the client: the savestates of a level's start, the player and the picture.
namespace p2sr::instant_restart {
	namespace {
		// no takeover is on while a landing is kept, so its lead-in's slot is free.
		constexpr std::size_t start_slot( start_t start ) noexcept {
			return start == start_t::landing ? savestates::lead_in_slot : savestates::level_start_slot;
		}

		void drop_start( void*, start_t start ) {
			savestates::drop( start_slot( start ) );
		}
	}

	void InstantRestart::install( ) {
		sources_t sources{ };
		sources.m_context = &client( );
		sources.m_events  = &events( );
		sources.m_config  = &config( );
		sources.m_state   = &client( ).game_state( );

		// the savestates.
		sources.m_works = component_callback< &InstantRestart::restarts_here >;
		sources.m_kept  = component_callback< &InstantRestart::start_kept >;
		sources.m_drop  = &drop_start;
		sources.m_save  = component_callback< &InstantRestart::save_start >;
		sources.m_load  = component_callback< &InstantRestart::bring_start >;

		// the level while it is made, and the player in it.
		sources.m_hold         = engine_callback< &EngineBridge::start_hold, &StartHold::hold >;
		sources.m_hold_until   = engine_callback< &EngineBridge::start_hold, &StartHold::hold_until >;
		sources.m_let_go       = engine_callback< &EngineBridge::start_hold, &StartHold::let_go >;
		sources.m_fresh        = engine_callback< &EngineBridge::fresh_level >;
		sources.m_run_start    = engine_callback< &EngineBridge::run_start >;
		sources.m_run_waits    = engine_callback< &EngineBridge::run_start_waits >;
		sources.m_player       = component_callback< &InstantRestart::own_player >;
		sources.m_spawn_tick   = engine_callback< &EngineBridge::start_hold, &StartHold::spawn_tick >;
		sources.m_noclip       = component_callback< &practice::Practice::noclipping >;
		sources.m_view         = engine_callback< &EngineBridge::client_view >;
		sources.m_set_view     = engine_callback< &EngineBridge::set_view_angles >;
		sources.m_set_commands = engine_callback< &EngineBridge::set_command_source >;

		// what the player sees of it.
		sources.m_run          = member_callback< &Client::run_command >;
		sources.m_fade_sound   = component_callback< &startup_film::StartupFilm::fade_sound >;
		sources.m_fade_in      = member_callback< &Client::ui, &Ui::fade_in_picture >;
		sources.m_hold_picture = member_callback< &Client::ui, &Ui::hold_picture >;
		sources.m_notice       = &show_toast< toast_t::warning >;

		if( !install( sources ) )
			fail( "its setting or listeners couldn't be added" );
	}

	// in practice, with nobody online, in a game with instant savestates. not during a takeover, whose run plays from
	// the level's very start.
	bool InstantRestart::restarts_here( ) const {
		return fits_here( ) && on( ) && !get< practice::Savestates >( ).instant_problem( );
	}

	bool InstantRestart::fits_here( ) const {
		if( get< takeover::Takeover >( ).running( ) )
			return false;

		// a full run's hub has to load again: that load is a visit of its own.
		if( get< partner_session::PartnerSession >( ).in_hub( ) )
			return false;

		const game_state_t& state   = client( ).game_state( );
		const bool          offline = state.m_coop_role == coop_role_t::none || state.m_splitscreen;

		return offline && !state.m_demo_playback;
	}

	// what the Restart key would do now, or does.
	void InstantRestart::report( Report& report ) const {
		const bool  landing_ready = m_installed && landing_kept( );
		const bool  arrival_ready = m_installed && arrival_kept( );
		const char* word          = "loads_level";

		if( !on( ) )
			word = state_word( );
		else if( m_step == step_t::loading )
			word = "loading_start";
		else if( making( ) )
			word = "keeping_start";
		else if( !fits_here( ) || !game( ).instant_savestates( ) )
			word = "inhibited";
		else if( landing_ready || arrival_ready )
			word = "armed";

		// the kept landing is the later one, and the first that is taken.
		const char* start = arrival_ready ? "arrival" : "none";

		if( landing_ready )
			start = m_sources.m_state->m_coop_role == coop_role_t::none ? "landing" : "coop_drop";

		report.state( "instant_restart", word );
		report.value( "start", start );
		report.value( "landing_ticks", m_landing );
		report.value( "lead_seconds", m_installed ? static_cast< double >( config( ).decimal( m_lead_setting ) ) : 0.0 );
		report.value( "refused", m_refused );
	}

	// a recorded partner that is the first player leaves the person the second, and a takeover of both robots the one
	// they started it with.
	std::int32_t InstantRestart::own_player( ) const {
		if( const std::int32_t taken = get< takeover::Takeover >( ).own_slot( ); taken >= 0 )
			return taken;

		return get< recorded_partner::RecordedPartner >( ).slot( ) == 0 ? 1 : 0;
	}

	bool InstantRestart::start_kept( start_t start ) const {
		return game( ).savestate_saved( start_slot( start ) );
	}

	bool InstantRestart::save_start( start_t start ) {
		const auto done = component_callback< &InstantRestart::start_done >;

		if( !game( ).request_savestate( savestate_op_t::save, start_slot( start ), done, &client( ) ) )
			return false;

		// the multicore fix leaves the render mode alone until it is done.
		get< Multicore >( ).hold( true );
		return true;
	}

	bool InstantRestart::bring_start( start_t start ) {
		const auto done = component_callback< &InstantRestart::start_done >;

		if( !game( ).request_restart( start_slot( start ), done, &client( ) ) )
			return false;

		// the snap for the level's start is set before the player is there, as in a real restart.
		get< viewsnaps::Viewsnaps >( ).level_loads( );
		get< coop::RobotSwitch >( ).level_restarts( );

		get< Multicore >( ).hold( true );
		return true;
	}

	void InstantRestart::start_done( const savestate_done_t& result ) {
		const bool loaded_one = result.m_op == savestate_op_t::load;
		const bool landing    = result.m_slot == start_slot( start_t::landing );

		get< practice::Savestates >( ).savestate_ran( loaded_one && result.m_worked );

		if( result.m_worked )
			console_detail( "[p2sr] instant restart: the level's %s %s in %.0f ms (%u MB)\n",
			                landing ? "landing" : "arrival", loaded_one ? "loaded" : "was kept", result.m_ms,
			                static_cast< unsigned >( result.m_bytes >> 20 ) );

		if( result.m_level_gone )
			left( );
		else if( loaded_one )
			loaded( result.m_worked, result.m_error );
		else
			saved( result.m_worked, result.m_error );
	}
}
