#include "client.h"

#include "clock.h"
#include "cm_maps.h"
#include "console.h"
#include "core_start.h"
#include "game_maps.h"
#include "relaunch.h"
#include "restart_cover.h"
#include "text.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

// the one-click restarts: instant savestates replace the game's
// allocator as it starts, so they can only change with a new start, and
// they are on only in the game Practice mode's restart starts. A
// restart writes where the player is into the resume file
// (loading/resume.h), has the boot step start the game again once this
// one has closed, and quits; the next start reads it once and goes back
// there.
namespace p2sr {
	namespace {
		// the resume file waits this many frames at the main menu, so the
		// menus and the engine's own start-up have settled: a few are
		// enough (30 before).
		constexpr std::uint32_t resume_delay_frames{ 5 };

		// frames a resumed map has to take its players back.
		constexpr std::uint32_t place_frames{ 60 };
	}

	// the boot step can start the game again: the real game, on an OS that
	// has the relaunch.
	bool Client::can_restart( ) const {
		return this == &g_client && os::can_relaunch( );
	}

	// a start without their hooks has no savestates: the savestate row and
	// keys say what brings them.
	const char* Client::savestates_need( ) const {
		if( m_instant_session )
			return nullptr;
		return can_restart( )
		           ? "savestates need instant savestates: use Restart with instant savestates in Practice mode"
		           : "savestates need instant savestates, which only Practice mode's restart brings, and this game "
		             "can't restart itself";
	}

	// the restart offers: Restart for runs while this start has
	// the hooks, Restart with instant savestates while it hasn't (Practice
	// mode shows it). only where the boot step can be started again.
	void Client::offer_restart( ) {
		m_run_mode.set_instant_savestates( m_instant_session, can_restart( ) );
	}

	const char* Client::switching_caption( bool instant ) noexcept {
		return instant ? "Switching to instant savestates\xE2\x80\xA6" : "Switching to runs\xE2\x80\xA6";
	}

