#include "board_maps.h"
#include "boards/board_panel.h"
#include "boards/boards.h"
#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "cm/cm_screen.h"
#include "demos/demos.h"
#include "menu/menu_screen.h"
#include "cm_maps.h"
#include "config.h"
#include "events.h"
#include "leaderboard.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "ticks.h"
#include "tests.h"
#include "text.h"
#include "screen_input.h"
#include "timer/timer.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		std::string fixture( const char* name ) {
			return read_text( fixture_path( ( std::string{ "fixtures/leaderboard/" } + name ).c_str( ) ) );
		}

		std::vector< leaderboard::board_entry_t > sp_board( ) {
			const std::string                         body = fixture( "map_sp_47458.json" );
			std::vector< leaderboard::board_entry_t > entries;
			leaderboard::parse_sp_board( body.data( ), body.size( ), entries );
			return entries;
		}

		// a board of count places, each runner's profile "1000<place>".
		std::vector< leaderboard::board_entry_t > long_board( std::size_t count ) {
			std::vector< leaderboard::board_entry_t > entries( count );
			for( std::size_t place = 0; place < count; ++place ) {
				leaderboard::board_entry_t& entry = entries[ place ];
				entry                             = { };
				entry.m_rank                      = static_cast< std::int32_t >( place + 1 );
				entry.m_score                     = static_cast< std::int32_t >( 2000 + place );
				entry.m_runner_count              = 1;
				std::snprintf( entry.m_runners[ 0 ].m_profile, sizeof( entry.m_runners[ 0 ].m_profile ), "1000%u", static_cast< unsigned >( place + 1 ) );
				std::snprintf( entry.m_runners[ 0 ].m_name, sizeof( entry.m_runners[ 0 ].m_name ), "runner %u", static_cast< unsigned >( place + 1 ) );
				entry.m_runners[ 0 ].m_demo_id = place % 2 == 0 ? static_cast< std::int64_t >( 500 + place ) : 0;
			}
			return entries;
		}

		std::string squeeze( const char* name ) {
			std::string out;
			for( ; *name; ++name ) {
				if( *name != ' ' )
					out += static_cast< char >( std::tolower( static_cast< unsigned char >( *name ) ) );
			}
			return out;
		}

		// every chamber has its board id, and the id is the boards' own map of
		// that name (spaces and case aside) in a chapter of the same mode.
		bool test_board_maps( ) {
			const std::string                     maps_body     = fixture( "maps.json" );
			const std::string                     chapters_body = fixture( "chapters.json" );
			std::vector< leaderboard::map_t >     maps;
			std::vector< leaderboard::chapter_t > chapters;
			if( !leaderboard::parse_maps( maps_body.data( ), maps_body.size( ), maps ) || !leaderboard::parse_chapters( chapters_body.data( ), chapters_body.size( ), chapters ) )
				return false;
			if( boards::board_map_count != cm_map_count || boards::board_map_id( "sp_a1_intro3" ) == nullptr || std::strcmp( boards::board_map_id( "sp_a1_intro3" ), "47458" ) != 0 ||
			    boards::board_map_id( "sp_a2_bts6" ) != nullptr || boards::board_map_id( nullptr ) != nullptr )
				return false;

			for( std::size_t index = 0; index < cm_map_count; ++index ) {
				const cm_map_t& chamber = cm_maps[ index ];
				const char*     id      = boards::board_map_id( chamber.m_file );
				bool            matched = false;
				for( const leaderboard::map_t& map : maps ) {
					if( !id || std::strcmp( map.m_steam_id, id ) != 0 )
						continue;

					bool multiplayer{ };
					for( const leaderboard::chapter_t& chapter : chapters ) {
						if( chapter.m_id == map.m_chapter_id )
							multiplayer = chapter.m_multiplayer;
					}
					matched = squeeze( map.m_name ) == squeeze( chamber.m_name ) && multiplayer == ( chamber.m_mode == cm_mode_t::coop );
				}
				if( !matched ) {
					std::printf( "board map: %s has no matching board id\n", chamber.m_file );
					return false;
				}
			}

			return true;
		}

		// the recorded board: the top ten, the player marked; further down,
		// a gap and the places around them.
		bool test_panel_rows( ) {
			const auto entries = sp_board( );
			if( entries.size( ) != 8 )
				return false;

			// the recorded board is short: every place shows.
			std::array< boards::board_row_t, boards::max_panel_rows > rows{ };
			const std::size_t                                         top = boards::build_rows( entries.data( ), entries.size( ), "76561198254956991", rows.data( ), rows.size( ) );
			const bool                                                own = top == 8 && rows[ 3 ].m_you && !rows[ 0 ].m_you && std::strcmp( rows[ 0 ].m_name, "i spider" ) == 0 && std::strcmp( rows[ 0 ].m_time, "22.43" ) == 0 &&
			                 std::strcmp( rows[ 0 ].m_rank, "1" ) == 0 && rows[ 0 ].m_can_watch && rows[ 0 ].m_has_video && rows[ 7 ].m_row == 7;

			const std::size_t none = boards::build_rows( entries.data( ), entries.size( ), "", rows.data( ), rows.size( ) );

			const auto        board  = long_board( 300 );
			const std::size_t far    = boards::build_rows( board.data( ), board.size( ), "1000142", rows.data( ), rows.size( ) );
			const bool        around = far == boards::top_rows + 2 * boards::around_rows + 1 && rows[ 10 ].m_gap_before && std::strcmp( rows[ 10 ].m_rank, "140" ) == 0 &&
			                    rows[ 12 ].m_you && std::strcmp( rows[ 14 ].m_rank, "144" ) == 0 && !rows[ 11 ].m_gap_before && rows[ 14 ].m_entry == 143;

			// just below the top: no gap, nothing shown twice.
			const std::size_t close  = boards::build_rows( board.data( ), board.size( ), "100012", rows.data( ), rows.size( ) );
			const bool        joined = close == 14 && !rows[ 10 ].m_gap_before && std::strcmp( rows[ 10 ].m_rank, "11" ) == 0 && rows[ 11 ].m_you;

			// the last place: nothing after it.
			const std::size_t last  = boards::build_rows( board.data( ), board.size( ), "1000300", rows.data( ), rows.size( ) );
			const bool        ended = last == 13 && rows[ 12 ].m_you && rows[ 10 ].m_gap_before;

			return own && none == 8 && around && joined && ended && boards::find_entry( board.data( ), board.size( ), "1000142" ) == 141 &&
			       boards::find_entry( board.data( ), board.size( ), "" ) == -1;
		}

		bool test_panel_text( ) {
			// times as the timer shows them, through ticks and back. at 60
			// ticks a second only some hundredths are times a tick count
			// truncates to (0.02 is not: 1 tick is 0.01, 2 ticks 0.03).
			char      time[ 16 ];
			bool      round_trip = true;
			const int scores[]{ 2243, 2253, 941, 13391, 1, 0 };
			for( const int score : scores ) {
				timer::format_time( ticks_from_centiseconds( score, default_interval_per_tick ), time, sizeof( time ) );
				round_trip = round_trip && ticks_to_centiseconds( ticks_from_centiseconds( score, default_interval_per_tick ), default_interval_per_tick ) == score;
			}
			timer::format_time( ticks_from_centiseconds( 13391, default_interval_per_tick ), time, sizeof( time ) );

			// YouTube with its start time, else the autorender; ids only.
			const auto entries = sp_board( );
			char       url[ 160 ];
			const bool youtube = boards::video_url( entries[ 0 ], url, sizeof( url ) ) && std::strcmp( url, "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" ) == 0;
			const bool render  = boards::video_url( entries[ 1 ], url, sizeof( url ) ) && std::strcmp( url, "https://autorender.portal2.sr/videos/F5LbtfazwuA" ) == 0;

			leaderboard::board_entry_t odd = entries[ 0 ];
			copy_text( odd.m_runners[ 0 ].m_youtube_id, "abc\" --x" );
			copy_text( odd.m_runners[ 0 ].m_autorender_id, "../../x" );
			const bool refused = !boards::video_url( odd, url, sizeof( url ) ) && url[ 0 ] == '\0';
			copy_text( odd.m_runners[ 0 ].m_youtube_id, "abc?start=1;x" );
			copy_text( odd.m_runners[ 0 ].m_autorender_id, "" );
			const bool bad_start = !boards::video_url( odd, url, sizeof( url ) );

			// the demo id from the board the run came from.
			const leaderboard::runner_t* runner = boards::demo_runner( entries[ 0 ] );
			const bool                   demo   = runner && boards::demo_id( *runner, leaderboard::source_t::new_boards ) == 166711 && boards::demo_id( *runner, leaderboard::source_t::old_boards ) == 348449;

			char rank[ 32 ];
			char note[ 96 ];
			boards::format_rank( 142, 2311, true, rank, sizeof( rank ) );
			const bool ranked = std::strcmp( rank, "#142 of 2311" ) == 0;
			boards::format_rank( 0, 2311, true, rank, sizeof( rank ) );
			const bool unranked = std::strcmp( rank, "No time on the board" ) == 0;
			boards::format_note( board_status_t::ok, leaderboard::source_t::new_boards, true, 10, note, sizeof( note ) );
			const bool fresh = note[ 0 ] == '\0';
			boards::format_note( board_status_t::stale, leaderboard::source_t::new_boards, true, 3 * 3600, note, sizeof( note ) );
			const bool stale = std::strstr( note, "Offline" ) && std::strstr( note, "3 h ago" );
			boards::format_note( board_status_t::offline, leaderboard::source_t::new_boards, false, 0, note, sizeof( note ) );
			const bool offline = std::strcmp( note, "The boards are offline" ) == 0;

			return round_trip && std::strcmp( time, "2:13.91" ) == 0 && youtube && render && refused && bad_start && demo && ranked && unranked && fresh && stale && offline;
		}

		// --- the boards over the leaderboard, with a fake network ---

		struct fake_boards_network_t {
			bool        m_online{ true };
			int         m_requests{ };
			std::string m_last_url;
			std::string m_urls;  // every URL asked for, one per line
			std::string m_demo;  // what a demo download sends; empty: a few bytes that are no demo
		};

		os::http_response_t boards_transport( void* context, const os::http_request_t& request ) {
			auto* network = static_cast< fake_boards_network_t* >( context );
			++network->m_requests;
			network->m_last_url = request.m_url;
			network->m_urls += std::string{ request.m_url } + "\n";

			os::http_response_t response{ };
			if( !network->m_online ) {
				response.m_status = os::http_status_t::network_error;
				return response;
			}

			const std::string url{ request.m_url };
			std::string       body;
			if( url.find( "/map/sp/" ) != std::string::npos )
				body = fixture( "map_sp_47458.json" );
			else if( url.find( "/map/coop/" ) != std::string::npos )
				body = fixture( "map_coop_47825.json" );
			else if( url.find( "/demos/" ) != std::string::npos )
				body = network->m_demo.empty( ) ? std::string( "HL2DEMO\0demo body", 17 ) : network->m_demo;
			else if( url.find( "/profile/scores/" ) != std::string::npos )
				body = fixture( "profile_scores.json" );
			else if( url.find( "/changelog?" ) != std::string::npos && url.find( "chamber=47756" ) != std::string::npos )
				body = fixture( "changelog_sp_47756.json" );
			else if( url.find( "/changelog?" ) != std::string::npos && url.find( "chamber=52740" ) != std::string::npos )
				body = fixture( "changelog_coop_52740.json" );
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

		std::int64_t g_board_now{ };

		std::int64_t board_clock( void* ) {
			return g_board_now;
		}

		std::int64_t board_clock_plain( ) {
			return g_board_now;
		}

		// what the boards asked the client to do.
		struct boards_log_t {
			std::string m_played;
			std::string m_title;
			std::string m_url;
		};

		// polls the way the frame listener does until done( ) holds.
		template < typename done_t >
		bool wait_until( boards::Boards& boards, done_t done ) {
			for( int attempt = 0; attempt < 500 && !done( ); ++attempt ) {
				boards.poll( );
				if( !done( ) )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return done( );
		}

		// polls the way the frame listener does until the revision moves.
		bool wait_revision( boards::Boards& boards, std::uint32_t revision ) {
			for( int attempt = 0; attempt < 500 && boards.revision( ) == revision; ++attempt ) {
				boards.poll( );
				if( boards.revision( ) == revision )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return boards.revision( ) != revision;
		}

		struct boards_rig_t {
			TempFolder            m_folder{ "boards" };
			Store                 m_store;
			Config                m_config;
			fake_boards_network_t m_network;
			Leaderboard           m_leaderboard;
			boards::Boards        m_boards;
			boards_log_t          m_log;

			~boards_rig_t( ) {
				m_boards.remove( );
				m_leaderboard.remove( );
				m_store.close( );
			}

			bool start( ) {
				g_board_now = static_cast< std::int64_t >( std::time( nullptr ) );
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				m_leaderboard.set_transport( boards_transport, &m_network );
				m_leaderboard.set_clock( board_clock, nullptr );
				if( !m_leaderboard.install( m_config, m_store, m_folder.path( ) ) )
					return false;

				boards::boards_sources_t sources{ };
				sources.m_leaderboard = &m_leaderboard;
				sources.m_config      = &m_config;
				sources.m_clock       = &board_clock_plain;
				sources.m_store       = &m_store;
				sources.m_user_data   = m_folder.path( );
				sources.m_actions     = { []( void* context, const char* path, const char* title ) {
                                         auto* log     = static_cast< boards_log_t* >( context );
                                         log->m_played = path;
                                         log->m_title  = title;
                                         return true;
                                     },
				                          []( void* context, const char* url ) {
                                          static_cast< boards_log_t* >( context )->m_url = url;
                                          return true;
                                      },
				                          &m_log };
				return m_boards.install( sources );
			}
		};

		// nothing goes out until a board is wanted; the menu's read stays in
		// the cache; the browser's ask goes out once per time-to-live; the
		// answer fills WR, rank and the panel.
		bool test_boards_requests( ) {
			boards_rig_t rig;
			if( !rig.start( ) )
				return false;

			const bool quiet = rig.m_network.m_requests == 0;

			// the menu: nothing cached yet, so nothing known, and no request.
			cm::board_entry_t entry{ no_time, 0 };
			std::uint32_t     revision = rig.m_boards.revision( );
			const bool        peeked   = !rig.m_boards.peek( "sp_a1_intro3", entry ) && wait_revision( rig.m_boards, revision ) && !rig.m_boards.peek( "sp_a1_intro3", entry ) && rig.m_network.m_requests == 0;

			// the browser: the chamber's board and the player's times; the
			// player is hero, fourth.
			rig.m_boards.set_steam_id( 76561198254956991ULL );
			const bool            waiting = !rig.m_boards.lookup( "sp_a1_intro3", entry );
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a1_intro3", panel );
			const bool loading = panel.m_loading && panel.m_count == 0;
			const bool arrived = wait_until( rig.m_boards,
			                                 [ & ] {
				                                 return rig.m_boards.lookup( "sp_a1_intro3", entry ) && entry.m_world_record_ticks != no_time && rig.m_network.m_requests == 2;
			                                 } ) &&
			                     entry.m_world_record_ticks == ticks_from_centiseconds( 2243, default_interval_per_tick ) && entry.m_rank == 4 &&
			                     rig.m_network.m_urls.find( "/map/sp/47458" ) != std::string::npos && rig.m_network.m_urls.find( "/profile/scores/76561198254956991" ) != std::string::npos;
			rig.m_boards.panel( "sp_a1_intro3", panel );
			const bool shown = !panel.m_loading && panel.m_count == 8 && panel.m_rows[ 3 ].m_you && std::strncmp( panel.m_rank, "#4 of ", 6 ) == 0 && panel.m_note[ 0 ] == '\0';

			// asking again within the time-to-live sends nothing.
			for( int again = 0; again < 5; ++again )
				rig.m_boards.lookup( "sp_a1_intro3", entry );
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			rig.m_boards.poll( );
			const bool cached = rig.m_network.m_requests == 2;

			// the remembered Steam ID.
			const setting_id_t id         = rig.m_config.find( boards::Boards::steam_id_setting );
			const bool         remembered = id != invalid_setting && std::strcmp( rig.m_config.text( id ), "76561198254956991" ) == 0;

			// coop boards go to their own endpoint.
			revision = rig.m_boards.revision( );
			rig.m_boards.lookup( "mp_coop_doors", entry );
			const bool coop = wait_revision( rig.m_boards, revision ) && rig.m_network.m_last_url.find( "/map/coop/" ) != std::string::npos;

			// off: nothing is known or asked.
			rig.m_boards.set_enabled( false );
			const int  before = rig.m_network.m_requests;
			const bool off    = !rig.m_boards.lookup( "sp_a1_intro4", entry ) && rig.m_network.m_requests == before;

			return quiet && peeked && waiting && loading && arrived && shown && cached && remembered && coop && off;
		}

		// the player's own times: the PB from their scores on every chamber,
		// which the store takes as their board PBs (#182), the history from
		// their changelog on the one shown, each asked for once per
		// time-to-live; offline, the cache stands in; another Steam ID or
		// the boards switched off drops them.
		bool test_boards_player_pbs( ) {
			boards_rig_t rig;
			if( !rig.start( ) )
				return false;

			const auto board_pb = [ & ]( const char* map ) {
				chamber_stats_t stats{ };
				rig.m_store.chamber( map, timer::cm_category, stats );
				return stats.m_board_pb_ticks;
			};

			// i spider: Turret Intro 14.75 on the board, and a coop time.
			rig.m_boards.set_steam_id( 76561198795823814ULL );
			cm::board_entry_t  entry{ no_time, 0 };
			const std::int32_t turret = ticks_from_centiseconds( 1475, default_interval_per_tick );
			const bool         times  = wait_until( rig.m_boards,
			                                        [ & ] {
                                               rig.m_boards.lookup( "sp_a2_turret_intro", entry );
                                               return board_pb( "sp_a2_turret_intro" ) != no_time;
                                           } ) &&
			                   board_pb( "sp_a2_turret_intro" ) == turret && board_pb( "mp_coop_paint_longjump_intro" ) == ticks_from_centiseconds( 3753, default_interval_per_tick );

			// the history: the current time at once, then the changelog
			// (19 runs, the banned one left out) with it.
			cm::pb_record_t   records[ 64 ]{ };
			const std::size_t first = rig.m_boards.history( "sp_a2_turret_intro", records, 64 );
			const bool        now   = first == 1 && records[ 0 ].m_ticks == turret && records[ 0 ].m_board && records[ 0 ].m_set_at == leaderboard::timestamp_seconds( "2026-10-24T14:48:15" );
			std::size_t       count{ };
			const bool        changes = wait_until( rig.m_boards,
			                                        [ & ] {
                                                 count = rig.m_boards.history( "sp_a2_turret_intro", records, 64 );
                                                 return count > 1;
                                             } ) &&
			                     count == 20 && records[ 0 ].m_ticks == turret && records[ 18 ].m_ticks == ticks_from_centiseconds( 2180, default_interval_per_tick ) &&
			                     rig.m_network.m_urls.find( "/changelog?profile_number=76561198795823814&chamber=47756&limit=64" ) != std::string::npos;

			// coop chambers have a changelog too.
			const bool coop = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.history( "mp_coop_paint_longjump_intro", records, 64 ) == 4;
			} );

			// asked once per time-to-live, however often the browser rebuilds.
			const int asked = rig.m_network.m_requests;
			for( int again = 0; again < 5; ++again ) {
				rig.m_boards.lookup( "sp_a2_turret_intro", entry );
				rig.m_boards.history( "sp_a2_turret_intro", records, 64 );
			}
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			rig.m_boards.poll( );
			const bool once = rig.m_network.m_requests == asked;

			// another player: nothing known of them until their answers come.
			rig.m_boards.set_steam_id( 76561198254956991ULL );
			const bool dropped = board_pb( "sp_a2_turret_intro" ) == no_time && rig.m_boards.history( "sp_a2_turret_intro", records, 64 ) == 0;

			// offline, later: i spider again, from the cache; nothing errors.
			wait_until( rig.m_boards, [ & ] {
				return rig.m_network.m_urls.find( "/profile/scores/76561198254956991" ) != std::string::npos;
			} );
			rig.m_network.m_online = false;
			g_board_now += Leaderboard::profile_ttl * 10;
			rig.m_boards.set_steam_id( 76561198795823814ULL );
			const bool offline = wait_until( rig.m_boards,
			                                 [ & ] {
				                                 rig.m_boards.lookup( "sp_a2_turret_intro", entry );
				                                 return board_pb( "sp_a2_turret_intro" ) == turret && rig.m_boards.history( "sp_a2_turret_intro", records, 64 ) == 20;
			                                 } ) &&
			                     !rig.m_leaderboard.online( );

			// the leaderboards row off takes them out of the store; on brings
			// them back.
			rig.m_boards.set_enabled( false );
			const bool off = board_pb( "sp_a2_turret_intro" ) == no_time;
			rig.m_boards.set_enabled( true );
			const bool on = board_pb( "sp_a2_turret_intro" ) == turret;

			return times && now && changes && coop && once && dropped && offline && off && on;
		}

		// offline with nothing cached: a quiet note, no places; a later
		// start reads the cache for the menu without the network.
		bool test_boards_offline( ) {
			boards_rig_t rig;
			rig.m_network.m_online = false;
			if( !rig.start( ) )
				return false;

			cm::board_entry_t     entry{ no_time, 0 };
			boards::board_panel_t panel{ };
			const std::uint32_t   revision = rig.m_boards.revision( );
			rig.m_boards.lookup( "sp_a1_intro3", entry );
			const bool answered = wait_revision( rig.m_boards, revision );
			rig.m_boards.panel( "sp_a1_intro3", panel );
			const bool quiet = answered && !panel.m_loading && panel.m_count == 0 && std::strcmp( panel.m_note, "The boards are offline" ) == 0 && !rig.m_boards.lookup( "sp_a1_intro3", entry );

			// the cache, however old, is what the menu reads.
			rig.m_network.m_online         = true;
			Leaderboard&             board = rig.m_leaderboard;
			board_result_t           result;
			const board_request_id_t fetched = board.request_sp_board( "47458" );
			bool                     filled  = false;
			for( int attempt = 0; attempt < 500 && !filled; ++attempt ) {
				filled = board.take_result( result ) && result.m_id == fetched && result.m_status == board_status_t::ok;
				if( !filled )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			g_board_now += Leaderboard::board_ttl * 10;
			const int                requests = rig.m_network.m_requests;
			const board_request_id_t cached   = board.request_cached_board( "47458", false );
			bool                     read     = false;
			for( int attempt = 0; attempt < 500 && !read; ++attempt ) {
				read = board.take_result( result ) && result.m_id == cached;
				if( !read )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			const bool from_cache = read && result.m_status == board_status_t::stale && !result.m_entries.empty( ) && rig.m_network.m_requests == requests;

			const board_request_id_t missing = board.request_cached_board( "47455", false );
			read                             = false;
			for( int attempt = 0; attempt < 500 && !read; ++attempt ) {
				read = board.take_result( result ) && result.m_id == missing;
				if( !read )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			const bool nothing = read && result.m_status == board_status_t::offline && rig.m_network.m_requests == requests;

			return quiet && filled && from_cache && nothing;
		}

		// Watch downloads into the demo cache and plays what arrived; Video
		// opens the run's page; a row without a demo does nothing.
		bool test_boards_watch( ) {
			boards_rig_t rig;
			if( !rig.start( ) )
				return false;

			cm::board_entry_t   entry{ no_time, 0 };
			const std::uint32_t revision = rig.m_boards.revision( );
			rig.m_boards.lookup( "sp_a1_intro3", entry );
			if( !wait_revision( rig.m_boards, revision ) )
				return false;

			const bool started = rig.m_boards.watch( "sp_a1_intro3", 0 ) && rig.m_boards.downloading( ) && !rig.m_boards.watch( "sp_a1_intro3", 1 );
			for( int attempt = 0; attempt < 500 && rig.m_boards.downloading( ); ++attempt ) {
				rig.m_boards.poll( );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			const bool played = !rig.m_boards.downloading( ) && rig.m_log.m_played.find( "demo_cache" ) != std::string::npos &&
			                    rig.m_log.m_played.find( "board_166711.dem" ) != std::string::npos && rig.m_log.m_title.find( "Portal Gun" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "i spider" ) != std::string::npos;

			const bool video = rig.m_boards.watch_video( "sp_a1_intro3", 0 ) && rig.m_log.m_url == "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" &&
			                   !rig.m_boards.watch_video( "sp_a1_intro3", 99 ) && !rig.m_boards.watch( "sp_a1_intro3", -1 );

			// a run without a demo can't be watched.
			auto board                          = long_board( 20 );
			board[ 1 ].m_runners[ 0 ].m_demo_id = 0;
			rig.m_boards.set_board( "sp_a1_intro4", board, board_status_t::ok, leaderboard::source_t::new_boards, g_board_now );
			const bool no_demo = !rig.m_boards.watch( "sp_a1_intro4", 1 );

			return started && played && video && no_demo;
		}

		// --- comparing against a board run (#304) ---

		// a run kept per map and run; the least recently used goes first.
		bool test_run_cache( ) {
			boards::RunCache        cache;
			const boards::run_key_t first{ 3, 500, leaderboard::source_t::new_boards };
			const boards::run_key_t other_map{ 4, 500, leaderboard::source_t::new_boards };
			boards::cached_run_t&   run = cache.take( first );
			run.m_status                = boards::run_status_t::ready;
			run.m_count                 = 1;
			const bool kept             = cache.find( first ) && cache.find( first )->m_status == boards::run_status_t::ready && !cache.find( other_map ) &&
			                  cache.take( first ).m_count == 1;

			// eight more runs push the oldest out; the one just used stays.
			for( std::int64_t demo = 1; demo < static_cast< std::int64_t >( boards::RunCache::capacity ); ++demo )
				cache.take( { 5, demo, leaderboard::source_t::new_boards } );
			cache.take( first );
			cache.take( { 6, 1, leaderboard::source_t::new_boards } );
			const bool evicted = cache.find( first ) && !cache.find( { 5, 1, leaderboard::source_t::new_boards } );
			cache.forget( first );
			const bool forgot = !cache.find( first );

			char note[ 96 ];
			boards::format_run_status( boards::run_status_t::ready, 3, note, sizeof( note ) );
			const bool ready = text_is( note, "3 splits from the run's demo" );
			boards::format_run_status( boards::run_status_t::not_replayable, 0, note, sizeof( note ) );
			const bool fallback = std::strncmp( note, "Final time only: ", 17 ) == 0;

			return kept && evicted && forgot && ready && fallback;
		}

		// a demo whose player walks 10 units along x per tick from the
		// origin, eye 64 units over the feet, for 30 ticks.
		std::string walking_demo( const char* map ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, 30 );
			for( std::int32_t tick = 0; tick < 30; ++tick )
				add_packet( bytes, 2, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 64.0f }, 0 );
			add_frame( bytes, 7, 30 );
			return std::string( bytes.begin( ), bytes.end( ) );
		}

		// the player's own split set for a map: a load start, then zones at x 100 and 200.
		bool write_walk_set( const char* user_data, const char* map ) {
			const std::string text = std::string{ R"({ "version": 1, "name": "Walk", "maps": [ ")" } + map +
			                         R"(" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" },)"
			                         R"( { "name": "Door", "kind": "zone", "center": [ 100, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 },)"
			                         R"( { "name": "Exit", "kind": "zone", "center": [ 200, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 } ] })";
			const std::string path = triggers::user_path( user_data, map );
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );
			return write_file( path, text );
		}

		// Compare against this run: the run's demo downloads, is read and
		// replayed on the worker, and the splits come back for the timer; the
		// panel says whose and marks the row. the WR is a run of its own.
		// a run without a demo, or a chamber without split triggers, gives
		// its final time only and says why.
		bool test_boards_compare( ) {
			boards_rig_t rig;
			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok, leaderboard::source_t::new_boards, g_board_now );

			// row 2 is the third place, runner 3, with a demo; row 0 is the WR.
			split_t      splits[ 8 ]{ };
			std::int32_t ticks{ };
			const bool   chosen  = rig.m_boards.compare( "sp_a1_intro3", 2 ) && !rig.m_boards.compare( "sp_a1_intro3", 99 );
			const bool   pending = rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 8 ) == 0 &&
			                     ticks == ticks_from_centiseconds( 2002, default_interval_per_tick );
			const bool replayed = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 8 ) == 2;
			} );
			const bool times    = replayed && text_is( splits[ 0 ].m_name, "Door" ) && splits[ 0 ].m_ticks == 10 && text_is( splits[ 1 ].m_name, "Exit" ) && splits[ 1 ].m_ticks == 20;

			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a1_intro3", panel, timer::comparison_t::board_run );
			const bool shown = panel.m_comparing && std::strstr( panel.m_compare, "runner 3" ) && text_is( panel.m_compare_note, "2 splits from the run's demo" ) &&
			                   panel.m_rows[ 2 ].m_compared && !panel.m_rows[ 0 ].m_compared && !panel.m_rows[ 1 ].m_compared;

			// kept per map and run: the same run again is known at once; the
			// WR is another run, worked out by itself; another map's run of
			// the same demo id is not this one.
			const bool cached = rig.m_boards.compare( "sp_a1_intro3", 2 ) && rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 8 ) == 2;
			const bool world  = rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::world_record, ticks, splits, 8 ) == 0 && ticks == ticks_from_centiseconds( 2000, default_interval_per_tick ) &&
			                   wait_until( rig.m_boards, [ & ] {
				                   return rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::world_record, ticks, splits, 8 ) == 2;
			                   } );

			// a run without a demo: its final time only, and why.
			rig.m_boards.set_board( "sp_a1_intro4", long_board( 20 ), board_status_t::ok, leaderboard::source_t::new_boards, g_board_now );
			const bool no_demo = rig.m_boards.compare( "sp_a1_intro4", 1 ) && rig.m_boards.board_run( "sp_a1_intro4", timer::comparison_t::board_run, ticks, splits, 8 ) == 0 &&
			                     ticks == ticks_from_centiseconds( 2001, default_interval_per_tick );
			rig.m_boards.panel( "sp_a1_intro4", panel, timer::comparison_t::board_run );
			const bool no_demo_note = text_is( panel.m_compare_note, "Final time only: the board has no demo of this run" ) && panel.m_rows[ 1 ].m_compared;

			// a chamber without split triggers: the demo downloads, then the
			// replay fails closed.
			const bool chosen_other = rig.m_boards.compare( "sp_a1_intro4", 0 );
			const bool no_triggers  = wait_until( rig.m_boards, [ & ] {
                boards::board_panel_t latest{ };
                rig.m_boards.panel( "sp_a1_intro4", latest, timer::comparison_t::board_run );
                return std::strcmp( latest.m_compare_note, "Final time only: this chamber has no split triggers" ) == 0;
            } );
			const bool none         = rig.m_boards.board_run( "sp_a1_intro4", timer::comparison_t::board_run, ticks, splits, 8 ) == 0 && ticks == ticks_from_centiseconds( 2000, default_interval_per_tick );

			// comparing against your PB: the panel only says what Compare does.
			rig.m_boards.panel( "sp_a1_intro3", panel, timer::comparison_t::personal_best );
			const bool quiet = !panel.m_comparing && !panel.m_rows[ 2 ].m_compared && std::strstr( panel.m_compare, "Compare against this run" );

			if( !( chosen && pending && times && shown && cached && world && no_demo && no_demo_note && chosen_other && no_triggers && none && quiet ) )
				std::printf( "  chosen=%d pending=%d times=%d shown=%d cached=%d world=%d no_demo=%d note=%d other=%d no_triggers=%d none=%d quiet=%d\n", chosen, pending, times, shown, cached, world,
				             no_demo, no_demo_note, chosen_other, no_triggers, none, quiet );
			return chosen && pending && times && shown && cached && world && no_demo && no_demo_note && chosen_other && no_triggers && none && quiet;
		}

		// the timer, wired to the boards as the client does: choosing a run
		// makes the next attempt compare against its replayed splits.
		bool test_boards_compare_timer( ) {
			boards_rig_t rig;
			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok, leaderboard::source_t::new_boards, g_board_now );

			Events                 events;
			timer::timer_sources_t sources{ &events, &rig.m_store, nullptr };
			sources.m_config    = &rig.m_config;
			sources.m_board_run = []( void* context, const char* map, timer::comparison_t comparison, std::int32_t& ticks, split_t* splits, std::size_t capacity ) {
				return static_cast< boards::Boards* >( context )->board_run( map, comparison, ticks, splits, capacity );
			};
			sources.m_context = &rig.m_boards;
			timer::Timer timer;
			if( !timer.install( sources ) )
				return false;

			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			rig.m_boards.compare( "sp_a1_intro3", 2 );
			timer.set_comparison( timer::comparison_t::board_run );
			std::int32_t ticks{ };
			split_t      splits[ 2 ]{ };
			const bool   ready = wait_until( rig.m_boards, [ & ] {
                return rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 2 ) == 2;
            } );

			events.dispatch( cm_timer_start_event_t{ 0 } );
			const bool compared = ready && timer.comparison( ) == timer::comparison_t::board_run && timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 1 ].m_ticks == 20 &&
			                      timer.compare_ticks( ) == ticks_from_centiseconds( 2002, default_interval_per_tick );
			timer.remove( );
			return compared;
		}

		// --- the watch flow, the controls and the browser's board tab ---

		struct watch_log_t {
			std::string m_log;
			bool        m_play_result{ true };
		};

		bool test_demo_watch( ) {
			Events            events;
			watch_log_t       log;
			boards::DemoWatch watch;
			watch.install( { &events,
			                 []( void* context, const char* path, const char* title ) {
				                 auto* out = static_cast< watch_log_t* >( context );
				                 out->m_log += std::string( "play:" ) + path + ":" + ( title ? title : "" ) + ";";
				                 return out->m_play_result;
			                 },
			                 []( void* context ) {
				                 static_cast< watch_log_t* >( context )->m_log += "back;";
			                 },
			                 &log } );

			game_state_t state{ };
			const auto   frame = [ & ] {
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			};

			// plays, waits through playback and a load, and comes back at the menu.
			const bool played = watch.play( "/x/a.dem", "A" ) && watch.waiting( ) && events.listener_count( event_t::frame ) == 1 && log.m_log == "play:/x/a.dem:A;";
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			for( int index = 0; index < boards::DemoWatch::start_frames * 2; ++index )
				frame( );
			state.m_demo_playback = false;
			state.m_loading       = true;
			frame( );
			state.m_loading  = false;
			state.m_map[ 0 ] = '\0';
			frame( );
			const bool during = watch.waiting( ) && log.m_log == "play:/x/a.dem:A;";
			frame( );
			const bool back = !watch.waiting( ) && log.m_log == "play:/x/a.dem:A;back;" && events.listener_count( event_t::frame ) == 0;

			// a demo that never starts: back after start_frames at the menu.
			watch.play( "/x/b.dem", nullptr );
			for( int index = 0; index < boards::DemoWatch::start_frames; ++index )
				frame( );
			const bool still = watch.waiting( );
			frame( );
			const bool given_up = !watch.waiting( ) && log.m_log.size( ) > 5 && log.m_log.compare( log.m_log.size( ) - 5, 5, "back;" ) == 0;

			// one that doesn't play doesn't wait.
			log.m_play_result  = false;
			const bool refused = !watch.play( "/x/c.dem", nullptr ) && !watch.waiting( ) && events.listener_count( event_t::frame ) == 0;

			return played && during && back && still && given_up && refused;
		}

		// #277: the screen a watch brings back opens after the main menu,
		// so it sits above it, even when the watch hears each frame first.
		bool test_demo_watch_above_menu( ) {
			struct order_t {
				Ui*  m_ui;
				bool m_back{ };
				bool m_menu_first{ };
			};

			Ui                ui;
			Events            events;
			order_t           order{ &ui };
			boards::DemoWatch watch;
			watch.install( { &events, []( void*, const char*, const char* ) { return true; },
			                 []( void* context ) {
				                 auto* out         = static_cast< order_t* >( context );
				                 out->m_back       = true;
				                 out->m_menu_first = out->m_ui->showing( menu::MenuScreen::screen_id );
			                 },
			                 &order } );

			// the watch's frame listener comes before the menu's.
			const bool                  played = watch.play( "/x/a.dem", "A" );
			menu::MenuScreen            menu;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;
			if( !played || !menu.install( sources ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';
			for( int index = 0; index < 3; ++index )
				events.dispatch( frame_event_t{ 2, 0.0f, &state } );

			return order.m_back && order.m_menu_first && menu.showing( ) && !watch.waiting( );
		}

		bool test_playback_controls( ) {
			Ui                                  ui;
			Events                              events;
			std::string                         commands;
			boards::PlaybackControls            controls;
			boards::PlaybackControls::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_context = &commands;
			sources.m_command = []( void* context, const char* command ) {
				*static_cast< std::string* >( context ) += std::string( command ) + ";";
				return true;
			};
			if( !controls.install( sources ) )
				return false;

			// a demo with a header: 600 ticks long.
			TempFolder  folder{ "playback" };
			std::string header( demos::header_size, '\0' );
			std::memcpy( &header[ 0 ], demos::demo_magic, sizeof( demos::demo_magic ) );
			const std::int32_t ticks = 600;
			std::memcpy( &header[ 8 + 4 + 4 + 4 * 260 + 4 ], &ticks, sizeof( ticks ) );
			const std::string path = folder.file( "run.dem" );
			std::ofstream{ std::filesystem::u8path( path ), std::ios::binary } << header;
			controls.set_demo( path.c_str( ), "Portal Gun \xC2\xB7 i spider" );

			game_state_t state{ };
			const auto   frame = [ & ] {
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			};

			// nothing plays: nothing shows, nothing is run.
			frame( );
			const bool idle = !controls.showing( ) && commands.empty( );

			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			state.m_tick          = 1000;
			frame( );
			const bool shown = controls.showing( ) && ui.showing( boards::PlaybackControls::screen_id ) && controls.length( ) == 600 && commands == "demo_timescale 1;";

			state.m_tick = 1120;
			frame( );
			const bool moved = controls.position( ) == 120;

			commands.clear( );
			controls.key( ui_key::space );
			controls.key( ui_key::right );
			controls.key( ui_key::f );
			controls.key( ui_key::up );
			controls.key( ui_key::down );
			controls.key( ui_key::down );
			const bool keys = commands == "demo_togglepause;demo_gototick 300 1 1;demo_gototick 1 1 1;demo_timescale 2;demo_timescale 1;demo_timescale 0.5;" && controls.paused( ) &&
			                  controls.speed( ) == boards::normal_speed - 1;

			// the seek bar jumps to its step's share; the position follows once the tick moves.
			commands.clear( );
			const bool segment = controls.seek_segment( 20 ) && commands == "demo_gototick 300 0 1;";
			state.m_tick       = 5000;
			frame( );
			const bool rebased = controls.position( ) == 300;
			state.m_tick       = 5900;
			frame( );
			const bool capped = controls.position( ) == 600;

			commands.clear( );
			const bool console = controls.command( "seek", "-60" ) && controls.command( "stop", "" ) && !controls.command( "dance", "" ) && commands == "demo_gototick -60 1 1;stopdemo;";

			// playback ended: the controls close.
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';
			frame( );
			const bool hidden = !controls.showing( ) && !ui.showing( boards::PlaybackControls::screen_id );

			char text[ 64 ];
			boards::format_speed_command( 0, text, sizeof( text ) );
			const bool speed_line = std::strcmp( text, "demo_timescale 0.25" ) == 0;

			controls.remove( );
			return idle && shown && moved && keys && segment && rebased && capped && console && hidden && speed_line && events.listener_count( event_t::frame ) == 0;
		}

		// the browser's Board tab: the boards' panel for the selected chamber,
		// rebuilt when their answers change; Watch and Video go to the boards.
		bool test_cm_board_tab( ) {
			Ui             ui;
			Events         events;
			TempFolder     folder{ "cm_board" };
			Store          store;
			boards::Boards boards;
			if( !store.open( folder.path( ) ) )
				return false;

			boards::boards_sources_t board_sources{ };
			if( !boards.install( board_sources ) )
				return false;
			boards.set_steam_id( 1000142ULL );
			boards.set_board( "sp_a1_intro1", long_board( 300 ), board_status_t::ok, leaderboard::source_t::new_boards, static_cast< std::int64_t >( std::time( nullptr ) ) );

			struct log_t {
				boards::Boards* m_boards;
				std::string     m_log;
			} log{ &boards, {} };

			cm::cm_actions_t actions{ };
			actions.m_context = &log;
			actions.m_board   = []( void* context, const char* map, cm::board_entry_t& entry ) {
                return static_cast< log_t* >( context )->m_boards->lookup( map, entry );
			};
			actions.m_board_panel = []( void* context, const char* map, boards::board_panel_t& panel ) {
				static_cast< log_t* >( context )->m_boards->panel( map, panel );
			};
			actions.m_watch_run = []( void* context, const char* map, std::int32_t row ) {
				static_cast< log_t* >( context )->m_log += std::string( "watch:" ) + map + ":" + std::to_string( row ) + ";";
				return true;
			};
			actions.m_watch_video = []( void* context, const char* map, std::int32_t row ) {
				static_cast< log_t* >( context )->m_log += std::string( "video:" ) + map + ":" + std::to_string( row ) + ";";
				return true;
			};
			actions.m_compare_run = []( void* context, const char* map, std::int32_t row ) {
				static_cast< log_t* >( context )->m_log += std::string( "compare:" ) + map + ":" + std::to_string( row ) + ";";
				return row >= 0;
			};
			actions.m_board_revision = []( void* context ) {
				return static_cast< log_t* >( context )->m_boards->revision( );
			};

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;
			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			// the table has the WR; the panel's own tab first.
			const bool table = screen.selected( ) == 0 && std::strcmp( screen.rows( )[ 0 ].m_world_record, "20.00" ) == 0 && std::strcmp( screen.detail( ).m_rank, "#142" ) == 0 &&
			                   !screen.board_shown( ) && screen.board_panel( ).m_count == 0;
			screen.key( ui_key::b );
			const boards::board_panel_t& panel = screen.board_panel( );
			const bool                   shown = screen.board_shown( ) && panel.m_count == boards::max_panel_rows && panel.m_rows[ 12 ].m_you && std::strcmp( panel.m_rank, "#142 of 300" ) == 0;

			const bool actions_ran = screen.watch_run( 12 ) && screen.watch_video( 3 ) && screen.compare_run( 2 ) && !screen.compare_run( -1 ) &&
			                         log.m_log == "watch:sp_a1_intro1:12;video:sp_a1_intro1:3;compare:sp_a1_intro1:2;compare:sp_a1_intro1:-1;";

			// a newer answer is picked up at the next frame.
			auto quicker         = long_board( 300 );
			quicker[ 0 ].m_score = 1500;
			boards.set_board( "sp_a1_intro1", quicker, board_status_t::stale, leaderboard::source_t::new_boards, static_cast< std::int64_t >( std::time( nullptr ) ) - 7200 );
			game_state_t state{ };
			state.m_loading = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			const bool rebuilt = std::strcmp( screen.rows( )[ 0 ].m_world_record, "15.00" ) == 0 && std::strstr( screen.board_panel( ).m_note, "2 h ago" ) != nullptr;

			screen.key( ui_key::b );
			const bool back = !screen.board_shown( );

			// the PB history tab and the board tab take turns.
			screen.show_history( true );
			const bool history = screen.history_shown( ) && !screen.board_shown( );
			screen.show_board( true );
			const bool swapped = screen.board_shown( ) && !screen.history_shown( ) && screen.board_panel( ).m_count > 0;
			screen.show_history( true );
			screen.show_board( false );
			const bool runs = !screen.board_shown( ) && !screen.history_shown( ) && screen.board_panel( ).m_count == 0;

			screen.remove( );
			boards.remove( );
			store.close( );
			return table && shown && actions_ran && rebuilt && back && history && swapped && runs;
		}

		constexpr test_t tests[]{
		    { "boards map ids", test_board_maps },
		    { "boards panel rows", test_panel_rows },
		    { "boards panel text", test_panel_text },
		    { "boards requests", test_boards_requests },
		    { "boards offline and cache", test_boards_offline },
		    { "boards player pbs", test_boards_player_pbs },
		    { "boards watch", test_boards_watch },
		    { "boards run cache", test_run_cache },
		    { "boards compare against a run", test_boards_compare },
		    { "boards compare feeds the timer", test_boards_compare_timer },
		    { "boards demo watch", test_demo_watch },
		    { "boards demo watch opens above the menu", test_demo_watch_above_menu },
		    { "boards playback controls", test_playback_controls },
		    { "boards cm board tab", test_cm_board_tab },
		};
	}

	// boards tests go here, in this file only.
	test_table_t boards_tests( ) noexcept {
		return make_table( tests );
	}
}
