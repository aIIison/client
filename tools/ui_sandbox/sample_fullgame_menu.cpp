#include "sample_fullgame_menu.h"

#include "sandbox_common.h"
#include "text.h"
#include "timer/timer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>

namespace p2sr::sandbox {
	namespace {
		// a Single Player run's nine chapters, in seconds at PB pace.
		constexpr double      chapter_seconds[]{ 412.3, 486.9, 702.4, 655.1, 598.7, 534.2, 811.6, 940.8, 402.5 };
		constexpr std::size_t chapter_count = sizeof( chapter_seconds ) / sizeof( chapter_seconds[ 0 ] );

		// finished runs: how far each chapter of the run was off PB pace.
		constexpr double run_offsets[][ chapter_count ]{
		    { 9.1, 14.2, 21.0, 6.4, 11.8, 3.2, 17.5, 22.9, 5.0 },
		    { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 },
		    { -1.4, 3.8, -2.6, 2.1, -0.9, 1.7, -3.3, 4.4, -0.6 },
		};
		constexpr std::size_t resets = 37;

		// how many chapters each reset finished, in turn: most end early, in
		// chapters 1 and 3. --fullgame-menu stats many has 1000 attempts.
		constexpr std::size_t reached[]{ 0, 2, 0, 1, 2, 0, 3, 2, 0, 5, 1, 2, 0, 7, 2 };
		constexpr std::size_t many_resets = 997;

		std::int32_t ticks( double seconds ) {
			return static_cast< std::int32_t >( std::lround( seconds / static_cast< double >( default_interval_per_tick ) ) );
		}
	}

	SampleFullgameMenu::SampleFullgameMenu( Ui& ui )
	    : m_ui( ui ) {
	}

	SampleFullgameMenu::~SampleFullgameMenu( ) {
		m_screen.remove( );
		m_store.close( );
		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleFullgameMenu::start( const std::string& badge, const std::string& stats ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) / ( "p2sr_ui_sandbox_fullgame_menu_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path / "save" / "12345", error );
		std::filesystem::create_directories( path / "saves", error );
		m_folder    = path.u8string( );
		m_saves     = ( path / "save" ).u8string( );
		m_run_saves = ( path / "saves" ).u8string( );
		std::ofstream{ path / "save" / "12345" / "quick.sav" } << "sample";
		std::ofstream{ path / "saves" / "p2sr_containerride.sav" } << "sample";
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		const fullgame::category_t& category = fullgame::categories[ 0 ];
		char                        key[ max_store_category ]{ };
		fullgame::store_category( category, key, sizeof( key ) );
		const std::size_t reset_count = stats == "many" ? many_resets : resets;
		for( std::size_t reset = 0; reset < reset_count; ++reset ) {
			// the chapters it finished, with their splits.
			const std::size_t chapters = reached[ reset % ( sizeof( reached ) / sizeof( reached[ 0 ] ) ) ];
			split_t           splits[ chapter_count ]{ };
			double            total{ };
			for( std::size_t chapter = 0; chapter < chapters; ++chapter ) {
				total += chapter_seconds[ chapter ] + 6.0;
				std::snprintf( splits[ chapter ].m_name, sizeof( splits[ chapter ].m_name ), "Chapter %u", static_cast< unsigned >( chapter + 1 ) );
				splits[ chapter ].m_ticks = ticks( total );
			}
			++m_resets[ chapters ];
			m_reset_segments = std::max( m_reset_segments, chapters + 1 );

			attempt_t attempt{ };
			copy_text( attempt.m_map, category.m_first_map );
			copy_text( attempt.m_category, key );
			attempt.m_result = attempt_result_t::reset;
			attempt.m_ticks  = ticks( total + 120.0 );
			m_store.record_attempt( attempt, splits, chapters );
		}
		for( const auto& offsets : run_offsets ) {
			split_t splits[ chapter_count ]{ };
			double  total{ };
			for( std::size_t chapter = 0; chapter < chapter_count; ++chapter ) {
				total += chapter_seconds[ chapter ] + offsets[ chapter ];
				std::snprintf( splits[ chapter ].m_name, sizeof( splits[ chapter ].m_name ), "Chapter %u", static_cast< unsigned >( chapter + 1 ) );
				splits[ chapter ].m_ticks = ticks( total );
			}

			attempt_t attempt{ };
			copy_text( attempt.m_map, category.m_first_map );
			copy_text( attempt.m_category, key );
			attempt.m_result = attempt_result_t::finished;
			attempt.m_ticks  = splits[ chapter_count - 1 ].m_ticks;
			m_store.record_attempt( attempt, splits, chapter_count );
		}

		// the writes land on the store's worker; its cache shows them once it
		// caught up with the last run.
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		chamber_stats_t chamber{ };
		while( std::chrono::steady_clock::now( ) < deadline && ( !m_store.chamber( category.m_first_map, key, chamber ) || chamber.m_attempts < reset_count + 3 ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

		// the fullgame timer's settings, as the client has them.
		m_config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "", setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_category } );
		m_config.add( { fullgame::experimental_setting, "client", "Fullgame", "Experimental categories", "", setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
		m_config.add( { fullgame::start_setting, "client", "Fullgame", "Single player start", "", setting_type_t::text, 0.0, 0.0, 0.0, "container_ride" } );

		// no coop lobby here: a coop category's Play says it isn't available.
		fullgame::FullgameScreen::sources_t sources{ };
		sources.m_ui        = &m_ui;
		sources.m_store     = &m_store;
		sources.m_config    = &m_config;
		sources.m_events    = &m_events;
		sources.m_saves     = m_saves.c_str( );
		sources.m_run_saves = m_run_saves.c_str( );
		sources.m_actions   = { &start_map, &load, nullptr, this };
		sources.m_resets    = { &reset_segments, this };
		if( !m_screen.install( sources ) )
			return false;

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );
		if( !m_screen.open( ) )
			return false;

		if( !stats.empty( ) )
			m_screen.show_stats( true );
		return true;
	}

	std::size_t SampleFullgameMenu::reset_segments( void* context, const char*, const char*, std::uint32_t* counts, std::size_t capacity ) {
		const auto*       sample = static_cast< SampleFullgameMenu* >( context );
		const std::size_t count  = std::min( capacity, sample->m_reset_segments );
		std::copy_n( sample->m_resets.begin( ), count, counts );
		return count;
	}

	bool SampleFullgameMenu::start_map( void* context, const char* map, bool practice ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), practice ? "The game would switch to practice and start %s now" : "The game would start a run at %s now", map );
		static_cast< SampleFullgameMenu* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleFullgameMenu::load( void* context, const char* save, bool practice ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), practice ? "The game would switch to practice and load %s now" : "The game would load %s now", save );
		static_cast< SampleFullgameMenu* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}
}
