#include "sample_demos.h"

#include "callback.h"
#include "demos/demos.h"
#include "files.h"
#include "sandbox_common.h"
#include "text.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <thread>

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

	SampleDemos::SampleDemos( Ui& ui ) : m_ui( ui ) {
	}

	SampleDemos::~SampleDemos( ) {
		m_screen.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			// a store in a temp folder of its own.
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleDemos::start( const std::string& badge ) {
		// a store in a temp folder of its own.
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_demos_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path / "demos", error );
		m_folder       = path.u8string( );
		m_demos_folder = m_folder + "/demos";

		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// the demos in it, then the screen.
		record_samples( );

		if( !install_screen( ) )
			return false;

		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		return m_screen.open( );
	}

	// record each demo, with a file of its size unless it is gone.
	void SampleDemos::record_samples( ) {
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
			m_store.record_demo( demo );

			if( sample.m_kilobytes == 0 )
				continue;

			// zeros of the file's size.
			const std::string path = m_demos_folder + "/" + file;
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );
			write_file( path, std::string( static_cast< std::size_t >( sample.m_kilobytes ) * 1024, '\0' ) );
		}

		// the writes land on the store's worker; its cache shows them once it
		// caught up with the last one.
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		demo_t     index[ sample_count ]{ };

		while( std::chrono::steady_clock::now( ) < deadline &&
		       m_store.demos( nullptr, index, sample_count ) < sample_count )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

		std::printf( "sample store: %u demos\n", static_cast< unsigned >( sample_count ) );
	}

	// the screen over that store.
	bool SampleDemos::install_screen( ) {
		demos::DemosScreen::sources_t sources{ };

		// the screen's presses go to the members below.
		sources.m_ui                    = &m_ui;
		sources.m_store                 = &m_store;
		sources.m_events                = &m_events;
		sources.m_folder                = m_demos_folder.c_str( );
		sources.m_actions.m_play        = member_callback< &SampleDemos::play >;
		sources.m_actions.m_delete      = member_callback< &SampleDemos::erase >;
		sources.m_actions.m_open_folder = member_callback< &SampleDemos::open_folder >;
		sources.m_actions.m_context     = this;

		// nothing else is needed.
		return m_screen.install( sources );
	}

	void SampleDemos::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}

	bool SampleDemos::play( const char* path, const char* ) {
		char text[ 400 ];
		std::snprintf( text, sizeof( text ), "The game would play %s now",
		               std::filesystem::u8path( path ).filename( ).u8string( ).c_str( ) );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	// as in the game: a run goes whole.
	bool SampleDemos::erase( const char* file ) {
		demos::demos_sources_t sources{ };
		sources.m_events = &m_events;
		sources.m_store  = &m_store;
		sources.m_folder = m_demos_folder;

		demos::Demos demos;

		return demos.install( sources ) && demos.delete_demo( file );
	}

	bool SampleDemos::open_folder( const char* folder ) {
		char text[ 400 ];
		std::snprintf( text, sizeof( text ), "The file manager would open %s now", folder );
		m_ui.toast( text, toast_t::info );

		return true;
	}
}
