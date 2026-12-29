#include "tools_part.h"

#include "coop_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud.h"
#include "loading_part.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "settings_part.h"
#include "ui.h"

#include <cstddef>

// the practice tools, and what they ask of the client. each tool checks its row
// and the mode when it is used, so nothing here depends on the mode at start.
namespace p2sr {

	void ToolsPart::install_practice( ) {
		// one install serves all four rows.
		const bool installed = m_practice_tools.install( practice_sources( ) );

		// each row is available with it.
		for( const feature_t row :
		     { feature_t::teleports, feature_t::noclip, feature_t::timescale, feature_t::savestates } )
			m_client->available( )[ static_cast< std::size_t >( row ) ] = installed;

		m_client->require( installed, "practice tools unavailable: their key settings or listeners couldn't be added" );
	}

	void ToolsPart::install_button_stick( ) {
		practice::button_stick_sources_t sources{ };
		sources.m_context = m_client;

		// who plays.
		sources.m_active    = tools_part_callback< &ToolsPart::button_sticks >;
		sources.m_partner   = engine_callback< &EngineBridge::coop_partner >;
		sources.m_recorded  = coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::slot >;
		sources.m_run_plays = run_callback< &RunPart::m_takeover, &takeover::Takeover::plays >;

		// the floor buttons.
		sources.m_button = engine_callback< &EngineBridge::floor_button >;
		sources.m_tap    = engine_callback< &EngineBridge::tap_floor_button >;

		m_button_stick.install( sources );
		m_client->game( ).m_engine.set_tick_listener(
		    tools_part_callback< &ToolsPart::m_button_stick, &practice::ButtonStick::on_tick >, m_client );
		m_client->require( feature_t::button_stick, true, "" );
	}

	practice::practice_sources_t ToolsPart::practice_sources( ) {
		practice::practice_sources_t sources{ };
		sources.m_context = m_client;

		// what they follow and read.
		sources.m_events = &m_client->events( );
		sources.m_config = &m_client->config( );
		sources.m_state  = &m_client->game_state( );

		// the game.
		sources.m_run      = member_callback< &Client::run_command >;
		sources.m_cvar     = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_noclips  = tools_part_callback< &ToolsPart::player_noclips >;
		sources.m_teleport = tools_part_callback< &ToolsPart::teleport_player >;
		sources.m_toast    = &show_toast< toast_t::success >;

		// the session.
		sources.m_mode          = member_callback< &Client::mode >;
		sources.m_keep_cheats   = member_callback< &Client::solo_coop_run >;
		sources.m_guest_follows = tools_part_callback< &ToolsPart::guest_follows_mode >;
		sources.m_splitscreen   = tools_part_callback< &ToolsPart::splitscreen_session >;
		sources.m_row           = tools_part_callback< &ToolsPart::row_on >;
		sources.m_run_plays     = run_callback< &RunPart::m_takeover, &takeover::Takeover::plays >;

		// instant savestates, and what comes back with one besides the game.
		sources.m_instant         = tools_part_callback< &ToolsPart::request_savestate >;
		sources.m_drop_instant    = tools_part_callback< &ToolsPart::drop_savestate >;
		sources.m_instant_problem = tools_part_callback< &ToolsPart::instant_problem >;
		sources.m_timer           = &m_client->run( ).m_timer;
		sources.m_triggers        = &m_triggers;
		sources.m_route_line      = &m_client->run( ).m_route_line;

		// a coop guest's bookmarks: only its host's server can move a player.
		sources.m_host_problem   = tools_part_callback< &ToolsPart::host_problem >;
		sources.m_ask_host       = tools_part_callback< &ToolsPart::ask_host >;
		sources.m_teleport_guest = tools_part_callback< &ToolsPart::teleport_guest >;

		// savestates in online coop go over the link too.
		sources.m_partner_problem = tools_part_callback< &ToolsPart::partner_problem >;
		sources.m_ask_savestate   = tools_part_callback< &ToolsPart::ask_savestate >;
		sources.m_tell_guest      = tools_part_callback< &ToolsPart::tell_guest >;

		return sources;
	}

	// -- the session --

	// the local player is the server's player 0, a guest its player 1.
	bool ToolsPart::teleport_player( const vector_t* position, const vector_t* angles, const vector_t* velocity ) {
		m_client->run( ).m_instant_restart.player_placed( );

		return m_client->game( ).m_engine.teleport( 0, position, angles, velocity );
	}

	bool ToolsPart::player_noclips( bool& on ) {
		constexpr std::int32_t first_player{ 1 };  // the entity after the world

		std::int64_t move_type{ };
		if( !m_client->game( ).m_engine.server_entity_field( first_player, "m_MoveType", move_type ) )
			return false;

		on = move_type == sdk::MOVETYPE_NOCLIP;
		return true;
	}

	// a P2SR guest follows its host's mode over the coop link.
	bool ToolsPart::guest_follows_mode( ) const {
		// is there a link?
		if( !m_client->coop( ).m_coop_link.installed( ) )
			return false;

		// is this the host?
		if( m_client->game_state( ).m_coop_role != coop_role_t::host )
			return false;

		// is the guest on the client too?
		return m_client->game( ).m_engine.coop_partner( ) == coop_partner_t::p2sr;
	}

