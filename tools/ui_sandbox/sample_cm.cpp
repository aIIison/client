#include "sample_cm.h"

#include "menu/menu_screen.h"
#include "sandbox_common.h"
#include "text.h"
#include "timer/timer.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace p2sr::sandbox {
	namespace {
		// the mockup's chapter 1: PB and WR in seconds (0 for none), attempts and board rank.
		struct sample_chamber_t {
			const char*  m_map;
			double       m_pb;
			double       m_world_record;
			std::int32_t m_attempts;
			std::int32_t m_rank;
		};

		constexpr sample_chamber_t chambers[]{
		    { "sp_a1_intro1", 13.92, 12.40, 84, 211 },
		    { "sp_a1_intro2", 9.42, 8.83, 211, 142 },
		    { "sp_a1_intro3", 7.15, 6.88, 57, 96 },
		    { "sp_a1_intro4", 10.61, 9.97, 133, 178 },
		    { "sp_a1_intro5", 12.30, 11.02, 96, 240 },
		    { "sp_a1_intro6", 14.77, 13.55, 40, 305 },
		    { "sp_a1_intro7", 8.04, 7.60, 162, 121 },
		    { "sp_a1_wakeup", 0.0, 52.70, 0, 0 },
		    { "sp_a2_intro", 18.92, 17.21, 22, 266 },
		};

		// the 16 finished attempts the mockup draws; the 12th is the PB.
		constexpr std::size_t finished_count = 16;
		constexpr std::size_t pb_attempt     = 11;

		std::int32_t ticks( double seconds ) {
			return static_cast< std::int32_t >( std::lround( seconds / static_cast< double >( timer::default_interval_per_tick ) ) );
		}

		const sample_chamber_t* find( const char* map ) {
			for( const sample_chamber_t& chamber : chambers ) {
				if( std::strcmp( chamber.m_map, map ) == 0 )
					return &chamber;
			}

			return nullptr;
		}

		attempt_t attempt( const char* map, attempt_result_t result, std::int32_t ticks ) {
			attempt_t out{ };
			copy_text( out.m_map, map );
			copy_text( out.m_category, timer::cm_category );
			out.m_result = result;
			out.m_ticks  = ticks;
			return out;
		}
	}

	SampleCm::SampleCm( Ui& ui )
	    : m_ui( ui ) {
	}

	SampleCm::~SampleCm( ) {
		m_screen.remove( );
		m_store.close( );
		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleCm::start( const std::string& badge ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) / ( "p2sr_ui_sandbox_cm_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path, error );
		m_folder = path.u8string( );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		// each chamber's attempts: resets, then the mockup's 16 finished
		// times (its own made-up spread above the PB).
		std::uint32_t total{ };
		for( std::size_t index = 0; index < sizeof( chambers ) / sizeof( chambers[ 0 ] ); ++index ) {
			const sample_chamber_t& chamber  = chambers[ index ];
			const std::int32_t      finished = chamber.m_attempts < static_cast< std::int32_t >( finished_count ) ? chamber.m_attempts : static_cast< std::int32_t >( finished_count );
			for( std::int32_t reset = 0; reset < chamber.m_attempts - finished; ++reset )
				m_store.record_attempt( attempt( chamber.m_map, attempt_result_t::reset, 120 + reset ), nullptr, 0 );
			for( std::int32_t run = 0; run < finished; ++run ) {
				const double noise   = std::sin( ( run + 1 ) * 12.9898 + ( index + 1 ) * 78.233 ) * 43758.5453;
				const double seconds = static_cast< std::size_t >( run ) == pb_attempt ? chamber.m_pb : chamber.m_pb + 0.08 + ( noise - std::floor( noise ) ) * 1.9;
				m_store.record_attempt( attempt( chamber.m_map, attempt_result_t::finished, ticks( seconds ) ), nullptr, 0 );
			}
			total += static_cast< std::uint32_t >( chamber.m_attempts );
		}

		// the writes land on the store's worker; its cache shows them once it
		// caught up with the last chamber.
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		chamber_stats_t last{ };
		while( std::chrono::steady_clock::now( ) < deadline && ( !m_store.chamber( "sp_a2_intro", timer::cm_category, last ) || last.m_attempts < 22 ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
		std::printf( "sample store: %u attempts\n", static_cast< unsigned >( total ) );

		// the mockup selects Portal Carousel: it is the chamber Continue offers.
		const setting_id_t chamber = m_config.add( { menu::MenuScreen::last_chamber_setting, "client", "Menu", "Last chamber", "", setting_type_t::text, 0.0, 0.0, 0.0, "", false } );
		m_config.set_text( chamber, "sp_a1_intro2" );
		m_values[ static_cast< std::size_t >( feature_t::pb_ghost ) ]   = 1;
		m_values[ static_cast< std::size_t >( feature_t::auto_demos ) ] = 1;

		cm::CmScreen::sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_store   = &m_store;
		sources.m_config  = &m_config;
		sources.m_events  = &m_events;
		sources.m_actions = { &play, &practice, &watch, &board, &feature, &set_feature, this };
		if( !m_screen.install( sources ) )
			return false;

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_events.dispatch( mode_changed_event_t{ mode, run_mode_t::run } );
		m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );

		return m_screen.open( );
	}

	bool SampleCm::play( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would start %s in challenge mode now", map );
		static_cast< SampleCm* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleCm::practice( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would switch to practice and start %s now", map );
		static_cast< SampleCm* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleCm::watch( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would play the PB demo of %s now", map );
		static_cast< SampleCm* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleCm::board( void*, const char* map, cm::board_entry_t& entry ) {
		const sample_chamber_t* chamber = find( map );
		if( !chamber )
			return false;

		entry = { ticks( chamber->m_world_record ), chamber->m_rank };
		return true;
	}

	int SampleCm::feature( void* context, feature_t which, bool& available ) {
		available = true;
		return static_cast< SampleCm* >( context )->m_values[ static_cast< std::size_t >( which ) ];
	}

	bool SampleCm::set_feature( void* context, feature_t which, int value ) {
		static_cast< SampleCm* >( context )->m_values[ static_cast< std::size_t >( which ) ] = value;
		return true;
	}
}
