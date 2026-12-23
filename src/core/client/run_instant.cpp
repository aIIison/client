#include "run_part.h"

#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "part_callbacks.h"
#include "savestates/savestates.h"
#include "tools_part.h"
#include "ui.h"

// instant restarts: the savestate of a level's start, and what else they ask of the client.
namespace p2sr {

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

		// the savestate.
		sources.m_works = run_callback< &RunPart::restarts_instantly >;
		sources.m_kept  = run_callback< &RunPart::start_kept >;
		sources.m_save = []( void* client ) { return static_cast< Client* >( client )->run( ).request_start( false ); };
		sources.m_load = []( void* client ) { return static_cast< Client* >( client )->run( ).request_start( true ); };

		// the level while it is made.
		sources.m_hold         = engine_callback< &EngineBridge::hold_level_start >;
		sources.m_hold_until   = engine_callback< &EngineBridge::hold_level_start_until >;
		sources.m_let_go       = engine_callback< &EngineBridge::let_level_start >;
		sources.m_view         = engine_callback< &EngineBridge::client_view >;
		sources.m_set_view     = engine_callback< &EngineBridge::set_view_angles >;
		sources.m_set_commands = engine_callback< &EngineBridge::set_command_source >;

		// what the player sees of it.
		sources.m_run     = member_callback< &Client::run_command >;
		sources.m_fade_in = member_callback< &Client::ui, &Ui::fade_in_picture >;
		sources.m_notice  = &show_toast< toast_t::warning >;

		return sources;
	}

	// in practice, alone, in a game with instant savestates.
	bool RunPart::restarts_instantly( ) const {
		const game_state_t& state = m_client->game_state( );
		const bool          alone = state.m_coop_role == coop_role_t::none && !state.m_splitscreen;

		return alone && !state.m_demo_playback && m_client->feature_active( feature_t::instant_restart ) &&
		       !m_client->tools( ).instant_problem( );
	}

	bool RunPart::start_kept( ) const {
		return m_client->game( ).m_engine.savestate_saved( savestates::level_start_slot );
	}

	bool RunPart::request_start( bool load ) {
		GamePart&         game = m_client->game( );
		const auto        done = run_callback< &RunPart::start_done >;
		const std::size_t slot = savestates::level_start_slot;

		const bool asked = load ? game.m_engine.request_restart( slot, done, m_client )
		                        : game.m_engine.request_savestate( savestate_op_t::save, slot, done, m_client );
		if( !asked )
			return false;

		// the multicore fix leaves the render mode alone until it is done.
		game.m_fixes.hold_render_threading( true );
		return true;
	}

	void RunPart::start_done( const savestate_done_t& result ) {
		const bool loaded = result.m_op == savestate_op_t::load;

		m_client->tools( ).savestate_ran( loaded && result.m_ok );

		if( loaded )
			m_instant_restart.loaded( result.m_ok, result.m_error );
		else
			m_instant_restart.saved( result.m_ok, result.m_error );
	}

	bool RunPart::restart_for_modpacks( ) {
		m_instant_restart.forget( );

		return m_restart.request( );
	}
}
