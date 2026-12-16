#include "client.h"

#include "clock.h"
#include "cm_maps.h"
#include "console.h"
#include "core_start.h"
#include "game_maps.h"
#include "relaunch.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

// the one-click restarts (#1019): instant savestates replace the game's
// allocator as it starts, so they can only change with a new start. A
// restart writes where the player is into the resume file
// (game_restart/resume.h), has the boot step start the game again once this
// one has closed, and quits; the next start reads it once and goes back
// there.
namespace p2sr {
	namespace {
		constexpr const char* instant_setting{ "instant_savestates" };

		// the resume file waits this many frames at the main menu, so the
		// menus and the engine's own start-up have settled.
		constexpr std::uint32_t resume_delay_frames{ 30 };
	}

	void Client::add_instant_setting( ) {
		m_instant_setting = m_config.find( instant_setting );
		if( m_instant_setting == invalid_setting )
			m_instant_setting = m_config.add( { instant_setting, "client", "Savestates", "Instant savestates",
			                                    "Savestates in Practice mode, which load in an instant. They replace the game's memory allocator, so no run counts in a "
			                                    "game started with them. Applies at the next start.",
			                                    setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		require( m_instant_setting != invalid_setting && m_config.add_listener( &follow_instant_setting, this ),
		         "Instant savestates' setting couldn't be added: the game starts without savestates" );
	}

	// the boot step can start the game again: the real game, on an OS that
	// has the relaunch.
	bool Client::can_restart( ) const {
		return this == &g_client && os::can_relaunch( );
	}

	// a start without their hooks has no savestates: the savestate row and
	// keys say what brings them, the row's button a restart where it can.
	const char* Client::savestates_need( ) const {
		if( m_instant_session )
			return nullptr;
		return can_restart( ) ? "savestates need Instant savestates: turn them on in Session settings and use the restart beside them"
		                      : "savestates need Instant savestates: turn them on in Session settings and start the game again";
	}

	// the badge's restart offer: Restart for runs while this start has the
	// hooks, Restart with instant savestates while it hasn't and the row
	// asks for them. only where the boot step can be started again.
	void Client::offer_restart( ) {
		const bool next = m_instant_setting != invalid_setting && m_config.toggle( m_instant_setting );
		m_run_mode.set_instant_savestates( m_instant_session, next, can_restart( ) );
		instant_row( );
	}

	// the Instant savestates row (#1212): while it asks for another start
	// than this one, a restart beside it starts the game that way.
	void Client::instant_row( ) {
		settings::row_tool_t row{ instant_setting };
		row.m_context   = this;
		const bool next = m_instant_setting != invalid_setting && m_config.toggle( m_instant_setting );
		if( can_restart( ) && next != m_instant_session ) {
			row.m_icons[ 0 ] = "restart";
			row.m_tips[ 0 ]  = next ? "Restart with instant savestates" : "Restart without instant savestates";
			row.m_act        = []( void* context, std::int32_t ) {
                auto& client = *static_cast< Client* >( context );
                client.restart_game( client.m_config.toggle( client.m_instant_setting ) );
			};
		}
		m_settings.set_row_tool( row );
	}

	void Client::follow_instant_setting( void* client, setting_id_t setting ) {
		auto& self = *static_cast< Client* >( client );
		if( setting == self.m_instant_setting )
			self.offer_restart( );
	}

	bool Client::restart_game( bool instant ) {
		if( !can_restart( ) ) {
			m_ui.toast( "The game can't restart itself here: close it and start it again", toast_t::warning );
			return false;
		}

		// where the player is. a map counts once it has loaded; coop and
		// split screen are named, since one game can't bring them back.
		game_restart::resume_t resume{ };
		resume.m_instant = instant;
		resume.m_mode    = instant ? run_mode_t::practice : run_mode_t::run;
		if( m_game_state.m_map[ 0 ] && !m_game_state.m_loading ) {
			const coop_partner_t partner = m_engine.coop_partner( );
			if( partner == coop_partner_t::splitscreen )
				resume.m_coop = game_restart::coop_t::splitscreen;
			else if( m_game_state.m_coop_role != coop_role_t::none || partner != coop_partner_t::none )
				resume.m_coop = game_restart::coop_t::online;
			else {
				resume.m_map       = m_game_state.m_map;
				resume.m_challenge = m_game_state.m_challenge_mode;
			}
		} else if( m_ui.showing( settings::SettingsScreen::screen_id ) )
			resume.m_screen = settings::SettingsScreen::screen_id;
		else if( m_demos_screen.showing( ) )
			resume.m_screen = demos::DemosScreen::screen_id;
		else if( m_practice.showing( ) ) {
			resume.m_screen = practice::PracticeScreen::screen_id;
			if( m_practice.selected( ) >= 0 )
				resume.m_chamber = game_maps( )[ m_practice.selected( ) ].m_file;
		} else if( m_fullgame_menu.showing( ) )
			resume.m_screen = fullgame::FullgameScreen::screen_id;
		else if( m_cm.showing( ) ) {
			resume.m_screen = cm::CmScreen::screen_id;
			if( m_cm.selected( ) >= 0 )
				resume.m_chamber = cm_maps[ m_cm.selected( ) ].m_file;
		}
		resume.m_test_script = m_test_mode ? m_restart_script : std::string{ };
		resume.m_written     = unix_time( );

		if( !game_restart::put( m_user_data, resume ) ) {
			m_ui.toast( "The game couldn't restart: where you are couldn't be saved in the user data folder", toast_t::warning );
			return false;
		}

		std::uint32_t id{ };
		std::string   problem;
		if( !os::relaunch_after_exit( id, problem ) ) {
			std::error_code error;
			std::filesystem::remove( std::filesystem::u8path( m_user_data + "/" + game_restart::file_name ), error );
			m_ui.toast( ( "The game couldn't restart: " + problem ).c_str( ), toast_t::warning );
			return false;
		}

		early_log( "[p2sr] restart: p2sr.exe (process %u) starts the game again %s instant savestates once this one has closed", static_cast< unsigned >( id ),
		           instant ? "with" : "without" );
		console_print( "[p2sr] restarting the game %s instant savestates\n", instant ? "with" : "without" );
		return quit_game( );
	}

	// the main menu has been up for a moment: go back where the player was.
	void Client::resume_frame( void* client, const frame_event_t& event ) {
		auto& self = *static_cast< Client* >( client );
		if( !self.m_resumed ) {
			self.m_events.remove_listener< frame_event_t >( &resume_frame, client );
			return;
		}
		if( event.m_state->m_loading || event.m_state->m_map[ 0 ] || !self.m_menu.showing( ) )
			return;
		if( ++self.m_resume_frames < resume_delay_frames )
			return;

		self.m_events.remove_listener< frame_event_t >( &resume_frame, client );
		self.resume( );
	}

	bool Client::open_resumed_screen( ) {
		const std::string& screen  = m_resume.m_screen;
		const char*        chamber = m_resume.m_chamber.c_str( );
		if( screen == settings::SettingsScreen::screen_id )
			return feature_active( feature_t::settings_screen ) && m_settings.open( );
		if( screen == demos::DemosScreen::screen_id )
			return m_demos_screen.open( );
		if( screen == practice::PracticeScreen::screen_id )
			return chamber[ 0 ] ? m_practice.open_at( chamber ) : m_practice.open( );
		if( screen == fullgame::FullgameScreen::screen_id )
			return m_fullgame_menu.open( );
		if( screen == cm::CmScreen::screen_id ) {
			if( !m_cm.open( ) )
				return false;
			const std::int32_t index = chamber[ 0 ] ? cm::map_index( chamber ) : -1;
			if( index >= 0 ) {
				m_cm.select_chapter( cm::chapter_of( chamber ) );
				m_cm.select_chamber( index );
			}
			return true;
		}

		return false;
	}

	void Client::resume( ) {
		m_resumed                          = false;
		const game_restart::plan_t    plan = game_restart::plan( m_resume );
		const game_restart::resume_t& at   = m_resume;
		set_mode( at.m_mode );

		bool went = true;
		switch( plan.m_action ) {
		case game_restart::action_t::start_map:
			// a run starts the way the menus start one, through the pre-run check.
			went = at.m_mode == run_mode_t::run && at.m_challenge ? play_chamber( at.m_map.c_str( ) ) : start_map( at.m_map.c_str( ), at.m_challenge );
			break;
		case game_restart::action_t::open_screen:
			went = open_resumed_screen( );
			break;
		case game_restart::action_t::main_menu:
			break;
		}

		const char* where = plan.m_action == game_restart::action_t::start_map ? at.m_map.c_str( ) : plan.m_action == game_restart::action_t::open_screen ? at.m_screen.c_str( )
		                                                                                                                                                  : "main_menu";
		early_log( "[p2sr] restart: resumed %s in %s mode%s, instant savestates %s%s", where, run_mode_name( m_mode ), at.m_challenge ? ", challenge mode" : "",
		           m_instant_session ? "on" : "off", went ? "" : " (it couldn't be opened)" );
		console_detail( "[p2sr] restart: back at %s in %s mode\n", where, run_mode_name( m_mode ) );

		char toast[ 160 ];
		if( !went )
			std::snprintf( toast, sizeof( toast ), "Restarted, but %s couldn't be opened again", plan.m_action == game_restart::action_t::start_map ? at.m_map.c_str( ) : "that screen" );
		else
			std::snprintf( toast, sizeof( toast ), "%s", m_instant_session ? "Restarted with instant savestates" : "Restarted for runs: instant savestates are off" );
		m_ui.toast( toast, went ? toast_t::info : toast_t::warning );
		if( plan.m_note )
			m_ui.toast( plan.m_note, toast_t::warning );
	}

	// one line that shows which of instant savestates' hooks this start
	// has: none of them in a default start, and tier0's allocator table as
	// the game uses it, read now (#1019).
	void Client::print_instant_status( print_fn_t print, void* context ) const {
		const savestates::early_state_t state = savestates::early_state( );
		const bool                      next  = m_instant_setting != invalid_setting && m_config.toggle( m_instant_setting );
		char                            table[ 128 ];
		if( state.m_table_read )
			std::snprintf( table, sizeof( table ), "tier0's allocator table: %u of %u slots %s", static_cast< unsigned >( state.m_foreign ? state.m_foreign : state.m_checked ),
			               static_cast< unsigned >( state.m_checked ), state.m_foreign ? "point outside tier0 (patched)" : "are tier0's own (unpatched)" );
		else
			std::snprintf( table, sizeof( table ), "tier0's allocator %s", state.m_allocator ? "goes to the arena" : "isn't hooked" );

		char line[ 400 ];
		if( state.m_attempted )
			std::snprintf( line, sizeof( line ), "[p2sr]   instant savestates: on this start, never legal: ntdll's memory and file calls, the thread waits and the module guards are hooked; %s; next start %s",
			               table, next ? "with them" : "without them" );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   instant savestates: off this start (%s): none of their hooks is installed; %s; next start %s",
			               m_instant_problem.empty( ) ? "not chosen" : m_instant_problem.c_str( ), table, next ? "with them" : "without them" );
		print( context, line );
	}
}
