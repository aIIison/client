#include "sample_menu.h"

#include "callback.h"
#include "clock.h"
#include "sample_coop_lobby.h"
#include "sandbox_common.h"
#include "text.h"
#include "ticks.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace p2sr::sandbox {
	namespace {
		attempt_t attempt( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t started_at ) {
			attempt_t out{ };
			copy_text( out.m_map, map );
			std::snprintf( out.m_category, sizeof( out.m_category ), "cm" );
			out.m_result     = result;
			out.m_ticks      = ticks;
			out.m_started_at = started_at;

			return out;
		}
	}

	// a chamber played until a new PB of pb ticks: resets part of the way
	// in, finishes slower than the old PB, then the PB at until. the
	// attempts are spread evenly from from; returns how many there were.
	std::uint32_t SampleMenu::grind( const char* map, std::int32_t pb, std::int32_t resets, std::int32_t slower,
	                                 std::int64_t from, std::int64_t until ) {
		const std::int32_t count = resets + slower + 1;
		const std::int32_t step  = count / ( slower + 1 );

		// the PB is the last one.
		for( std::int32_t index = 0; index < count; ++index ) {
			const std::int64_t at = from + ( until - from ) * index / ( count - 1 );

			if( index == count - 1 ) {
				m_store.record_attempt( attempt( map, attempt_result_t::finished, pb, at ), nullptr, 0 );
				break;
			}

			// every few attempts a finish; the rest end somewhere in the run.
			const bool         finish = ( index + 1 ) % step == 0 && ( index + 1 ) / step <= slower;
			const double       share  = 0.25 + 0.7 * ( index * 0.618034 - std::floor( index * 0.618034 ) );
			const std::int32_t ticks  = finish ? pb + 60 + 9 * ( index % 7 ) : static_cast< std::int32_t >( pb * share );
			m_store.record_attempt(
			    attempt( map, finish ? attempt_result_t::finished : attempt_result_t::reset, ticks, at ), nullptr, 0 );
		}

		return static_cast< std::uint32_t >( count );
	}

	SampleMenu::SampleMenu( Ui& ui, Config& config, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_config( config ), m_settings( settings ) {
	}

	SampleMenu::~SampleMenu( ) {
		m_checklist.remove( );
		m_menu.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			// a store in a temp folder of its own.
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleMenu::start( const std::string& badge, menu::PlayerCard& player_card, GamePictures& pictures,
	                        bool invite ) {
		if( !open_store( ) )
			return false;

		fill_store( );
		m_pictures    = &pictures;
		m_badge       = badge;
		m_player_card = &player_card;

		if( invite )
			sample_invite( m_invite );

		if( !install_menu( ) )
			return false;

		set_mode( sample_mode( badge ) );

		// what the game will do: a CM map loads (remembered for Continue),
		// then the player goes back to the menu.
		m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ 1, 0.0f, &at_menu } );

		return m_menu.showing( );
	}

	// a store in a temp folder of its own.
	bool SampleMenu::open_store( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );

		return m_store.open( m_folder.c_str( ) );
	}

	void SampleMenu::fill_store( ) {
		// two days ago: the first PBs of Secret Panel, Smooth Jazz and Portal Carousel. then this session, an hour and
		// 20 minutes long: each of the three ground until a new PB (1 h 10 min, 48 min and 2 min ago), about 70
		// minutes of play in all.
		const std::int64_t now      = unix_time( );
		const std::int64_t two_days = now - 2 * 86400;
		record_finish( "sp_a1_intro7", 880, two_days );
		record_finish( "sp_a1_intro4", 1371, two_days + 600 );
		record_finish( "sp_a1_intro2", 1548, two_days + 1200 );

		m_store.begin_session( now - 4800 );
		std::uint32_t session_attempts{ };
		session_attempts += grind( "sp_a1_intro7", 852, 60, 6, now - 4800, now - 4200 );
		session_attempts += grind( "sp_a1_intro4", 1359, 70, 8, now - 4150, now - 2900 );
		session_attempts += grind( "sp_a1_intro2", 1527, 140, 12, now - 2850, now - 150 );

		// the store's writes land on its worker; its cache shows them once
		// it caught up (reopening would end the session).
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		session_stats_t session{ };

		while( std::chrono::steady_clock::now( ) < deadline &&
		       ( !m_store.session( session ) || session.m_attempts < session_attempts ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
	}

	void SampleMenu::record_finish( const char* map, std::int32_t ticks, std::int64_t at ) {
		m_store.record_attempt( attempt( map, attempt_result_t::finished, ticks, at ), nullptr, 0 );
	}

	// the menu over that store.
	bool SampleMenu::install_menu( ) {
		// what the menu reads and what its presses do.
		menu::MenuScreen::sources_t sources{ };
		sources.m_ui                 = &m_ui;
		sources.m_store              = &m_store;
		sources.m_config             = &m_config;
		sources.m_events             = &m_events;
		sources.m_actions.m_resume   = member_callback< &SampleMenu::resume >;
		sources.m_actions.m_open     = member_callback< &SampleMenu::open >;
		sources.m_actions.m_set_mode = member_callback< &SampleMenu::set_mode >;
		sources.m_actions.m_quit     = member_callback< &SampleMenu::quit >;
		sources.m_actions.m_board    = &board_entry;
		sources.m_actions.m_context  = this;
		sources.m_invite_card        = &m_invite;
		sources.m_player_card        = m_player_card;
		sources.m_workshop           = true;
		sources.m_pictures           = m_pictures;

		// then install it.
		return m_menu.install( sources );
	}

	// -- the runner checklist --

	bool SampleMenu::open_checklist( const std::string& state ) {
		m_checklist_state = state;

		menu::RunnerChecklist::sources_t sources{ };
		sources.m_ui           = &m_ui;
		sources.m_config       = &m_config;
		sources.m_events       = &m_events;
		sources.m_state        = member_callback< &SampleMenu::checklist_line >;
		sources.m_act          = member_callback< &SampleMenu::press_line >;
		sources.m_restart_keys = member_callback< &SampleMenu::restart_keys >;
		sources.m_context      = this;

		return m_checklist.install( sources ) && m_checklist.open( );
	}

	menu::checklist_state_t SampleMenu::checklist_line( menu::checklist_step_t step ) const {
		const bool done = m_checklist_state == "done";

		switch( step ) {
		case menu::checklist_step_t::board_times:
			return { true, done, false,
			         done ? "61 PBs and 48 golds came over by themselves." : "On their way · 34 / 108 chambers" };
		case menu::checklist_step_t::sar:
			return { m_checklist_state != "nosar", done, false,
			         done ? "Imported 2026-12-29"
			              : "Found 41 key binds and 63 settings. You see everything before it is applied.",
			         "Import…" };
		case menu::checklist_step_t::livesplit:
			return { true, done, false,
			         done ? "Imported 2026-12-29" : "Your PBs, golds and every attempt, from your splits files.",
			         "Import…" };
		case menu::checklist_step_t::auto_submit:
			return { true, done, false,
			         done ? "Linked as RunnerName. Runs go there once the boards approve the client."
			              : "Uses SAR's key. Runs go there once the boards approve the client.",
			         done ? "" : "Use SAR's key" };
		case menu::checklist_step_t::speedrun_name:
			return { true, done, false,
			         done ? "Inbounds · 1:03:27 · #81" : "Your full game times and places show on the main menu." };
		case menu::checklist_step_t::hud:
			return { true, done, false, "What you see while you play, and where. A SAR HUD doesn't come over.",
			         "Edit layout" };
		}

		return { false };
	}

	void SampleMenu::press_line( menu::checklist_step_t ) {
		m_ui.toast( "What this line does would open now", toast_t::success );
	}

	std::string SampleMenu::restart_keys( ) const {
		return "R";
	}

	void SampleMenu::frame( float seconds ) {
		game_state_t at_menu{ };
		m_events.dispatch( frame_event_t{ ++m_frame, seconds, &at_menu } );
	}

	bool SampleMenu::resume( const char* map ) {
		return say( m_ui, "The game would load %s now", map );
	}

	bool SampleMenu::open( const char* screen ) {
		if( std::strcmp( screen, "settings" ) != 0 )
			return false;

		// the menu stays open behind it, as in the game.
		return m_settings.open( );
	}

	// the client's set_mode switches, fires mode_changed and hands out the
	// badge; so does this.
	void SampleMenu::set_mode( run_mode_t mode ) {
		const run_mode_t before = m_mode;
		m_mode                  = mode;
		m_events.dispatch( mode_changed_event_t{ mode, before } );
		m_menu.set_badge( sample_badge( m_badge, mode ) );
	}

	// Portal Carousel's WR on the public boards (2026-12), 23.63, and a place of the player's.
	bool SampleMenu::board_entry( void*, const char* map, cm::board_entry_t& entry ) {
		if( std::strcmp( map, "sp_a1_intro2" ) != 0 )
			return false;

		entry = { ticks_from_centiseconds( 2363, default_interval_per_tick ), 81 };

		return true;
	}

	void SampleMenu::quit( ) {
		m_ui.toast( "The game would quit now", toast_t::warning );
	}
}