	bool Client::restart_game( bool instant ) {
		if( m_switch_step != switch_step_t::none )
			return true;
		if( !can_restart( ) ) {
			m_ui.toast( "The game can't restart itself here: close it and start it again", toast_t::warning );
			return false;
		}

		// where the player is. a map counts once it has loaded, with where
		// each player stands: split screen's two come back on the
		// same map; online coop is named, since one game can't bring it back.
		game_restart::resume_t resume{ };
		resume.m_instant = instant;
		resume.m_mode    = instant ? run_mode_t::practice : run_mode_t::run;
		if( m_game_state.m_map[ 0 ] && !m_game_state.m_loading ) {
			const coop_partner_t partner = m_engine.coop_partner( );
			if( partner != coop_partner_t::splitscreen &&
			    ( m_game_state.m_coop_role != coop_role_t::none || partner != coop_partner_t::none ) )
				resume.m_coop = game_restart::coop_t::online;
			else {
				resume.m_coop             = partner == coop_partner_t::splitscreen ? game_restart::coop_t::splitscreen
				                                                                   : game_restart::coop_t::none;
				resume.m_map              = m_game_state.m_map;
				resume.m_challenge        = m_game_state.m_challenge_mode;
				const std::size_t players = resume.m_coop == game_restart::coop_t::splitscreen ? 2 : 1;
				for( std::size_t index = 0; index < players; ++index ) {
					const player_state_t player = m_engine.server_player( static_cast< std::int32_t >( index ) );
					if( !player.m_known )
						break;
					resume.m_players[ index ] = { player.m_position, player.m_angles, player.m_velocity };
					resume.m_player_count     = index + 1;
				}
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
		if( resume.m_player_count )
			early_log( "[p2sr] restart: %u players on %s, the first at %.1f %.1f %.1f",
			           static_cast< unsigned >( resume.m_player_count ), resume.m_map.c_str( ),
			           static_cast< double >( resume.m_players[ 0 ].m_position.m_x ),
			           static_cast< double >( resume.m_players[ 0 ].m_position.m_y ),
			           static_cast< double >( resume.m_players[ 0 ].m_position.m_z ) );
		resume.m_test_script = m_test_mode ? m_restart_script : std::string{ };
		resume.m_written     = unix_time( );

		if( !game_restart::put( m_user_data, resume ) ) {
			m_ui.toast( "The game couldn't restart: where you are couldn't be saved in the user data folder",
			            toast_t::warning );
			return false;
		}

		// the switching screen fades in first; its frame becomes the
		// cover's picture. without it the game quits at once, as before.
		early_log( "[p2sr] restart: switching %s instant savestates", instant ? "to" : "away from" );
		m_switch_instant = instant;
		m_switch_seconds = 0.0f;
		if( m_switching.open( switching_caption( instant ) ) &&
		    m_events.add_listener< frame_event_t >( &switch_frame, this ) ) {
			m_switch_step = switch_step_t::fading;
			return true;
		}
		m_switching.close( );
		return launch_restart( instant, { } );
	}

	// starts the boot step again; with a picture, its cover shows it.
	bool Client::launch_restart( bool instant, const std::string& picture ) {
		if( !picture.empty( ) )
			os::name_restart_cover( picture, static_cast< float >( loading::switching_percent ) );
		std::uint32_t id{ };
		std::string   problem;
		const bool    started = os::relaunch_after_exit( id, problem );
		os::allow_restart_cover( started ? id : 0 );
		if( !started ) {
			std::error_code error;
			std::filesystem::remove( std::filesystem::u8path( m_user_data + "/" + game_restart::file_name ), error );
			if( !picture.empty( ) )
				std::filesystem::remove( std::filesystem::u8path( picture ), error );
			m_events.remove_listener< frame_event_t >( &switch_frame, this );
			m_switch_step = switch_step_t::none;
			m_switching.close( );
			m_ui.toast( ( "The game couldn't restart: " + problem ).c_str( ), toast_t::warning );
			return false;
		}

		early_log( "[p2sr] restart: p2sr.exe (process %u) starts the game again %s instant savestates once this one "
		           "has closed",
		           static_cast< unsigned >( id ), instant ? "with" : "without" );
		console_print( "[p2sr] restarting the game %s instant savestates\n", instant ? "with" : "without" );
		if( picture.empty( ) )
			return quit_game( );

		m_switch_process = id;
		m_switch_seconds = 0.0f;
		m_switch_step    = switch_step_t::covering;
		return true;
	}

	// the restart's way out, a frame at a time: the switching screen is
	// in, its frame is saved, the boot step starts and shows it in its
	// cover, and then this game quits. a step that doesn't come within its
	// time goes on without it.
	void Client::switch_frame( void* client, const frame_event_t& event ) {
		auto& self = *static_cast< Client* >( client );
		self.m_switch_seconds += event.m_frame_time;
		switch( self.m_switch_step ) {
		case switch_step_t::fading:
			if( !self.m_switching.ready( ) )
				return;
			{
				std::error_code error;
				std::filesystem::create_directories( std::filesystem::u8path( self.m_user_data + "/cache" ), error );
			}
			self.m_switch_picture = self.m_user_data + "/cache/restart_cover.bmp";
			UiBackend::instance( ).request_capture( self.m_switch_picture.c_str( ), 0 );
			self.m_switch_step    = switch_step_t::saving;
			self.m_switch_seconds = 0.0f;
			return;
		case switch_step_t::saving: {
			std::error_code error;
			const bool      saved = std::filesystem::exists( std::filesystem::u8path( self.m_switch_picture + ".txt" ),
			                                                 error );
			if( !saved && self.m_switch_seconds < 1.0f )
				return;
			std::filesystem::remove( std::filesystem::u8path( self.m_switch_picture + ".txt" ), error );
			early_log( "[p2sr] restart: the switching screen is in%s",
			           saved ? "; its frame is saved for the cover" : ", but its frame wasn't saved: no cover" );
			self.launch_restart( self.m_switch_instant, saved ? self.m_switch_picture : std::string{ } );
			return;
		}
		case switch_step_t::covering:
			if( !os::restart_cover_shown( self.m_switch_process ) && self.m_switch_seconds < 3.0f )
				return;
			early_log( "[p2sr] restart: %s; this game quits",
			           os::restart_cover_shown( self.m_switch_process ) ? "the cover shows" : "no cover after 3 s" );
			self.m_events.remove_listener< frame_event_t >( &switch_frame, client );
			self.quit_game( );
			return;
		case switch_step_t::none:
			self.m_events.remove_listener< frame_event_t >( &switch_frame, client );
			return;
		}
	}

	// the main menu has been up for a moment: go back where the player was.
	void Client::resume_frame( void* client, const frame_event_t& event ) {
		auto& self = *static_cast< Client* >( client );
		// without the boot screen nothing takes the cover over: it goes at
		// the first frame.
		if( !self.m_cover_gone ) {
			self.m_cover_gone = true;
			if( !self.m_boot.showing( ) )
				os::close_restart_cover( );
		}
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
			// split screen starts as the menus start it, both players in this
			// game; a run starts the way the menus start one, through the
			// pre-run check.
			if( at.m_coop == game_restart::coop_t::splitscreen )
				went = start_solo_coop( at.m_map.c_str( ), at.m_challenge );
			else
				went = at.m_mode == run_mode_t::run && at.m_challenge ? play_chamber( at.m_map.c_str( ) )
				                                                      : start_map( at.m_map.c_str( ), at.m_challenge );
			// Practice goes back to the spot once the map runs.
			if( went && plan.m_place )
				m_events.add_listener< level_start_event_t >( &resume_place, this );
			break;
		case game_restart::action_t::open_screen:
			went = open_resumed_screen( );
			break;
		case game_restart::action_t::main_menu:
			break;
		}

		const char* where = plan.m_action == game_restart::action_t::start_map     ? at.m_map.c_str( )
		                    : plan.m_action == game_restart::action_t::open_screen ? at.m_screen.c_str( )
		                                                                           : "main_menu";
		early_log( "[p2sr] restart: resumed %s in %s mode%s%s, instant savestates %s%s", where, run_mode_name( m_mode ),
		           at.m_challenge ? ", challenge mode" : "",
		           at.m_coop == game_restart::coop_t::splitscreen ? ", split screen" : "",
		           m_instant_session ? "on" : "off", went ? "" : " (it couldn't be opened)" );
		console_detail( "[p2sr] restart: back at %s in %s mode\n", where, run_mode_name( m_mode ) );

		char toast[ 160 ];
		if( !went )
			std::snprintf( toast, sizeof( toast ), "Restarted, but %s couldn't be opened again",
			               plan.m_action == game_restart::action_t::start_map ? at.m_map.c_str( ) : "that screen" );
		else
			std::snprintf( toast, sizeof( toast ), "%s",
			               m_instant_session ? "Restarted with instant savestates"
			                                 : "Restarted for runs: instant savestates are off" );
		m_ui.toast( toast, went ? toast_t::info : toast_t::warning );
		if( plan.m_note )
			m_ui.toast( plan.m_note, toast_t::warning );
	}

	// the resumed map runs: in Practice, each player goes back where the
	// restart found them, with the engine's teleport that bookmarks use,
	// as soon as the server has run a frame of the map. one that
	// can't within place_frames stays at the map's start, and the player
	// hears why.
	void Client::resume_place( void* client, const level_start_event_t& ) {
		auto& self = *static_cast< Client* >( client );
		self.m_events.remove_listener< level_start_event_t >( &resume_place, client );
		self.m_resume_frames = 0;
		if( !self.m_events.add_listener< frame_event_t >( &resume_place_frame, client ) )
			self.m_ui.toast( "Restarted at the map's start: you couldn't be put back where you were",
			                 toast_t::warning );
	}

	void Client::resume_place_frame( void* client, const frame_event_t& ) {
		auto&                         self = *static_cast< Client* >( client );
		const game_restart::resume_t& at   = self.m_resume;
		const bool allowed = self.m_mode == run_mode_t::practice && self.feature_active( feature_t::teleports );
		bool       placed  = allowed;
		for( std::size_t index = 0; placed && index < at.m_player_count; ++index ) {
			const game_restart::player_t& player = at.m_players[ index ];
			placed = self.m_engine.teleport( static_cast< std::int32_t >( index ), &player.m_position, &player.m_angles,
			                                 &player.m_velocity );
		}
		if( !placed && allowed && ++self.m_resume_frames < place_frames )
			return;

		self.m_events.remove_listener< frame_event_t >( &resume_place_frame, client );
		const vector_t& first = at.m_players[ 0 ].m_position;
		early_log( "[p2sr] restart: %s (the first at %.1f %.1f %.1f)",
		           placed    ? "the players are back where they were"
		           : allowed ? "the players couldn't be put back: the server didn't take the teleport"
		                     : "the players stay at the map's start: teleports are off",
		           static_cast< double >( first.m_x ), static_cast< double >( first.m_y ),
		           static_cast< double >( first.m_z ) );
		if( !placed )
			self.m_ui.toast(
			    allowed ? "Restarted, but the game couldn't put you back where you were: you're at the map's start"
			            : "Restarted at the map's start: teleports are off, so you couldn't be put back where you were",
			    toast_t::warning );
	}

	// one line that shows which of instant savestates' hooks this start
	// has: none of them in a default start, and tier0's allocator table as
	// the game uses it, read now.
	void Client::print_instant_status( print_fn_t print, void* context ) const {
		const savestates::early_state_t state = savestates::early_state( );
		char                            table[ 128 ];
		if( state.m_table_read )
			std::snprintf( table, sizeof( table ), "tier0's allocator table: %u of %u slots %s",
			               static_cast< unsigned >( state.m_foreign ? state.m_foreign : state.m_checked ),
			               static_cast< unsigned >( state.m_checked ),
			               state.m_foreign ? "point outside tier0 (patched)" : "are tier0's own (unpatched)" );
		else
			std::snprintf( table, sizeof( table ), "tier0's allocator %s",
			               state.m_allocator ? "goes to the arena" : "isn't hooked" );

		char line[ 400 ];
		if( state.m_attempted )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   instant savestates: on this start, never legal: ntdll's memory and file calls, "
			               "the thread waits and the module guards are hooked; %s; the next start asks",
			               table );
		else
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   instant savestates: off this start (%s): none of their hooks is installed; %s",
			               m_instant_problem.empty( ) ? "not chosen" : m_instant_problem.c_str( ), table );
		print( context, line );
	}
}
