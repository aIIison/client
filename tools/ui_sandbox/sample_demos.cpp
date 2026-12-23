#include "sample_demos.h"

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
		// one sample demo: its map, time in ticks (-1 for a reset), how long
		// ago it was recorded, its size in KB (0: the file is gone) and PB.
		struct sample_demo_t {
			const char*  m_map;
			std::int32_t m_ticks;
			std::int64_t m_age_seconds;
			std::int32_t m_kilobytes;
			bool         m_pb;
		};

		// oldest first, as they were recorded: times a few percent off each
		// chamber's WR, sizes about 60 KB a second of the run.
		constexpr sample_demo_t samples[]{
		    { "sp_a1_intro1", 20850, 9 * 86400, 20480, false }, { "sp_a1_intro1", 20817, 8 * 86400, 20430, true },
		    { "sp_a1_intro3", 1464, 6 * 86400, 1490, true },    { "sp_a2_laser_intro", 1164, 5 * 86400, 0, true },
		    { "sp_a1_intro2", -1, 3 * 86400, 560, false },      { "sp_a1_intro2", 1563, 3 * 86400 - 600, 1600, true },
		    { "mp_coop_doors", 489, 2 * 86400, 1020, true },    { "sp_a1_intro2", 1527, 86400, 1570, true },
		    { "sp_a1_intro4", 1404, 7200, 1440, false },        { "sp_a1_intro4", -1, 3600, 390, false },
		    { "sp_a1_intro4", 1359, 1800, 1400, true },         { "sp_a1_intro2", 1548, 300, 1590, false },
		};

		constexpr std::size_t sample_count = sizeof( samples ) / sizeof( samples[ 0 ] );
	}

	SampleDemos::SampleDemos( Ui& ui ) : m_ui( ui ) {
	}

	SampleDemos::~SampleDemos( ) {
		m_screen.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleDemos::start( const std::string& badge ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_demos_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path / "demos", error );
		m_folder       = path.u8string( );
		m_demos_folder = m_folder + "/demos";

		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// a fixed "now", so the screenshot's dates never change.
		const std::int64_t now = 1795960800;  // 2026-11-29 14:00 UTC

		for( const sample_demo_t& sample : samples ) {
			demo_t demo{ };
			copy_text( demo.m_file, demos::file_name( sample.m_map, now - sample.m_age_seconds, sample.m_ticks ) );
			copy_text( demo.m_map, sample.m_map );
			demo.m_ticks       = sample.m_ticks < 0 ? 0 : sample.m_ticks;
			demo.m_recorded_at = now - sample.m_age_seconds;
			demo.m_pb          = sample.m_pb;
			m_store.record_demo( demo );

			if( sample.m_kilobytes > 0 )
				write_file( m_demos_folder + "/" + demo.m_file,
				            std::string( static_cast< std::size_t >( sample.m_kilobytes ) * 1024, '\0' ) );
		}

		// the writes land on the store's worker; its cache shows them once it
		// caught up with the last one.
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		demo_t     index[ sample_count ]{ };
		while( std::chrono::steady_clock::now( ) < deadline &&
		       m_store.demos( nullptr, index, sample_count ) < sample_count )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

		std::printf( "sample store: %u demos\n", static_cast< unsigned >( sample_count ) );

		demos::DemosScreen::sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_store   = &m_store;
		sources.m_events  = &m_events;
		sources.m_folder  = m_demos_folder.c_str( );
		sources.m_actions = { &play, &erase, &open_folder, this };

		if( !m_screen.install( sources ) )
			return false;

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_screen.set_badge( shown );

		return m_screen.open( );
	}

	void SampleDemos::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}

	bool SampleDemos::play( void* context, const char* path, const char* ) {
		char text[ 400 ];
		std::snprintf( text, sizeof( text ), "The game would play %s now",
		               std::filesystem::u8path( path ).filename( ).u8string( ).c_str( ) );
		static_cast< SampleDemos* >( context )->m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SampleDemos::erase( void* context, const char* file ) {
		auto& sample = *static_cast< SampleDemos* >( context );
		sample.m_store.forget_demo( file );
		std::error_code error;
		std::filesystem::remove( std::filesystem::u8path( sample.m_demos_folder + "/" + file ), error );

		return true;
	}

	bool SampleDemos::open_folder( void* context, const char* folder ) {
		char text[ 400 ];
		std::snprintf( text, sizeof( text ), "The file manager would open %s now", folder );
		static_cast< SampleDemos* >( context )->m_ui.toast( text, toast_t::info );

		return true;
	}
}
