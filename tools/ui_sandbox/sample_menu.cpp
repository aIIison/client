#include "sample_menu.h"

#include "boards/boards.h"
#include "callback.h"
#include "clock.h"
#include "components.h"
#include "coop/coop_lobby_screen.h"
#include "sample_player.h"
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
#include <vector>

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

	SampleMenu::SampleMenu( Client& client, tests::FakeGame& game ) : m_client( client ), m_game( game ) {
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

	bool SampleMenu::start( const std::string& badge, bool invite ) {
		if( !open_store( ) )
			return false;

		fill_store( );
		set_board( );
		m_badge = badge;

		if( invite )
			sample_invite( m_client.get< coop_lobby::CoopLobbyScreen >( ).invite_card( ) );

		if( !install_menu( ) )
			return false;

		// what the game will do: a CM map loads (remembered for Continue),
		// then the player goes back to the menu.
		m_client.events( ).dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
		frame( 0.0f );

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

	// Portal Carousel's WR on the public boards (2026-12), 23.63, and a place of the player's.
	void SampleMenu::set_board( ) {
		leaderboard::board_entry_t record{ };
		record.m_score        = 2363;
		record.m_rank         = 1;
		record.m_runner_count = 1;

		leaderboard::board_entry_t player = record;
		player.m_score                    = 2545;
		player.m_rank                     = 81;
		copy_text( player.m_runners[ 0 ].m_profile, sample_profile );

		m_client.get< boards::Boards >( ).set_board( "sp_a1_intro2", { record, player }, board_status_t::ok,
		                                             leaderboard::source_t::new_boards, unix_time( ) );
	}

	// the menu over that store, in the badge's mode.
	bool SampleMenu::install_menu( ) {
		m_client.available( ).fill( true );
		m_client.components( ).install( m_menu );

		if( !m_menu.works( ) )
			return false;

		// the mode switch changes the badge, as Run mode does it.
		m_client.events( ).add_listener< mode_changed_event_t >( member_callback< &SampleMenu::show_badge >, this );

		m_menu.switch_to( true );
		m_client.apply_mode( sample_mode( m_badge ) );
		m_menu.set_badge( sample_badge( m_badge, m_client.mode( ) ) );

		return true;
	}

	void SampleMenu::show_badge( const mode_changed_event_t& event ) {
		m_menu.set_badge( sample_badge( m_badge, event.m_mode ) );
	}

	// -- the runner checklist --

	bool SampleMenu::open_checklist( const std::string& state ) {
		m_checklist.m_state = state;
		m_checklist.use( { &m_client.events( ), &m_client.config( ), nullptr, &m_client.ui( ) } );
		m_checklist.install( );

		return m_checklist.open( );
	}

	void SampleChecklist::add_settings_row( ) {
	}

	bool SampleChecklist::opens_by_itself( ) const {
		return false;
	}

	void SampleChecklist::look_for_setup( ) {
	}

	menu::checklist_state_t SampleChecklist::state_of( menu::checklist_step_t step ) {
		const bool done = m_state == "done";

		switch( step ) {
		case menu::checklist_step_t::board_times:
			return { true, done, false,
			         done ? "61 PBs and 48 golds came over by themselves." : "On their way · 34 / 108 chambers" };
		case menu::checklist_step_t::sar:
			return { m_state != "nosar", done, false,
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

	void SampleChecklist::act( menu::checklist_step_t ) {
		ui( ).toast( "What this line does would open now", toast_t::success );
	}

	std::string SampleChecklist::restart_keys( ) const {
		return "R";
	}

	void SampleMenu::frame( float seconds ) {
		m_client.events( ).dispatch( frame_event_t{ ++m_frame, seconds, &m_client.game_state( ) } );
		show_commands( m_client, m_game );
	}
}