	bool ToolsPart::splitscreen_session( ) const {
		return m_client->game( ).m_engine.coop_partner( ) == coop_partner_t::splitscreen;
	}

	// switched on and working, whatever the mode.
	bool ToolsPart::row_on( feature_t row ) const {
		return m_client->feature( row ) != 0 && m_client->feature_available( row );
	}

	bool ToolsPart::button_sticks( ) const {
		return m_client->feature_active( feature_t::button_stick );
	}

	// -- instant savestates --

	// the engine bridge saves or loads at the start of a frame, then calls savestate_done.
	bool ToolsPart::request_savestate( bool load, std::size_t slot ) {
		// slots count from 1.
		if( slot < 1 )
			return false;

		// ask for it; false when one waits already.
		GamePart&            game      = m_client->game( );
		const savestate_op_t operation = load ? savestate_op_t::load : savestate_op_t::save;

		if( !game.m_engine.request_savestate( operation, slot - 1, tools_part_callback< &ToolsPart::savestate_done >,
		                                      m_client ) )
			return false;

		if( load )
			m_client->run( ).m_instant_restart.player_placed( );

		// the multicore fix leaves the render mode alone until it is done.
		game.m_fixes.hold_render_threading( true );
		return true;
	}

	void ToolsPart::drop_savestate( const char* why ) {
		m_client->game( ).m_engine.drop_savestate( why );
	}

	void ToolsPart::savestate_done( const savestate_done_t& result ) {
		CoopPart&         coop   = m_client->coop( );
		const bool        loaded = result.m_op == savestate_op_t::load;
		const std::size_t slot   = result.m_slot + 1;

		savestate_ran( loaded && result.m_worked );

		if( loaded && result.m_worked )
			coop.m_host_swap.savestate_loaded( );

		// the load let go of every held button, the partner view's too.
		coop.m_remote_view.savestate_done( loaded, result.m_worked );
		coop.m_recorded_partner.savestate_done( loaded, slot, result.m_worked );

		// tell the practice tools how it went.
		practice::instant_done_t done{ };
		done.m_load   = loaded;
		done.m_slot   = slot;
		done.m_worked = result.m_worked;
		done.m_ms     = result.m_ms;
		done.m_bytes  = result.m_bytes;
		done.m_error  = result.m_error;

		m_practice_tools.instant_done( done );
	}

	// after any savestate, the player's or a level's start; loaded: the game is another moment's now.
	void ToolsPart::savestate_ran( bool loaded ) {
		Fixes& fixes = m_client->game( ).m_fixes;

		// the multicore fix may go on.
		fixes.hold_render_threading( false );

		if( !loaded )
			return;

		// what the fixes keep of the frames before a load isn't the game's any more.
		fixes.invalidate_render_caches( );
		m_client->settings( ).put_options_back( );
		fixes.lay_out_splitscreen( );
	}

	// why there are no instant savestates now; null while there are.
	const char* ToolsPart::instant_problem( ) const {
		const LoadingPart&  loading = m_client->loading( );
		const EngineBridge& engine  = m_client->game( ).m_engine;

		// was the game started without them?
		if( const char* need = loading.savestates_need( ) )
			return need;

		// did it fail at the start?
		if( !loading.m_instant_problem.empty( ) )
			return loading.m_instant_problem.c_str( );

		// can the engine do it?
		return engine.instant_savestates( ) ? nullptr : engine.instant_savestates_problem( );
	}

	// -- a coop guest's bookmarks --

	// why the host can't load one now; null when it can.
	const char* ToolsPart::host_problem( ) const {
		if( !m_client->feature_available( feature_t::coop_link ) )
			return "the coop link couldn't start, and only the host's game can move a player";

		return m_client->coop( ).m_coop_link.teleport_problem( );
	}

	bool ToolsPart::ask_host( const practice::bookmark_t& bookmark ) {
		coop::teleport_request_t request{ };
		request.m_position = bookmark.m_position;
		request.m_angles   = bookmark.m_angles;
		request.m_velocity = bookmark.m_velocity;

		return m_client->coop( ).m_coop_link.request_teleport( request );
	}

	bool ToolsPart::teleport_guest( const vector_t* position, const vector_t* angles, const vector_t* velocity ) {
		return m_client->game( ).m_engine.teleport( 1, position, angles, velocity );
	}

	// -- savestates in online coop --

	// why this partner's game couldn't follow one; null when it can.
	const char* ToolsPart::partner_problem( ) const {
		if( !m_client->feature_available( feature_t::coop_link ) )
			return "the coop link couldn't start, so your partner's game couldn't follow";

		return m_client->coop( ).m_coop_link.savestate_problem( );
	}

	bool ToolsPart::ask_savestate( bool load, std::size_t slot ) {
		return m_client->coop( ).m_coop_link.request_savestate( { load, slot } );
	}

	bool ToolsPart::tell_guest( coop_savestate_news_t news, std::size_t slot, const char* why ) {
		coop::Link& link = m_client->coop( ).m_coop_link;
		if( news == coop_savestate_news_t::failed )
			return link.savestate_failed( slot, why );

		return link.savestate_done( news == coop_savestate_news_t::loaded, slot );
	}
}
