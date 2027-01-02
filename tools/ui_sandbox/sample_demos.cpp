#include "sample_demos.h"

#include "../../tests/private_member.h"
#include "components.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "files.h"
#include "menus/menu_screen.h"
#include "sandbox_common.h"
#include "text.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <thread>
#include <utility>

namespace p2sr::tests {
	namespace {
		// only a start gives the client its folder, and the main menu isn't shown here.
		std::string Client::* g_user_data{ };
		bool Component::* g_works{ };
	}

	template struct private_member_t< g_user_data, &Client::m_user_data >;
	template struct private_member_t< g_works, &Component::m_works >;
}

namespace p2sr::sandbox {
	namespace {
		// one sample demo: its map, time in ticks (-1 for a reset), how long ago it was recorded, its size in KB (0: the
		// file is gone), PB, and whether it is one of the full game run's, which all have the run's time.
		struct sample_demo_t {
			const char*  m_map;
			std::int32_t m_ticks;
			std::int64_t m_age_seconds;
			std::int32_t m_kilobytes;
			bool         m_pb;
			bool         m_in_run{ };
			bool         m_last_part{ };  // a workshop attempt's part after a death
		};

		// oldest first, as they were recorded: times a few percent off each
		// chamber's WR, sizes about 60 KB a second of the run.
		constexpr sample_demo_t samples[]{
		    { "sp_a1_intro1", 20850, 9 * 86400, 20480, false },
		    { "sp_a1_intro1", 20817, 8 * 86400, 20430, true },
		    { "sp_a1_intro3", 1464, 6 * 86400, 1490, true },
		    { "sp_a2_laser_intro", 1164, 5 * 86400, 0, true },
		    { "sp_a1_intro2", -1, 3 * 86400, 560, false },
		    { "sp_a1_intro2", 1563, 3 * 86400 - 600, 1600, true },
		    { "mp_coop_doors", 489, 2 * 86400, 1020, true },
		    { "sp_a1_intro2", 1527, 86400, 1570, true },
		    { "sp_a1_intro4", 1404, 7200, 1440, false },
		    { "sp_a1_intro4", -1, 3600, 390, false },
		    { "sp_a1_intro1", 27492, 3000, 20910, true, true },
		    { "sp_a1_intro2", 27492, 2650, 2180, true, true },
		    { "sp_a1_intro3", 27492, 2610, 2440, true, true },
		    { "sp_a1_intro4", 27492, 2570, 1960, true, true },
		    { "sp_a1_intro4", 1359, 1800, 1400, true },
		    { "sp_a1_intro2", 1548, 300, 1590, false },
		    { "workshop/1789036384593120/glass_hop", 9120, 200, 2100, true, false, true },
		};

		constexpr std::size_t sample_count = sizeof( samples ) / sizeof( samples[ 0 ] );
	}

	SampleDemos::SampleDemos( Client& client, tests::FakeGame& game ) : m_client( client ), m_game( game ) {
	}

	SampleDemos::~SampleDemos( ) {
		if( m_folder.empty( ) )
			return;

		m_client.components( ).remove( stage_t::start, stage_t::display );
		m_client.store( ).close( );

		std::error_code error;
		std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
	}

	bool SampleDemos::start( const std::string& badge ) {
		// a store in a temp folder of its own.
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_demos_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );

		m_folder                     = path.u8string( );
		m_client.*tests::g_user_data = m_folder;

		if( !m_client.store( ).open( m_folder.c_str( ) ) )
			return false;

		// the demos in it, then the screen.
		record_samples( );

		if( !install_screen( ) )
			return false;

		auto& screen = m_client.get< demos::DemosScreen >( );
		screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		return screen.open( );
	}

	// record each demo, with a file of its size unless it is gone.
	void SampleDemos::record_samples( ) {
		Store& store = m_client.store( );

		// a fixed "now", so the screenshot's dates never change.
		const std::int64_t now = 1795960800;  // 2026-11-29 14:00 UTC

		// the run's folder, named by its first demo, and how many it has.
		std::string   run;
		std::uint32_t run_demos{ };

		for( const sample_demo_t& sample : samples ) {
			const std::int64_t recorded_at = now - sample.m_age_seconds;
			std::string        file        = demos::file_name( sample.m_map, recorded_at, sample.m_ticks );

			if( sample.m_in_run ) {
				if( run.empty( ) )
					run = demos::run_folder( "sp_ch1", recorded_at, sample.m_ticks );

				file = run + "/" + demos::run_demo_name( ++run_demos, sample.m_map );
			}

			if( sample.m_last_part )
				file = demos::last_part_name( sample.m_map, recorded_at, sample.m_ticks );

			// the demo as the recorder writes it.
			demo_t demo{ };
			copy_text( demo.m_file, file );
			copy_text( demo.m_map, sample.m_map );
			demo.m_ticks       = sample.m_ticks < 0 ? 0 : sample.m_ticks;
			demo.m_recorded_at = recorded_at;
			demo.m_pb          = sample.m_pb;
			store.record_demo( demo );

			if( sample.m_kilobytes == 0 )
				continue;

			// zeros of the file's size.
			const std::string path = m_folder + "/demos/" + file;
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );
			write_file( path, std::string( static_cast< std::size_t >( sample.m_kilobytes ) * 1024, '\0' ) );
		}

		// the writes land on the store's worker; its cache shows them once it
		// caught up with the last one.
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		demo_t     index[ sample_count ]{ };

		while( std::chrono::steady_clock::now( ) < deadline &&
		       store.demos( nullptr, index, sample_count ) < sample_count )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

		std::printf( "sample store: %u demos\n", static_cast< unsigned >( sample_count ) );
	}

	// the screen over that store, and what it asks of the client.
	bool SampleDemos::install_screen( ) {
		m_client.get< menu::MenuScreen >( ).*tests::g_works = true;

		auto& screen = m_client.get< demos::DemosScreen >( );
		m_client.components( ).install( m_client.get< demos::EngineDemoRecorder >( ) );
		m_client.components( ).install( m_client.get< demos::Demos >( ) );
		m_client.components( ).install( screen );

		return screen.works( );
	}

	void SampleDemos::frame( ) {
		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_game.m_state } );

		for( const std::string& path : std::exchange( m_game.m_played, { } ) )
			say( m_client.ui( ), "The game would play %s now",
			     std::filesystem::u8path( path ).filename( ).u8string( ).c_str( ) );
	}
}
