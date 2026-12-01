#include "sample_fullgame_menu.h"

#include "sandbox_common.h"
#include "text.h"
#include "timer/timer.h"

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

		// the start of a Source save of map (fullgame/run_saves.h): what the
		// screen's check reads.
		std::string sample_save( const char* map ) {
			const auto u32 = []( std::string& out, std::uint32_t value ) {
				for( int shift = 0; shift < 32; shift += 8 )
					out += static_cast< char >( value >> shift & 0xFF );
			};
			const auto record = [ & ]( std::string& out, std::uint16_t symbol, const std::string& body ) {
				out += static_cast< char >( body.size( ) & 0xFF );
				out += static_cast< char >( body.size( ) >> 8 );
				out += static_cast< char >( symbol & 0xFF );
				out += static_cast< char >( symbol >> 8 );
				out += body;
			};
			const std::string table{ "GameHeader\0mapName\0\0", 20 };
			std::string       save{ "JSAV" };
			u32( save, 116 );
			u32( save, 0 );
			u32( save, 3 );
			u32( save, static_cast< std::uint32_t >( table.size( ) ) );
			save += table;
			record( save, 0, std::string( "\x02\0\0\0", 4 ) );
			std::string name{ map };
			name.resize( 128 );
			record( save, 1, name );

			return save;
		}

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

	bool SampleFullgameMenu::start( const std::string& badge ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) / ( "p2sr_ui_sandbox_fullgame_menu_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path / "save" / "12345", error );
		std::filesystem::create_directories( path / "saves", error );
		m_folder    = path.u8string( );
		m_saves     = ( path / "save" ).u8string( );
		m_run_saves = ( path / "saves" ).u8string( );
		std::ofstream{ path / "save" / "12345" / "quick.sav" } << "sample";
		std::ofstream{ path / "save" / "12345" / "vault.sav", std::ios::binary } << sample_save( "sp_a1_intro1" );
		std::ofstream{ path / "saves" / "p2sr_containerride.sav", std::ios::binary } << sample_save( "sp_a1_intro1" );
		std::filesystem::last_write_time( path / "save" / "12345" / "vault.sav", std::filesystem::file_time_type::clock::now( ) - std::chrono::hours{ 50 }, error );
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		const fullgame::category_t& category = fullgame::categories[ 0 ];
		char                        key[ max_store_category ]{ };
		fullgame::store_category( category, key, sizeof( key ) );
		for( std::size_t reset = 0; reset < resets; ++reset ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, category.m_first_map );
			copy_text( attempt.m_category, key );
			attempt.m_result = attempt_result_t::reset;
			attempt.m_ticks  = ticks( 300.0 + 40.0 * static_cast< double >( reset ) );
			m_store.record_attempt( attempt, nullptr, 0 );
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
		chamber_stats_t stats{ };
		while( std::chrono::steady_clock::now( ) < deadline && ( !m_store.chamber( category.m_first_map, key, stats ) || stats.m_attempts < resets + 3 ) )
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
		sources.m_actions   = { &start_map, &load, nullptr, &save, this };
		if( !m_screen.install( sources ) )
			return false;

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_screen.set_badge( shown.m_text, shown.m_level == run_mode::badge_level_t::legal );

		return m_screen.open( );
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

	// no game here, so Make one's save point never comes; its row shows the wait.
	bool SampleFullgameMenu::save( void* context, const char* save ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would save %s now", save );
		static_cast< SampleFullgameMenu* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}
}
