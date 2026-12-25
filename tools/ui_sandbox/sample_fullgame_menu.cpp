#include "sample_fullgame_menu.h"

#include "callback.h"
#include "display_format.h"
#include "sandbox_common.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <memory>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace p2sr::sandbox {
	namespace {
		// a Single Player run's nine chapters, in seconds at PB pace: 59:01.60,
		// each chapter a few percent off the chapter's IL WR on speedrun.com
		// (2026-12; the full run's WR is 54:54).
		constexpr double      chapter_seconds[]{ 765.4, 258.2, 338.9, 212.6, 490.3, 385.1, 208.7, 512.4, 370.0 };
		constexpr std::size_t chapter_count = sizeof( chapter_seconds ) / sizeof( chapter_seconds[ 0 ] );

		// finished runs: how far each chapter of the run was off PB pace.
		constexpr double run_offsets[][ chapter_count ]{
		    { 9.1, 14.2, 21.0, 6.4, 11.8, 3.2, 17.5, 22.9, 5.0 },
		    { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 },
		    { -1.4, 3.8, -2.6, 2.1, -0.9, 1.7, -3.3, 4.4, -0.6 },
		    { 12.4, 6.1, 30.7, 2.2, 9.6, 8.8, 4.0, 16.3, 7.7 },
		    { 4.2, 9.9, 1.3, 5.5, 0.8, 12.6, 6.4, 3.7, 2.9 },
		    { 28.0, 11.5, 44.1, 19.2, 7.3, 15.8, 21.6, 36.4, 10.2 },
		    { 2.6, 0.7, 7.4, -1.1, 3.9, 1.2, 5.8, 9.3, 0.4 },
		};

		// when the first of them started (2026-10-18), and how far apart they are.
		constexpr std::int64_t first_run_at{ 1792354020 };
		constexpr std::int64_t between_runs{ 3 * 86400 + 5040 };

		constexpr std::size_t resets = 37;

		// how many chapters each reset finished, in turn: most end early, in
		// chapters 1 and 3. --fullgame-menu stats many has 1000 attempts.
		constexpr std::size_t reached[]{ 0, 2, 0, 1, 2, 0, 3, 2, 0, 5, 1, 2, 0, 7, 2 };
		constexpr std::size_t many_resets = 997;

		// and as many finished runs, the slowest over ten hours long.
		constexpr std::size_t many_runs = 70;

		// the made-up board the pages scroll through.
		constexpr std::int32_t long_board_runs = 250;

		// speedrun.com's answer for a board's top places of the made-up
		// board: guests with made-up names, every third run with demos on Drive.
		std::string long_board_answer( std::int32_t top ) {
			static const char* const names[]{ "moonlit", "tachyon", "brightlane", "kestrel", "quietfox",
			                                  "ember", "lumen", "orbit", "sable", "wren" };
			std::string              runs;

			// one run object per place, as speedrun.com answers.
			for( std::int32_t place = 1; place <= std::min( top, long_board_runs ); ++place ) {
				// enough for one run object.
				char run[ 768 ];
				std::snprintf( run, sizeof( run ),
				               "%s{\"place\":%d,\"run\":{\"id\":\"sandbox%d\",\"weblink\":\"https://www.speedrun.com/"
				               "portal_2/runs/sandbox%d\",\"comment\":\"%s\",\"date\":\"2025-%02d-%02d\","
				               "\"times\":{\"primary_t\":%.3f},\"players\":[{\"rel\":\"guest\",\"name\":\"%s%d\"}]}}",
				               place > 1 ? "," : "", place, place, place,
				               place % 3 == 0
				                   ? "demos: https://drive.google.com/drive/folders/1sAnDb0xS4mPl3dEm0sF0lDeR1d2345"
				                   : "",
				               1 + place % 12, 1 + place % 28, 3294.5 + place * 4.137, names[ place % 10 ], place );
				runs += run;
			}

			// wrapped as the whole answer.
			return "{\"data\":{\"runs\":[" + runs + "],\"players\":{\"data\":[]}}}";
		}

		std::int32_t ticks( double seconds ) {
			return static_cast< std::int32_t >(
			    std::lround( seconds / static_cast< double >( default_interval_per_tick ) ) );
		}

		// a LiveSplit time: "h:mm:ss.fffffff".
		std::string lss_time( double seconds ) {
			char            text[ 32 ];
			const long long units = std::llround( seconds * 1e7 );
			std::snprintf( text, sizeof( text ), "%lld:%02lld:%02lld.%07lld", units / 36000000000LL,
			               units / 600000000LL % 60, units / 10000000LL % 60, units % 10000000LL );

			return text;
		}

		// LiveSplit's date, "MM/dd/yyyy HH:mm:ss" UTC, from the shared
		// formatter's "yyyy-MM-dd HH:mm" (whole minutes are enough here).
		std::string lss_date( std::int64_t at ) {
			char iso[ 32 ]{ };
			display::format_date( at - at % 60, iso, sizeof( iso ) );
			char text[ 32 ];
			std::snprintf( text, sizeof( text ), "%.2s/%.2s/%.4s %.5s:00", iso + 5, iso + 8, iso, iso + 11 );

			return text;
		}

		// a made-up history: sessions a few weeks apart, from 2024-03-02 to 2026-11-28, each an evening of attempts a
		// few minutes apart. Most reset early (Container Ride, Portal Gun, the lasers), and four finished, the last
		// one the PB.
		struct sample_attempt_t {
			std::int64_t m_started;
			std::size_t  m_reached;  // segments finished; all of them for a finished run
			double       m_pace;     // how far off PB pace, in seconds a segment
		};

		std::vector< sample_attempt_t > sample_history( std::size_t segments ) {
			constexpr std::size_t           sessions = 38;
			constexpr std::size_t           attempts = 412;
			constexpr std::size_t           reach[]{ 0, 0, 2, 1, 0, 2, 9, 4, 0, 10, 2, 13, 1, 0, 15, 5, 2, 11 };
			std::vector< sample_attempt_t > out;

			// spread the attempts over the sessions.
			for( std::size_t index = 0; index < attempts; ++index ) {
				// the session's evening, then the attempt's place in it.
				const std::size_t  session = index * sessions / attempts;
				const std::int64_t evening = 1709406000 + static_cast< std::int64_t >( session ) * 2264400;
				const std::int64_t first   = static_cast< std::int64_t >( session * attempts / sessions );
				const bool         early   = index == 97 || index == 203;
				const bool         done    = early || index == 318 || index == 409;
				out.push_back( { evening + ( static_cast< std::int64_t >( index ) - first ) * 260,
				                 done ? segments : reach[ index % std::size( reach ) ] % segments,
				                 done ? 0.4 * static_cast< double >( 3 - out.size( ) % 4 )
				                      : 0.8 + static_cast< double >( index % 7 ) * 0.3 } );
			}

			return out;
		}

		// a made-up splits file: the segments given (each its PB segment in seconds and a gold a little faster, except
		// every fifth), the history above, Best Split Times and the run's speedrun.com variables.
		std::string sample_file( const char* category, const char* variables,
		                         const std::vector< std::pair< const char*, double > >& segments, const char* offset ) {
			const std::vector< sample_attempt_t > history = sample_history( segments.size( ) );

			// the header and the attempt count.
			std::string text =
			    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Run version=\"1.7.0\"><GameName>Portal "
			    "2</GameName><CategoryName>" +
			    std::string{ category } +
			    "</CategoryName><Metadata><Run id=\"\" /><Platform usesEmulator=\"False\">PC</Platform><Variables>" +
			    variables + "</Variables></Metadata><Offset>" + offset + "</Offset><AttemptCount>" +
			    std::to_string( history.size( ) ) + "</AttemptCount><AttemptHistory>";
			double pb_total{ };

			// the PB's total is the sum of the segments.
			for( const auto& segment : segments )
				pb_total += segment.second;

			// one attempt each, with a time when it finished.
			for( std::size_t index = 0; index < history.size( ); ++index ) {
				const sample_attempt_t& attempt  = history[ index ];
				const bool              finished = attempt.m_reached == segments.size( );
				double                  ran      = 20.0;

				for( std::size_t segment = 0; segment < attempt.m_reached; ++segment )
					ran += segments[ segment ].second + attempt.m_pace;

				text +=
				    "<Attempt id=\"" + std::to_string( index + 1 ) + "\" started=\"" + lss_date( attempt.m_started ) +
				    "\" isStartedSynced=\"True\" ended=\"" +
				    lss_date( attempt.m_started + static_cast< std::int64_t >( ran ) ) + "\" isEndedSynced=\"True\">" +
				    ( finished ? "<GameTime>" +
				                     lss_time( pb_total + attempt.m_pace * static_cast< double >( segments.size( ) ) ) +
				                     "</GameTime>"
				               : std::string{ } ) +
				    "</Attempt>";
			}

			// one segment each, with its history.
			text += "</AttemptHistory><Segments>";
			double total{ };

			// the PB's split, the best and every attempt's time of the segment.
			for( std::size_t segment = 0; segment < segments.size( ); ++segment ) {
				total += segments[ segment ].second;
				text += "<Segment><Name>" + std::string{ segments[ segment ].first } +
				        "</Name><SplitTimes><SplitTime name=\"Personal Best\"><GameTime>" + lss_time( total ) +
				        "</GameTime></SplitTime><SplitTime name=\"Best Split Times\"><GameTime>" +
				        lss_time( total * 0.98 ) + "</GameTime></SplitTime></SplitTimes><BestSegmentTime>" +
				        ( segment % 5 == 3
				              ? std::string{ }
				              : "<GameTime>" + lss_time( segments[ segment ].second - 1.7 ) + "</GameTime>" ) +
				        "</BestSegmentTime><SegmentHistory>";

				// only attempts that got that far.
				for( std::size_t index = 0; index < history.size( ); ++index ) {
					if( segment < history[ index ].m_reached )
						text += "<Time id=\"" + std::to_string( index + 1 ) + "\"><GameTime>" +
						        lss_time( segments[ segment ].second + history[ index ].m_pace ) + "</GameTime></Time>";
				}

				text += "</SegmentHistory></Segment>";
			}

			return text + "</Segments><AutoSplitterSettings /></Run>";
		}

		// the first two chapters split per map in LiveSplit's sections, a
		// break no map stands for, segments without a gold and a start the
		// setting doesn't give. The review and the imported screen show it.
		std::string sample_lss( ) {
			// clang-format off
			constexpr const char* names[]{ "-Container Ride", "-Portal Carousel", "-Portal Gun",
			                               "-Smooth Jazz",    "-Cube Momentum",   "-Future Starter",
			                               "-Secret Panel",   "-Wakeup",          "{Chapter 1}Incinerator",
			                               "-Laser Intro",    "-Laser Stairs",    "-Dual Lasers",
			                               "-Laser over Goo", "-Coffee break",    "-Catapult Intro",
			                               "-Trust Fling",    "-Pit Flings",      "{The Cold Boot}Fizzler Intro" };
			// clang-format on
			std::vector< std::pair< const char*, double > > segments;

			// made-up segment times.
			for( std::size_t index = 0; index < std::size( names ); ++index )
				segments.emplace_back( names[ index ], 38.0 + static_cast< double >( ( index * 37 ) % 29 ) );

			return sample_file( "Single Player", "<Variable name=\"Glitches\">Inbounds</Variable>", segments,
			                    "00:00:05.0000000" );
		}

		// a second file for the review's tabs: chapter 3 by map, with betsrighter.
		std::string sample_chapter_lss( ) {
			constexpr const char* names[]{ "Tube Ride", "Long Fall", "Underground", "Cave Johnson",
			                               "Repulsion Intro", "Bomb", "Jump" };

			std::vector< std::pair< const char*, double > > segments;

			for( std::size_t index = 0; index < std::size( names ); ++index )
				segments.emplace_back( names[ index ], 24.0 + static_cast< double >( ( index * 13 ) % 17 ) );

			return sample_file( "Chapter 6", "<Variable name=\"Betsrighter\">Yes</Variable>", segments, "00:00:00" );
		}

		bool livesplit_stage( const std::string& stage ) {
			const bool review = stage == "livesplit" || stage == "livesplit-one" || stage == "livesplit-start";

			return review || stage == "imported";
		}

		void set_chapter_split( split_t& split, std::size_t chapter, double seconds ) {
			std::snprintf( split.m_name, sizeof( split.m_name ), "Chapter %u", static_cast< unsigned >( chapter + 1 ) );
			split.m_ticks = ticks( seconds );
		}

		bool play_demo( void*, const char* path, const char* title ) {
			std::printf( "[ui_sandbox] would play %s (%s)\n", path, title );
			return true;
		}

		bool open_url( void*, const char* url ) {
			std::printf( "[ui_sandbox] would open %s\n", url );
			return true;
		}

		std::shared_ptr< const os::file_pick_t > pick_file( const char* title, const char*, const char* ) {
			std::printf( "[ui_sandbox] would ask for a file: %s\n", title );

			auto pick = std::make_shared< os::file_pick_t >( );
			pick->m_status.store( os::pick_status_t::cancelled );

			return pick;
		}

		// the board a category's address asks for, among the tests' recorded ones; null for none.
		const char* fixture_name( const std::string& url ) {
			if( url.find( "/category/l9kv40kg" ) != std::string::npos )
				return "board_coop_amc.json";

			if( url.find( "/category/jzd33ndn" ) != std::string::npos )
				return "board_sp.json";

			return nullptr;
		}

		std::string read_fixture( const char* name ) {
			const auto file = std::filesystem::path{ __FILE__ }.parent_path( ).parent_path( ).parent_path( ) / "tests" /
			                  "fixtures" / "speedrun" / name;
			std::ifstream in{ file, std::ios::binary };

			return { std::istreambuf_iterator< char >{ in }, std::istreambuf_iterator< char >{} };
		}

		// false once the download's listener stops it.
		bool report_progress( const os::http_request_t& request, std::uint64_t received, std::uint64_t total ) {
			return !request.m_progress || request.m_progress( request.m_progress_context, received, total );
		}

		// three seconds, as a slow page takes; false once the request is cancelled.
		bool wait_unless_cancelled( const os::http_request_t& request ) {
			const auto late = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 3 };

			while( std::chrono::steady_clock::now( ) < late ) {
				if( request.m_cancel && request.m_cancel->load( ) )
					return false;

				std::this_thread::sleep_for( std::chrono::milliseconds{ 20 } );
			}

			return true;
		}
	}

	SampleFullgameMenu::SampleFullgameMenu( Ui& ui ) : m_ui( ui ) {
	}

	SampleFullgameMenu::~SampleFullgameMenu( ) {
		m_import.remove( );
		m_screen.remove( );
		m_store.close( );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	// the save folders first: the screen looks in them.
	bool SampleFullgameMenu::start( const std::string& badge, const std::string& stats ) {
		make_folders( );

		// a store with the made-up runs.
		if( !m_store.open( m_folder.c_str( ) ) )
			return false;

		if( !add_runs( stats ) )
			return false;

		// the settings the screen reads.
		add_settings( );

		// the made-up downloads, then open at the state asked for.
		m_stage = stats;
		m_screen.set_board_transport( member_callback< &SampleFullgameMenu::board_answer >, this );
		m_screen.set_demo_transport( &demo_answer, nullptr );

		if( !install_screen( ) )
			return false;

		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		if( !m_screen.open( ) )
			return false;

		if( livesplit_stage( stats ) )
			return start_import( stats );

		if( stats.rfind( "board", 0 ) == 0 )
			return start_board( stats );

		return true;
	}

	// a temp folder of its own, with a Container Ride save and no Vault save.
	// the state may want more than the screen open.
	void SampleFullgameMenu::make_folders( ) {
		// a folder of this run's own, with one save in each place.
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const auto      path  = std::filesystem::temp_directory_path( error ) /
		                  ( "p2sr_ui_sandbox_fullgame_menu_" + std::to_string( stamp ) );
		std::filesystem::create_directories( path / "save" / "12345", error );
		std::filesystem::create_directories( path / "saves", error );
		m_folder    = path.u8string( );
		m_saves     = ( path / "save" ).u8string( );
		m_run_saves = ( path / "saves" ).u8string( );
		std::ofstream{ path / "save" / "12345" / "quick.sav" } << "sample";
		std::ofstream{ path / "saves" / "p2sr_containerride.sav" } << "sample";
	}

	// the fullgame timer's settings, as the client has them.
	void SampleFullgameMenu::add_settings( ) {
		m_config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "", setting_type_t::text, 0.0,
		                0.0, 0.0, fullgame::default_category } );
		m_config.add( { fullgame::experimental_setting, "client", "Fullgame", "Experimental categories", "",
		                setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
		m_config.add( { fullgame::start_setting, "client", "Fullgame", "Single player start", "", setting_type_t::text,
		                0.0, 0.0, 0.0, "container_ride" } );
		m_config.add( { speedrun::name_setting, "client", "Leaderboards", "Your speedrun.com name", "",
		                setting_type_t::text, 0.0, 0.0, 0.0, "interloper" } );
	}

	// the screen over that store. no coop lobby here: a coop category's Play says it isn't available.
	bool SampleFullgameMenu::install_screen( ) {
		fullgame::FullgameScreen::sources_t sources{ };
		sources.m_ui                 = &m_ui;
		sources.m_store              = &m_store;
		sources.m_config             = &m_config;
		sources.m_events             = &m_events;
		sources.m_saves              = m_saves.c_str( );
		sources.m_run_saves          = m_run_saves.c_str( );
		sources.m_actions.m_start    = member_callback< &SampleFullgameMenu::start_map >;
		sources.m_actions.m_load     = member_callback< &SampleFullgameMenu::load >;
		sources.m_actions.m_continue = member_callback< &SampleFullgameMenu::resume >;
		sources.m_actions.m_context  = this;

		// the Board tab: its cache in the throwaway folder; Watch says what
		// the game would play.
		sources.m_user_data           = m_folder.c_str( );
		sources.m_user_agent          = "P2SR-Client/ui_sandbox";
		sources.m_actions.m_play_demo = &play_demo;
		sources.m_actions.m_open_url  = &open_url;

		return m_screen.install( sources );
	}

	void SampleFullgameMenu::frame( ) {
		// at the menu.
		m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
	}

	bool SampleFullgameMenu::add_runs( const std::string& stats ) {
		// the LiveSplit samples start without runs of the client's own.
		if( livesplit_stage( stats ) || stats == "empty" )
			return true;

		const fullgame::category_t& category = fullgame::categories[ 0 ];
		char                        key[ max_store_category ]{ };
		fullgame::store_category( category, key, sizeof( key ) );

		// the resets, then the finished runs.
		const bool        many        = stats == "many";
		const std::size_t reset_count = many ? many_resets : resets;
		const std::size_t run_count   = many ? many_runs : std::size( run_offsets );

		for( std::size_t reset = 0; reset < reset_count; ++reset )
			record_reset( category, key, reached[ reset % ( sizeof( reached ) / sizeof( reached[ 0 ] ) ) ] );

		for( std::size_t run = 0; run < run_count; ++run ) {
			// after the made-up offsets each run is slower than the one before.
			double offsets[ chapter_count ]{ };
			std::copy( std::begin( run_offsets[ run % std::size( run_offsets ) ] ),
			           std::end( run_offsets[ run % std::size( run_offsets ) ] ), offsets );
			offsets[ chapter_count - 1 ] += static_cast< double >( run / std::size( run_offsets ) ) * 3700.0;

			record_run( category, key, offsets, first_run_at + static_cast< std::int64_t >( run ) * between_runs );
		}

		wait_for_attempts( category.m_first_map, key, static_cast< std::uint32_t >( reset_count + run_count ) );

		return true;
	}

	// a run that was reset after this many chapters, with their splits.
	void SampleFullgameMenu::record_reset( const fullgame::category_t& category, const char* key,
	                                       std::size_t chapters ) {
		// the splits of the chapters reached, a little slower than usual.
		split_t splits[ chapter_count ]{ };
		double  total{ };

		for( std::size_t chapter = 0; chapter < chapters; ++chapter ) {
			total += chapter_seconds[ chapter ] + 6.0;
			set_chapter_split( splits[ chapter ], chapter, total );
		}

		// recorded as a reset.
		attempt_t attempt{ };
		copy_text( attempt.m_map, category.m_first_map );
		copy_text( attempt.m_category, key );
		attempt.m_result = attempt_result_t::reset;
		attempt.m_ticks  = ticks( total + 120.0 );
		m_store.record_attempt( attempt, splits, chapters );
	}

	// a finished run, each chapter that far off PB pace.
	void SampleFullgameMenu::record_run( const fullgame::category_t& category, const char*        key,
	                                     const double ( &offsets )[ chapter_count ], std::int64_t started_at ) {
		split_t splits[ chapter_count ]{ };
		double  total{ };

		for( std::size_t chapter = 0; chapter < chapter_count; ++chapter ) {
			total += chapter_seconds[ chapter ] + offsets[ chapter ];
			set_chapter_split( splits[ chapter ], chapter, total );
		}

		// recorded as finished.
		attempt_t attempt{ };
		copy_text( attempt.m_map, category.m_first_map );
		copy_text( attempt.m_category, key );
		attempt.m_result     = attempt_result_t::finished;
		attempt.m_ticks      = splits[ chapter_count - 1 ].m_ticks;
		attempt.m_started_at = started_at;
		m_store.record_attempt( attempt, splits, chapter_count );
	}

	// the writes land on the store's worker; its cache shows them once it caught up.
	void SampleFullgameMenu::wait_for_attempts( const char* map, const char* category, std::uint32_t attempts ) {
		const auto      deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };
		chamber_stats_t chamber{ };

		while( std::chrono::steady_clock::now( ) < deadline &&
		       ( !m_store.chamber( map, category, chamber ) || chamber.m_attempts < attempts ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
	}

	os::http_response_t SampleFullgameMenu::board_answer( const os::http_request_t& request ) {
		// the address says which board and how many places.
		const std::string   url  = request.m_url ? request.m_url : "";
		const char*         name = fixture_name( url );
		os::http_response_t response;
		std::string         body;

		// the made-up long board: its second page comes after three seconds
		// (board-more), or fails (board-more-failed).
		if( m_stage == "board-long" || m_stage.rfind( "board-more", 0 ) == 0 ) {
			const std::size_t  top    = url.find( "top=" );
			const std::int32_t places = top != std::string::npos ? std::atoi( url.c_str( ) + top + 4 ) : 0;

			if( places > 100 && m_stage == "board-more" && !wait_unless_cancelled( request ) ) {
				response.m_status = os::http_status_t::cancelled;
				return response;
			}

			if( places > 100 && m_stage == "board-more-failed" ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 500;

				return response;
			}

			body = long_board_answer( places );
			name = nullptr;
		}

		// a recorded answer from the tests' fixtures.
		if( name )
			body = read_fixture( name );

		if( body.empty( ) ) {
			response.m_status = os::http_status_t::http_error;
			response.m_code   = 404;

			return response;
		}

		request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
		response.m_status   = os::http_status_t::ok;
		response.m_code     = 200;
		response.m_received = body.size( );

		return response;
	}

	os::http_response_t SampleFullgameMenu::demo_answer( void*, const os::http_request_t& request ) {
		os::http_response_t response;
		const std::uint64_t total = 36ull * 1024 * 1024;

		// stays at 45% until it is cancelled.
		while( !( request.m_cancel && request.m_cancel->load( ) ) &&
		       report_progress( request, total * 45 / 100, total ) )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 20 } );

		response.m_status = os::http_status_t::cancelled;

		return response;
	}

	// the Board tab on a coop or single player category, once its board
	// is in: the screen picks up the answer on its frames.
	bool SampleFullgameMenu::start_board( const std::string& stage ) {
		const bool long_board = stage == "board-long" || stage.rfind( "board-more", 0 ) == 0;

		// a long board is Single Player's; the others are the coop one unless asked.
		const char* category = stage == "board-sp" || long_board ? "sp" : "coop_amc";

		// pick the category, show its board and wait for it.
		for( std::size_t index = 0; index < fullgame::category_count; ++index ) {
			if( std::strcmp( fullgame::categories[ index ].m_id, category ) == 0 )
				m_screen.select_category( static_cast< std::int32_t >( index ) );
		}

		m_screen.show_board( true );
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 10 };

		for( std::uint64_t frame = 1; m_screen.board( ).m_loading && std::chrono::steady_clock::now( ) < deadline;
		     ++frame )
			board_frame( frame );

		if( m_screen.board( ).m_loading || m_screen.board( ).m_count == 0 )
			return false;

		if( long_board )
			page_through( stage );

		return stage != "board-download" || start_download( );
	}

	// one frame of the screen, with a little time for its downloads.
	void SampleFullgameMenu::board_frame( std::uint64_t frame ) {
		m_events.dispatch( frame_event_t{ frame, 1.0f / 60.0f, &m_state } );
		std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
	}

	// scrolled to the last run, which asks the next page: until the board
	// ends (board-long), or the second page is out (board-more) or failed.
	void SampleFullgameMenu::page_through( const std::string& stage ) {
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 20 };

		// one jump to the end per page asked for.
		for( std::uint64_t frame = 2000; std::chrono::steady_clock::now( ) < deadline; ++frame ) {
			const fullgame::board_pages_t& pages = m_screen.board_pages( );

			// nothing to ask while a page is on its way.
			if( !pages.m_asking ) {
				m_screen.jump_board( static_cast< std::int32_t >( m_screen.board_runs( ) ) - 1 );

				if( pages.m_ended || pages.m_failed || stage == "board-more" )
					break;
			}

			board_frame( frame );
		}
	}

	// start a download and wait for its progress.
	bool SampleFullgameMenu::start_download( ) {
		if( !m_screen.watch_run( 0 ) )
			return false;

		for( std::uint64_t frame = 1000; frame < 1100 && m_screen.board( ).m_download_percent == 0; ++frame )
			board_frame( frame );

		return true;
	}

	bool SampleFullgameMenu::start_import( const std::string& stage ) {
		// the import's review over the same store.
		livesplit_import::LivesplitImport::sources_t sources{ };
		sources.m_ui     = &m_ui;
		sources.m_events = &m_events;
		sources.m_store  = &m_store;
		sources.m_config = &m_config;
		sources.m_pick   = &pick_file;

		if( !m_import.install( sources ) )
			return false;

		// livesplit-start: the review before a file is in it.
		if( stage == "livesplit-start" )
			return m_import.open( );

		// which files are reviewed.
		const bool both = stage == "livesplit";

		if( !review_files( both ) )
			return false;

		if( both )
			return m_import.set_page( 0 );

		if( stage == "livesplit-one" )
			return true;

		// imported: apply it too.
		return show_imported( );
	}

	// read the made-up files and put them into the review.
	bool SampleFullgameMenu::review_files( bool both ) {
		livesplit_import::lss_run_t run, chapter;
		std::string                 problem;

		if( !livesplit_import::parse_lss( sample_lss( ), run, problem ) ||
		    !livesplit_import::parse_lss( sample_chapter_lss( ), chapter, problem ) )
			return false;

		if( !m_import.review( std::move( run ), "Portal 2 - Single Player.lss", "Portal 2 - Single Player.lss" ) )
			return false;

		return !both || m_import.review( std::move( chapter ), "Portal 2 - Chapter 6.lss", "Portal 2 - Chapter 6.lss" );
	}

	// Import, then the screen's runs page and its stats once the store's worker wrote it.
	bool SampleFullgameMenu::show_imported( ) {
		if( !m_import.apply( ) )
			return false;

		m_import.finish_apply( );
		wait_for_attempts( fullgame::categories[ 0 ].m_first_map, "fullgame:sp", 1 );
		m_screen.close( );

		return m_screen.open( );
	}

	bool SampleFullgameMenu::start_map( const char* map, bool practice ) {
		return say( practice ? "The game would switch to practice and start %s now"
		                     : "The game would start a run at %s now",
		            map );
	}

	bool SampleFullgameMenu::load( const char* save, bool practice ) {
		return say( practice ? "The game would switch to practice and load %s now" : "The game would load %s now",
		            save );
	}

	bool SampleFullgameMenu::resume( const char* save ) {
		return load( save, false );
	}

	bool SampleFullgameMenu::say( const char* format, const char* name ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), format, name );
		m_ui.toast( text, toast_t::success );

		return true;
	}
}
