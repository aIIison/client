#include "board_maps.h"
#include "boards/board_panel.h"
#include "boards/board_runs.h"
#include "boards/boards.h"
#include "boards_test_support.h"
#include "clock.h"
#include "cm_maps.h"
#include "config.h"
#include "elements/fit_table.h"
#include "elements/row_window.h"
#include "leaderboard.h"
#include "menus/menu_model.h"
#include "render/avatar_cache.h"
#include "render/ui_images.h"
#include "run/timer.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		std::vector< leaderboard::board_entry_t > sp_board( ) {
			const std::string                         body = fixture( "map_sp_47458.json" );
			std::vector< leaderboard::board_entry_t > entries;
			leaderboard::parse_sp_board( body.data( ), body.size( ), entries );

			return entries;
		}

		// a coop demo whose sign-on says the recording player was robot.
		std::string coop_demo( robot_t robot ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_doors", 10 );
			add_player( bytes, robot == robot_t::blue ? 0 : 1, 2 );
			add_frame( bytes, sdk::dem_stop, 10 );

			return { bytes.begin( ), bytes.end( ) };
		}

		std::string squeeze( const char* name ) {
			std::string out;

			for( ; *name; ++name ) {
				if( *name != ' ' )
					out += lowercase( *name );
			}

			return out;
		}

		// does a board map of this id have the chamber's name, in a chapter of the chamber's mode?
		bool matches_board_map( const std::vector< leaderboard::map_t >&     maps,
		                        const std::vector< leaderboard::chapter_t >& chapters, const cm_map_t& chamber ) {
			const char* id      = boards::board_map_id( chamber.m_file );
			bool        matched = false;

			for( const leaderboard::map_t& map : maps ) {
				if( !id || std::strcmp( map.m_steam_id, id ) != 0 )
					continue;

				// the mode is on the map's chapter.
				bool multiplayer{ };

				for( const leaderboard::chapter_t& chapter : chapters ) {
					if( chapter.m_id == map.m_chapter_id )
						multiplayer = chapter.m_multiplayer;
				}

				matched = squeeze( map.m_name ) == squeeze( chamber.m_name ) &&
				          multiplayer == ( chamber.m_mode == cm_mode_t::coop );
			}

			return matched;
		}

		// every chamber has its board id, and the id is the boards' own map of
		// that name (spaces and case aside) in a chapter of the same mode.
		bool test_board_maps( ) {
			// the boards' own maps and chapters.
			const std::string                     maps_body     = fixture( "maps.json" );
			const std::string                     chapters_body = fixture( "chapters.json" );
			std::vector< leaderboard::map_t >     maps;
			std::vector< leaderboard::chapter_t > chapters;

			if( !leaderboard::parse_maps( maps_body.data( ), maps_body.size( ), maps ) ||
			    !leaderboard::parse_chapters( chapters_body.data( ), chapters_body.size( ), chapters ) )
				return false;

			// the table covers every chamber, and knows nothing else.
			if( boards::board_map_count != cm_map_count || boards::board_map_id( "sp_a1_intro3" ) == nullptr ||
			    std::strcmp( boards::board_map_id( "sp_a1_intro3" ), "47458" ) != 0 ||
			    boards::board_map_id( "sp_a2_bts6" ) != nullptr || boards::board_map_id( nullptr ) != nullptr )
				return false;

			// each chamber's id is a board map of the same name and mode.
			for( std::size_t index = 0; index < cm_map_count; ++index ) {
				const cm_map_t& chamber = cm_maps[ index ];
				if( !matches_board_map( maps, chapters, chamber ) ) {
					std::printf( "board map: %s has no matching board id\n", chamber.m_file );
					return false;
				}
			}

			return true;
		}

		// a window of the board: the places from first on, the player
		// marked, first kept on the board; a short board shows whole.
		bool test_panel_rows( ) {
			const auto entries = sp_board( );
			if( entries.size( ) != 8 )
				return false;

			// the recorded board is short: every place shows, whatever first asks.
			std::array< boards::board_row_t, boards::max_window_rows > rows{ };
			std::int32_t                                               first = 5;

			const std::size_t top = boards::build_window( entries.data( ), entries.size( ), "76561198254956991", first,
			                                              rows.data( ), rows.size( ) );
			const bool        own = top == 8 && first == 0 && rows[ 3 ].m_you && !rows[ 0 ].m_you &&
			                 std::strcmp( rows[ 0 ].m_name, "i spider" ) == 0 &&
			                 std::strcmp( rows[ 0 ].m_time, "22.43" ) == 0 &&
			                 std::strcmp( rows[ 0 ].m_rank, "#1" ) == 0 && rows[ 0 ].m_has_demo[ 0 ] &&
			                 !rows[ 0 ].m_has_demo[ 1 ] && rows[ 0 ].m_has_video[ 0 ] && !rows[ 0 ].m_has_video[ 1 ] &&
			                 rows[ 7 ].m_entry == 7;

			// each runner's SteamID64, as a number the avatar cache asks for; then an unknown player.
			const bool ids = rows[ 3 ].m_ids[ 0 ] == 76561198254956991ull && rows[ 3 ].m_ids[ 1 ] == 0 &&
			                 rows[ 0 ].m_avatars[ 0 ][ 0 ] == '\0';

			const std::size_t none = boards::build_window( entries.data( ), entries.size( ), "", first, rows.data( ),
			                                               rows.size( ) );

			// a long board: the window from first on, each place in its slot (place % 24), so a
			// window that slides keeps the rows it still holds where they are.
			const auto board         = long_board( 500 );
			first                    = 130;
			const std::size_t middle = boards::build_window( board.data( ), board.size( ), "1000142", first,
			                                                 rows.data( ), rows.size( ) );
			const bool        window = middle == boards::max_window_rows && first == 130 &&
			                    std::strcmp( rows[ 10 ].m_rank, "#131" ) == 0 && rows[ 21 ].m_you &&
			                    rows[ 21 ].m_entry == 141 && !rows[ 20 ].m_you && rows[ 9 ].m_entry == 153;

			// slide the window on by four.
			first = 134;
			boards::build_window( board.data( ), board.size( ), "1000142", first, rows.data( ), rows.size( ) );
			const bool slid = rows[ 21 ].m_entry == 141 && rows[ 10 ].m_entry == 154 && rows[ 14 ].m_entry == 134 &&
			                  rows[ 13 ].m_entry == 157;

			// past the end: the last full window.
			first                  = 490;
			const std::size_t last = boards::build_window( board.data( ), board.size( ), "1000500", first, rows.data( ),
			                                               rows.size( ) );
			const bool        ends = last == boards::max_window_rows &&
			                  first == 500 - static_cast< std::int32_t >( boards::max_window_rows ) &&
			                  rows[ 19 ].m_you && std::strcmp( rows[ 19 ].m_rank, "#500" ) == 0;

			// before the start: the top.
			first             = -4;
			const bool starts = boards::build_window( board.data( ), board.size( ), "", first, rows.data( ),
			                                          rows.size( ) ) == boards::max_window_rows &&
			                    first == 0 && rows[ 0 ].m_entry == 0;

			// each window as expected, and a player is found by profile alone.
			return own && ids && none == 8 && window && slid && ends && starts &&
			       boards::find_entry( board.data( ), board.size( ), "1000142" ) == 141 &&
			       boards::find_entry( board.data( ), board.size( ), "" ) == -1;
		}

		// a fake Steam for the board's pictures: ids 1 and 2 have one, 3 never.
		struct picture_log_t {
			int m_asks[ 4 ]{ };
		};

		// the fake Steam's answer: id 3 has no picture.
		avatar_status_t picture_of( void* context, std::uint64_t id, avatar_t& out ) {
			++static_cast< picture_log_t* >( context )->m_asks[ id ];

			if( id == 3 )
				return avatar_status_t::none;

			out.m_width  = 1;
			out.m_height = 1;

			return avatar_status_t::ready;
		}

		// the rows' runners get their pictures once each, however many rows list them; a
		// runner without an id or a picture keeps the neutral square; pictures are freed
		// when the board closes.
		bool test_row_avatars( ) {
			picture_log_t log;
			AvatarCache   cache;
			cache.set_source( &picture_of, &log );

			// three rows, four runners.
			std::array< boards::board_row_t, 3 > rows{ };
			rows[ 0 ].m_ids[ 0 ] = 1;
			rows[ 0 ].m_ids[ 1 ] = 2;
			rows[ 1 ].m_ids[ 0 ] = 2;  // a runner on two rows
			rows[ 2 ].m_ids[ 0 ] = 3;

			// asking for the rows' pictures only queues them.
			const std::size_t images = ui_image_count( );
			request_row_avatars( cache, rows.data( ), rows.size( ) );
			const bool waits = log.m_asks[ 1 ] == 0 && cache.pending( ) == 3;  // Steam is asked on the frames, not here

			// a frame fetches them, and the rows show them.
			cache.tick( 0.0f );
			show_row_avatars( cache, rows.data( ), rows.size( ) );
			const bool asked = log.m_asks[ 1 ] == 1 && log.m_asks[ 2 ] == 1 && log.m_asks[ 3 ] == 1 &&
			                   cache.ready( ) == 2 && ui_image_count( ) == images + 2;
			const bool shown = rows[ 0 ].m_avatars[ 0 ][ 0 ] == '?' &&
			                   std::strcmp( rows[ 0 ].m_avatars[ 1 ], rows[ 1 ].m_avatars[ 0 ] ) == 0 &&
			                   rows[ 2 ].m_avatars[ 0 ][ 0 ] == '\0' && rows[ 0 ].m_avatars[ 1 ][ 0 ] != '\0';

			// the board built again: nobody is asked again.
			request_row_avatars( cache, rows.data( ), rows.size( ) );
			const bool kept = log.m_asks[ 1 ] == 1 && log.m_asks[ 2 ] == 1 && log.m_asks[ 3 ] == 1;

			// closing the board frees the pictures.
			cache.release( );
			return waits && asked && shown && kept && ui_image_count( ) == images && cache.ready( ) == 0;
		}

		// a board's pictures, paced and capped: every id but 0 has
		// one; the fake counts Steam's asks and keeps the images it was given.
		struct paced_log_t {
			std::array< std::int32_t, 512 > m_asks{ };
			std::size_t                     m_images{ };
			std::size_t                     m_most{ };
			bool                            m_pending{ };  // Steam is still fetching every picture

			static avatar_status_t load( void* context, std::uint64_t id, avatar_t& out ) {
				auto& log = *static_cast< paced_log_t* >( context );
				++log.m_asks[ static_cast< std::size_t >( id ) ];

				if( log.m_pending )
					return avatar_status_t::pending;

				out.m_width  = 1;
				out.m_height = 1;

				return avatar_status_t::ready;
			}

			static bool add_image( void* context, const char*, std::int32_t, std::int32_t, const std::uint8_t* ) {
				auto& log  = *static_cast< paced_log_t* >( context );
				log.m_most = std::max( log.m_most, ++log.m_images );

				return true;
			}

			static void remove_image( void* context, const char* ) {
				--static_cast< paced_log_t* >( context )->m_images;
			}

			AvatarCache::images_t images( ) {
				AvatarCache::images_t out{ };
				out.m_context = this;
				out.m_add     = &add_image;
				out.m_remove  = &remove_image;

				return out;
			}

			std::int32_t asks( ) const {
				std::int32_t total = 0;

				for( const std::int32_t each : m_asks )
					total += each;

				return total;
			}
		};

		// 64 new runners: no frame asks Steam for more than the budget, and the list updates once.
		bool loads_are_paced( paced_log_t& log, AvatarCache& cache, const std::array< std::uint64_t, 256 >& ids ) {
			// asking only queues them.
			cache.request( ids.data( ), 64 );
			bool paced = log.asks( ) == 0;

			// each frame asks no more than the budget.
			std::size_t frames = 0;
			for( ; cache.pending( ) > 0 && frames < 100; ++frames ) {
				const std::int32_t before = log.asks( );
				cache.tick( 1.0f / 60.0f );
				paced = paced && log.asks( ) - before <= static_cast< std::int32_t >( AvatarCache::loads_per_tick );
			}

			paced = paced && frames == 64 / AvatarCache::loads_per_tick && cache.ready( ) == 64 && log.m_images == 64;

			// the list shows the burst once it settled, in one update.
			const bool shown = cache.take_arrivals( ) && !cache.take_arrivals( );

			// idle: nothing waits, nothing is asked.
			const std::int32_t settled = log.asks( );
			const bool         idle    = !cache.tick( 1.0f ) && log.asks( ) == settled;

			return paced && shown && idle;
		}

		// the runners in view come first; more runners than the cache holds push the oldest out.
		bool cache_keeps_the_listed( paced_log_t& log, AvatarCache& cache,
		                             const std::array< std::uint64_t, 256 >& ids ) {
			// the in-view runners are asked for first, in the list's order.
			cache.request( ids.data( ) + 100, 8 );
			cache.tick( 0.0f );

			// a list just bound shows them later, with its next rows or once it settles.
			const bool order = log.m_asks[ 101 ] == 1 && log.m_asks[ 104 ] == 1 && log.m_asks[ 105 ] == 0 &&
			                   !cache.take_arrivals( );

			// scrolled on: the next window's pictures, the earlier ones kept while there is room;
			// never more than capacity, the longest unlisted freed first.
			for( std::size_t window = 0; window < 4; ++window ) {
				cache.request( ids.data( ) + 64 + window * 48, 48 );

				for( std::size_t frame = 0; frame < 20; ++frame )
					cache.tick( 1.0f / 60.0f );
			}

			const bool capped = cache.size( ) == AvatarCache::capacity && log.m_most <= AvatarCache::capacity &&
			                    log.m_images == cache.ready( ) && cache.source( 64 + 3 * 48 + 1 )[ 0 ] == '?' &&
			                    cache.source( 1 )[ 0 ] == '\0';

			// scrolling back to a kept picture shows it without asking Steam.
			const std::int32_t asked = log.m_asks[ 64 + 2 * 48 + 1 ];
			cache.request( ids.data( ) + 64 + 2 * 48, 1 );
			const bool kept = cache.source( 64 + 2 * 48 + 1 )[ 0 ] == '?' && cache.pending( ) == 0 &&
			                  log.m_asks[ 64 + 2 * 48 + 1 ] == asked;

			return order && capped && kept;
		}

		// a runner who scrolls away while Steam still fetches them is dropped.
		bool scrolled_past_is_dropped( paced_log_t& log, AvatarCache& cache ) {
			// a runner Steam is still fetching who scrolls away is dropped.
			log.m_pending = true;
			const std::uint64_t far[]{ 401, 402, 403 };
			cache.request( far, 2 );
			cache.tick( 0.0f );
			const bool waiting = cache.pending( ) == 2;
			cache.request( far + 2, 1 );
			const bool dropped = cache.source( 401 )[ 0 ] == '\0' && cache.pending( ) == 1;

			return waiting && dropped;
		}

		bool test_avatar_pacing( ) {
			paced_log_t log;
			AvatarCache cache;
			cache.set_source( &paced_log_t::load, &log );
			cache.set_images( log.images( ) );

			// more runners than the cache holds.
			std::array< std::uint64_t, 256 > ids{ };

			for( std::size_t at = 0; at < ids.size( ); ++at )
				ids[ at ] = at + 1;

			if( !loads_are_paced( log, cache, ids ) || !cache_keeps_the_listed( log, cache, ids ) ||
			    !scrolled_past_is_dropped( log, cache ) )
				return false;

			// closing frees every image.
			cache.release( );

			return log.m_images == 0;
		}

		// a chamber list's density: the tallest rows that all fit,
		// from the list's height. Chapter 1 (9 chambers) and chapter 8 (11)
		// get the same rows when both fit, whatever their count.
		bool test_table_density( ) {
			// 9 roomy rows need 9 * 58 - 2 = 520dp; 11 need 636dp.
			const bool same = table_density( 9, 700.0f ) == table_density_t::roomy &&
			                  table_density( 11, 700.0f ) == table_density_t::roomy;
			const bool edge = table_density( 11, 636.0f ) == table_density_t::roomy &&
			                  table_density( 11, 635.0f ) == table_density_t::regular;

			// 11 regular rows need 460dp; below that they go dense (and scroll).
			const bool regular = table_density( 11, 460.0f ) == table_density_t::regular &&
			                     table_density( 11, 459.0f ) == table_density_t::dense;

			// many rows in a low list are dense, none are roomy.
			const bool tiny = table_density( 40, 300.0f ) == table_density_t::dense &&
			                  table_density( 0, 10.0f ) == table_density_t::roomy;
			if( !( same && edge && regular && tiny ) )
				std::printf( "  same=%d edge=%d regular=%d tiny=%d\n", same, edge, regular, tiny );

			return same && edge && regular && tiny;
		}

		// the row window: which window of a long list stays bound as it scrolls.
		bool test_row_window( ) {
			// centred on the view, the window stays.
			const bool stays = row_window_first( 500, 32, 0, 0, 12 ) == 0 &&
			                   row_window_first( 500, 32, 10, 20, 32 ) == 10;

			// else it slides toward the centre a few rows a frame,
			const bool slides = row_window_first( 500, 32, 20, 20, 32 ) == 20 - row_window_step &&
			                    row_window_first( 500, 32, 0, 25, 37 ) == row_window_step &&
			                    row_window_first( 500, 32, 13, 25, 37 ) == 15;

			// and jumps at once only when it no longer covers the view.
			const bool jumps = row_window_first( 500, 32, 0, 300, 312 ) == 290;

			// it stays on the list at both ends, and on a short or empty one.
			const bool ends = row_window_first( 500, 32, 468, 490, 500 ) == 468 &&
			                  row_window_first( 500, 32, 0, 495, 501 ) == 468;
			const bool short_ = row_window_first( 10, 32, 0, 0, 10 ) == 0 && row_window_first( 0, 32, 0, 0, 0 ) == 0;

			// a row keeps its slot however the window slides.
			const bool slots = row_window_slot( 141, 32 ) == 13 && row_window_slot( 173, 32 ) == 13 &&
			                   row_window_slot( 5, 32 ) == 5 && row_window_slot( -1, 32 ) == 0;

			// a jump binds the window centred on its row, kept on the list.
			const bool around = row_window_around( 500, 32, 141 ) == 125 && row_window_around( 500, 32, 0 ) == 0 &&
			                    row_window_around( 500, 32, 499 ) == 468 && row_window_around( 10, 32, 5 ) == 0;

			return stays && slides && jumps && ends && short_ && slots && around;
		}

		// times as the timer shows them, through ticks and back.
		bool board_times_round_trip( ) {
			// at 60 ticks a second only some hundredths are times a tick count truncates to (0.02 is not).
			char      time[ 16 ];
			bool      round_trip = true;
			const int scores[]{ 2243, 2253, 941, 13391, 1, 0 };

			for( const int score : scores ) {
				timer::format_time( ticks_from_centiseconds( score, default_interval_per_tick ), time, sizeof( time ) );
				round_trip = round_trip &&
				             ticks_to_centiseconds( ticks_from_centiseconds( score, default_interval_per_tick ),
				                                    default_interval_per_tick ) == score;
			}

			timer::format_time( ticks_from_centiseconds( 13391, default_interval_per_tick ), time, sizeof( time ) );

			return round_trip && std::strcmp( time, "2:13.91" ) == 0;
		}

		// a run's video and demo, from the ids the board gives.
		bool board_run_links( ) {
			// YouTube with its start time, else the autorender.
			const auto entries = sp_board( );
			char       url[ 160 ];
			const bool youtube = boards::video_url( entries[ 0 ], 0, url, sizeof( url ) ) &&
			                     std::strcmp( url, "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" ) == 0;
			const bool render = boards::video_url( entries[ 1 ], 0, url, sizeof( url ) ) &&
			                    std::strcmp( url, "https://autorender.portal2.sr/videos/F5LbtfazwuA" ) == 0;

			// an id that isn't one is refused, so nothing odd reaches the URL.
			leaderboard::board_entry_t odd = entries[ 0 ];
			copy_text( odd.m_runners[ 0 ].m_youtube_id, "abc\" --x" );
			copy_text( odd.m_runners[ 0 ].m_autorender_id, "../../x" );
			const bool refused = !boards::video_url( odd, 0, url, sizeof( url ) ) && url[ 0 ] == '\0';
			copy_text( odd.m_runners[ 0 ].m_youtube_id, "abc?start=1;x" );
			copy_text( odd.m_runners[ 0 ].m_autorender_id, "" );
			const bool bad_start = !boards::video_url( odd, 0, url, sizeof( url ) );

			// a coop run's players each have their own: the second runner's alone,
			// and none past the run's runners.
			leaderboard::board_entry_t pair = entries[ 1 ];
			pair.m_runner_count             = 2;
			copy_text( pair.m_runners[ 0 ].m_autorender_id, "" );
			copy_text( pair.m_runners[ 1 ].m_youtube_id, "XyZ_12-ab" );
			const bool per_player = !boards::video_url( pair, 0, url, sizeof( url ) ) &&
			                        boards::video_url( pair, 1, url, sizeof( url ) ) &&
			                        std::strcmp( url, "https://www.youtube.com/watch?v=XyZ_12-ab" ) == 0 &&
			                        !boards::video_url( entries[ 0 ], 1, url, sizeof( url ) ) &&
			                        !boards::video_url( pair, 2, url, sizeof( url ) );

			// the demo id from the board the run came from.
			const leaderboard::runner_t* runner = boards::demo_runner( entries[ 0 ] );
			const bool                   demo   = runner && runner->m_demo_id == 166711;

			return youtube && render && refused && bad_start && per_player && demo;
		}

		// the panel's line about the player's rank, and its note about the board's age.
		bool panel_rank_and_note( ) {
			// the board's line says how many runs it has; the rank itself is the panel's Board rank.
			char rank[ 48 ];
			char note[ 96 ];
			boards::format_rank( 142, 2311, true, rank, sizeof( rank ) );
			const bool ranked = std::strcmp( rank, "2,311 runs on the board" ) == 0;
			boards::format_rank( 0, 2311, true, rank, sizeof( rank ) );
			bool unranked = std::strcmp( rank, "2,311 runs, none of them yours" ) == 0;
			boards::format_rank( 0, 1, false, rank, sizeof( rank ) );
			unranked = unranked && std::strcmp( rank, "Load a map once to show your place" ) == 0;

			// a fresh board needs no note; an old or missing one says so.
			boards::format_note( board_status_t::ok, leaderboard::source_t::new_boards, true, 10, note,
			                     sizeof( note ) );
			const bool fresh = note[ 0 ] == '\0';
			boards::format_note( board_status_t::stale, leaderboard::source_t::new_boards, true, 3 * 3600, note,
			                     sizeof( note ) );
			const bool stale = std::strstr( note, "Offline" ) && std::strstr( note, "3 h ago" );
			boards::format_note( board_status_t::offline, leaderboard::source_t::new_boards, false, 0, note,
			                     sizeof( note ) );
			const bool offline = std::strcmp( note, "The boards are offline." ) == 0;

			return ranked && unranked && fresh && stale && offline;
		}

		bool test_panel_text( ) {
			return board_times_round_trip( ) && board_run_links( ) && panel_rank_and_note( );
		}

		bool standing_known( boards::Boards& boards ) {
			const leaderboard::standing_t* standing = boards.standing( );

			return standing && standing->m_overall.m_place == 19 && standing->m_peak.m_overall > 21000.0f;
		}

		// the player's points, and the most they ever had: asked for once, both there in the end, gone with the player.
		bool test_boards_standing( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// no player yet, so nothing to ask.
			const bool nobody = !rig.m_boards.standing( ) && !rig.m_boards.standing_pending( );

			// their scores, their peak and their standing.
			rig.m_boards.set_steam_id( 76561198254956991ULL );
			const bool asked   = !rig.m_boards.standing( ) && rig.m_boards.standing_pending( );
			const bool arrived = wait_until( rig.m_boards, [ & ] { return standing_known( rig.m_boards ); } );
			const bool once    = rig.m_network.m_requests == 3;

			// another player doesn't get them.
			rig.m_boards.set_steam_id( 76561198795823814ULL );

			return nobody && asked && arrived && once && !rig.m_boards.standing( );
		}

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
			const bool        peeked   = !rig.m_boards.peek( "sp_a1_intro3", entry ) &&
			                    wait_revision( rig.m_boards, revision ) &&
			                    !rig.m_boards.peek( "sp_a1_intro3", entry ) && rig.m_network.m_requests == 0;

			// the browser: the chamber's board and the player's times; the player is hero, fourth.
			rig.m_boards.set_steam_id( 76561198254956991ULL );
			const bool            waiting = !rig.m_boards.lookup( "sp_a1_intro3", entry );
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a1_intro3", panel );
			const bool loading = panel.m_loading && panel.m_count == 0;
			const bool arrived =
			    wait_until( rig.m_boards,
			                [ & ] {
				                return rig.m_boards.lookup( "sp_a1_intro3", entry ) &&
				                       entry.m_world_record_ticks != no_time && rig.m_network.m_requests == 2;
			                } ) &&
			    entry.m_world_record_ticks == ticks_from_centiseconds( 2243, default_interval_per_tick ) &&
			    entry.m_rank == 4 && rig.m_network.m_urls.find( "/map/sp/47458" ) != std::string::npos &&
			    rig.m_network.m_urls.find( "/profile/scores/76561198254956991" ) != std::string::npos;
			rig.m_boards.panel( "sp_a1_intro3", panel );
			const bool shown = !panel.m_loading && panel.m_count == 8 && panel.m_rows[ 3 ].m_you &&
			                   std::strcmp( panel.m_rank, "8 runs on the board" ) == 0 && panel.m_note[ 0 ] == '\0';

			// asking again within the time-to-live sends nothing.
			for( int again = 0; again < 5; ++again )
				rig.m_boards.lookup( "sp_a1_intro3", entry );

			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			rig.m_boards.poll( );
			const bool cached = rig.m_network.m_requests == 2;

			// the Steam ID is remembered in the config.
			const setting_id_t id         = rig.m_config.find( boards::Boards::steam_id_setting );
			const bool         remembered = id != invalid_setting &&
			                        std::strcmp( rig.m_config.text( id ), "76561198254956991" ) == 0;

			// coop boards go to their own endpoint.
			revision = rig.m_boards.revision( );
			rig.m_boards.lookup( "mp_coop_doors", entry );
			const bool coop = wait_revision( rig.m_boards, revision ) &&
			                  rig.m_network.m_last_url.find( "/map/coop/" ) != std::string::npos;

			// off: nothing is known or asked.
			rig.m_boards.set_enabled( false );
			const int  before = rig.m_network.m_requests;
			const bool off    = !rig.m_boards.lookup( "sp_a1_intro4", entry ) && rig.m_network.m_requests == before;

			return quiet && peeked && waiting && loading && arrived && shown && cached && remembered && coop && off;
		}

		// the board PB the store has for the chamber.
		std::int32_t stored_board_pb( Store& store, const char* map ) {
			chamber_stats_t stats{ };
			store.chamber( map, timer::cm_category, stats );

			return stats.m_board_pb_ticks;
		}

		// asks for Turret Intro's board time, and says whether the store has it yet.
		bool turret_pb_known( boards_rig_t& rig, cm::board_entry_t& entry ) {
			rig.m_boards.lookup( "sp_a2_turret_intro", entry );

			return stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) != no_time;
		}

		// the board PBs reach the store, and the shown chamber's history, each asked once per time-to-live.
		bool player_pbs_arrive( boards_rig_t& rig ) {
			// i spider: Turret Intro 14.75 on the board, and a coop time.
			rig.m_boards.set_steam_id( 76561198795823814ULL );
			cm::board_entry_t  entry{ no_time, 0 };
			const std::int32_t turret = ticks_from_centiseconds( 1475, default_interval_per_tick );
			const bool         times  = wait_until( rig.m_boards, [ & ] { return turret_pb_known( rig, entry ); } ) &&
			                   stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) == turret &&
			                   stored_board_pb( rig.m_store, "mp_coop_paint_longjump_intro" ) ==
			                       ticks_from_centiseconds( 3753, default_interval_per_tick );

			// the history: the current time at once,
			cm::pb_record_t   records[ 64 ]{ };
			const std::size_t first = rig.m_boards.history( "sp_a2_turret_intro", records, 64 );
			const bool        now   = first == 1 && records[ 0 ].m_ticks == turret && records[ 0 ].m_board &&
			                 records[ 0 ].m_set_at == parse_utc( "2026-10-24T14:48:15" );

			// then the changelog with it (19 runs, the banned one left out).
			const auto history = [ & ] { return rig.m_boards.history( "sp_a2_turret_intro", records, 64 ); };
			const bool changes =
			    wait_until( rig.m_boards, [ & ] { return history( ) > 1; } ) && history( ) == 20 &&
			    records[ 0 ].m_ticks == turret &&
			    records[ 18 ].m_ticks == ticks_from_centiseconds( 2180, default_interval_per_tick ) &&
			    rig.m_network.m_urls.find( "/changelog?profile_number=76561198795823814&chamber=47756&limit=64" ) !=
			        std::string::npos;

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

			return times && now && changes && coop && once;
		}

		// another Steam ID or the boards off drops the times; offline the cache stands in.
		bool player_pbs_follow( boards_rig_t& rig ) {
			cm::board_entry_t  entry{ no_time, 0 };
			cm::pb_record_t    records[ 64 ]{ };
			const std::int32_t turret = ticks_from_centiseconds( 1475, default_interval_per_tick );

			// another player: nothing known of them until their answers come.
			rig.m_boards.set_steam_id( 76561198254956991ULL );
			const bool dropped = stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) == no_time &&
			                     rig.m_boards.history( "sp_a2_turret_intro", records, 64 ) == 0;

			// offline, later: i spider again, from the cache; nothing errors.
			wait_until( rig.m_boards, [ & ] {
				return rig.m_network.m_urls.find( "/profile/scores/76561198254956991" ) != std::string::npos;
			} );
			rig.m_network.m_online = false;
			g_board_now += Leaderboard::profile_ttl * 10;
			rig.m_boards.set_steam_id( 76561198795823814ULL );
			const auto cached = [ & ] {
				return turret_pb_known( rig, entry ) && rig.m_boards.history( "sp_a2_turret_intro", records, 64 ) == 20;
			};

			const bool offline = wait_until( rig.m_boards, cached ) &&
			                     stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) == turret &&
			                     !rig.m_leaderboard.online( );

			// the leaderboards row off takes them out of the store; on brings them back.
			rig.m_boards.set_enabled( false );
			const bool off = stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) == no_time;
			rig.m_boards.set_enabled( true );
			const bool on = stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) == turret;

			return dropped && offline && off && on;
		}

		// the player's own times: PBs stored as board PBs and the chamber's history, kept right afterwards.
		bool test_boards_player_pbs( ) {
			boards_rig_t rig;

			return rig.start( ) && player_pbs_arrive( rig ) && player_pbs_follow( rig );
		}

		// a finished run of Turret Intro.
		void record_turret_pb( Store& store, std::int32_t ticks, std::int64_t at ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, "sp_a2_turret_intro" );
			copy_text( attempt.m_category, timer::cm_category );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = at;
			store.record_attempt( attempt, nullptr, 0 );
		}

		// a start with a remembered Steam ID asks for the board times with no board screen open, so the main
		// menu's cards show a better board PB; the menu rebuilds when the revision moves.
		bool test_boards_menu_pb( ) {
			// a remembered Steam ID.
			boards_rig_t rig;
			rig.m_config.add( { boards::Boards::steam_id_setting, "client", "Leaderboards", "Your Steam ID", "",
			                    setting_type_t::text, 0, 0, 0, "76561198795823814" } );

			const std::uint32_t before = rig.m_boards.revision( );

			if( !rig.start( ) )
				return false;

			// local Turret Intro PBs, both slower than the board's 14.75.
			record_turret_pb( rig.m_store, ticks_from_centiseconds( 1600, default_interval_per_tick ), 1000 );
			record_turret_pb( rig.m_store, ticks_from_centiseconds( 1550, default_interval_per_tick ), 1100 );

			// before the answer (nothing polls the boards yet): the local PB, once the store's
			// worker has it, and Recent PBs lists its newest (one row per chamber).
			menu::menu_view_t view{ };
			for( int attempt = 0; attempt < 500 && std::strcmp( view.m_pb, "15.50" ) != 0; ++attempt ) {
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
				menu::build_view( rig.m_store, "sp_a2_turret_intro", 1200, no_time, view );
			}

			const bool local = std::strcmp( view.m_pb, "15.50" ) == 0 && view.m_recent_count == 1 &&
			                   std::strcmp( view.m_recent[ 0 ].m_time, "15.50" ) == 0;

			// the answer arrives with no lookup, history or peek: the board PB takes over the card,
			// and the local PBs it beat leave Recent PBs.
			const bool asked = wait_revision( rig.m_boards, before ) &&
			                   rig.m_network.m_urls.find( "/profile/scores/76561198795823814" ) != std::string::npos;
			const bool arrived = wait_until(
			    rig.m_boards, [ & ] { return stored_board_pb( rig.m_store, "sp_a2_turret_intro" ) != no_time; } );
			menu::build_view( rig.m_store, "sp_a2_turret_intro", 1200, no_time, view );
			const bool board = std::strcmp( view.m_pb, "14.75" ) == 0 && view.m_recent_count == 0;

			return local && asked && arrived && board;
		}

		// waits for the leaderboard's answer to the request.
		bool take_answer( Leaderboard& board, board_request_id_t id, board_result_t& result ) {
			bool taken = false;

			for( int attempt = 0; attempt < 500 && !taken; ++attempt ) {
				taken = board.take_result( result ) && result.m_id == id;

				if( !taken )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return taken;
		}

		// offline with nothing cached: a quiet note, no places; a later
		// start reads the cache for the menu without the network.
		bool test_boards_offline( ) {
			boards_rig_t rig;
			rig.m_network.m_online = false;

			if( !rig.start( ) )
				return false;

			// ask for a board while offline: a quiet note.
			cm::board_entry_t     entry{ no_time, 0 };
			boards::board_panel_t panel{ };
			const std::uint32_t   revision = rig.m_boards.revision( );
			rig.m_boards.lookup( "sp_a1_intro3", entry );
			const bool answered = wait_revision( rig.m_boards, revision );
			rig.m_boards.panel( "sp_a1_intro3", panel );
			const bool quiet = answered && !panel.m_loading && panel.m_count == 0 &&
			                   std::strcmp( panel.m_note, "The boards are offline." ) == 0 &&
			                   !rig.m_boards.lookup( "sp_a1_intro3", entry );

			// the pause after the failed try is over.
			g_board_now += Leaderboard::ask_again_after;

			// the cache, however old, is what the menu reads.
			rig.m_network.m_online         = true;
			Leaderboard&             board = rig.m_leaderboard;
			board_result_t           result;
			const board_request_id_t fetched = board.request_sp_board( "47458" );

			const bool filled = take_answer( board, fetched, result ) && result.m_status == board_status_t::ok;

			// much later, the cached board is read without the network.
			g_board_now += Leaderboard::board_ttl * 10;
			const int                requests = rig.m_network.m_requests;
			const board_request_id_t cached   = board.request_cached_board( "47458", false );

			bool read = take_answer( board, cached, result );

			const bool from_cache = read && result.m_status == board_status_t::stale && !result.m_entries.empty( ) &&
			                        rig.m_network.m_requests == requests;

			// a board never fetched has nothing cached.
			const board_request_id_t missing = board.request_cached_board( "47455", false );
			read                             = take_answer( board, missing, result );

			const bool nothing = read && result.m_status == board_status_t::offline &&
			                     rig.m_network.m_requests == requests;

			return quiet && filled && from_cache && nothing;
		}

		// the recorded partner's demo on Doors, once its board and its download are in.
		boards::run_status_t doors_partner( boards_rig_t& rig, robot_t robot ) {
			char                 path[ 512 ];
			boards::run_status_t status{ };

			for( int attempt = 0; attempt < 500; ++attempt ) {
				status = rig.m_boards.partner_demo( "mp_coop_doors", timer::comparison_t::board_run, robot, path,
				                                    sizeof( path ), nullptr );

				const bool waits = status == boards::run_status_t::unknown ||
				                   status == boards::run_status_t::downloading;
				if( !waits )
					break;

				rig.m_boards.poll( );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return status;
		}

		// an older run's board doesn't say who was which robot: the partner's demo does, and players who turn
		// out to be the other robot change places, their videos with them.
		bool test_boards_coop_players( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			rig.m_boards.set_board( "mp_coop_doors", coop_board( 3, false ), board_status_t::ok,
			                        leaderboard::source_t::new_boards,
			                        static_cast< std::int64_t >( std::time( nullptr ) ) );

			// the first player of the second run was blue: they stay first.
			rig.m_network.m_demo = coop_demo( robot_t::blue );
			const bool blue      = rig.m_boards.compare( "mp_coop_doors", 1 ) &&
			                  doors_partner( rig, robot_t::blue ) == boards::run_status_t::ready;

			// the first player of the third was orange: they change places.
			rig.m_network.m_demo = coop_demo( robot_t::orange );
			const bool orange    = rig.m_boards.compare( "mp_coop_doors", 2 ) &&
			                    doors_partner( rig, robot_t::orange ) == boards::run_status_t::ready;

			const bool stayed = !rig.m_boards.watch_video( "mp_coop_doors", 1, 0 ) &&
			                    rig.m_boards.watch_video( "mp_coop_doors", 1, 1 ) &&
			                    rig.m_log.m_url == "https://www.youtube.com/watch?v=video2";
			const bool moved = !rig.m_boards.watch_video( "mp_coop_doors", 2, 1 ) &&
			                   rig.m_boards.watch_video( "mp_coop_doors", 2, 0 ) &&
			                   rig.m_log.m_url == "https://www.youtube.com/watch?v=video3";

			if( !( blue && orange && stayed && moved ) )
				std::printf( "  blue=%d orange=%d stayed=%d moved=%d\n", blue, orange, stayed, moved );

			return blue && orange && stayed && moved;
		}

		// a partner that can't come says so instead of being waited for: offline with nothing cached, until Retry
		// download asks again, a board without runs, a map without a board, and the boards off.
		bool test_boards_partner_unavailable( ) {
			boards_rig_t rig;
			rig.m_network.m_online = false;

			if( !rig.start( ) )
				return false;

			// offline, and offline still after a retry.
			const bool offline = doors_partner( rig, robot_t::blue ) == boards::run_status_t::offline;
			const int  asked   = rig.m_network.m_requests;
			rig.m_boards.retry_partner_demo( );
			const bool retried = doors_partner( rig, robot_t::blue ) == boards::run_status_t::offline &&
			                     rig.m_network.m_requests > asked;

			// a board without runs.
			rig.m_boards.set_board( "mp_coop_doors", { }, board_status_t::ok, leaderboard::source_t::new_boards,
			                        static_cast< std::int64_t >( std::time( nullptr ) ) );
			const bool no_runs = doors_partner( rig, robot_t::blue ) == boards::run_status_t::no_demo;

			// a coop map the boards don't have.
			char       path[ 512 ];
			const bool no_board = rig.m_boards.partner_demo( "mp_coop_start", timer::comparison_t::board_run,
			                                                 robot_t::blue, path, sizeof( path ),
			                                                 nullptr ) == boards::run_status_t::no_demo;

			rig.m_boards.set_enabled( false );
			const bool off = doors_partner( rig, robot_t::blue ) == boards::run_status_t::offline;

			if( !( offline && retried && no_runs && no_board && off ) )
				std::printf( "  offline=%d retried=%d no_runs=%d no_board=%d off=%d\n", offline, retried, no_runs,
				             no_board, off );

			return offline && retried && no_runs && no_board && off;
		}

		// --- comparing against a board run ---

		// a run kept per map and run; the least recently used goes first.
		bool test_run_cache( ) {
			// a run taken is kept under its map and demo.
			boards::RunCache        cache;
			const boards::run_key_t first{ 3, 500, leaderboard::source_t::new_boards, 0 };
			const boards::run_key_t other_map{ 4, 500, leaderboard::source_t::new_boards, 0 };
			boards::cached_run_t&   run = cache.take( first );
			run.m_status                = boards::run_status_t::ready;
			run.m_splits.resize( 1 );

			const bool kept = cache.find( first ) && cache.find( first )->m_status == boards::run_status_t::ready &&
			                  !cache.find( other_map ) && cache.take( first ).m_splits.size( ) == 1;

			// eight more runs push the oldest out; the one just used stays.
			for( std::int64_t demo = 1; demo < static_cast< std::int64_t >( boards::RunCache::capacity ); ++demo )
				cache.take( { 5, demo, leaderboard::source_t::new_boards, 0 } );

			cache.take( first );
			cache.take( { 6, 1, leaderboard::source_t::new_boards, 0 } );
			const bool evicted = cache.find( first ) && !cache.find( { 5, 1, leaderboard::source_t::new_boards, 0 } );
			cache.forget( first );
			const bool forgot = !cache.find( first );

			// what the panel says of a run that replayed, and of one that didn't.
			char note[ 96 ];
			boards::format_run_status( boards::run_status_t::ready, 3, false, note, sizeof( note ) );
			const bool ready = text_is( note, "3 splits from the run's demo" );
			boards::format_run_status( boards::run_status_t::not_replayable, 0, false, note, sizeof( note ) );
			const bool fallback = std::strncmp( note, "Final time only: ", 17 ) == 0;

			return kept && evicted && forgot && ready && fallback;
		}

		// a chamber's first answer counts as out until it is in, or too late;
		// while a screen holds its times, answers wait.
		bool test_boards_hold( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			const char*       map = "sp_a1_intro3";
			cm::board_entry_t entry{ };
			const bool        quiet = !rig.m_boards.pending( map );
			rig.m_boards.lookup( map, entry );
			const bool out = rig.m_boards.pending( map ) &&
			                 wait_until( rig.m_boards, [ & ] { return !rig.m_boards.pending( map ); } ) &&
			                 rig.m_boards.lookup( map, entry );

			// another chamber's answer waits for the release.
			const char* next = "sp_a1_intro4";
			rig.m_boards.hold( true );
			rig.m_boards.lookup( next, entry );
			const bool held = wait_until( rig.m_boards, [ & ] { return !rig.m_boards.pending( next ); } ) &&
			                  !rig.m_boards.lookup( next, entry );
			rig.m_boards.hold( false );
			const bool let_in = rig.m_boards.lookup( next, entry );

			// one that takes too long isn't waited for, and the screens hear it.
			const char* late = "sp_a1_intro5";
			rig.m_boards.lookup( late, entry );
			const bool          waits    = rig.m_boards.pending( late );
			const std::uint32_t revision = rig.m_boards.revision( );
			g_board_now += boards::Boards::first_answer_limit;
			const bool gave_up = !rig.m_boards.pending( late );
			rig.m_boards.poll( );

			return quiet && out && held && let_in && waits && gave_up && rig.m_boards.revision( ) != revision;
		}

		bool test_held_board_panel( ) {
			boards_rig_t rig;
			if( !rig.start( ) )
				return false;

			// the chapter has stopped waiting for its times. both boards come in late.
			const char*       selected = "sp_a1_intro3";
			const char*       other    = "sp_a1_intro4";
			cm::board_entry_t entry{ };
			rig.m_boards.hold( true );
			rig.m_boards.lookup( other, entry );
			boards::board_panel_t panel{ };
			rig.m_boards.panel( selected, panel );
			if( !panel.m_loading )
				return false;

			const bool arrived = wait_until( rig.m_boards, [ & ] {
				return !rig.m_boards.pending( selected ) && !rig.m_boards.pending( other );
			} );
			if( !arrived )
				return false;

			// only the open tab should get its first answer.
			rig.m_boards.panel( selected, panel );
			if( panel.m_loading || panel.m_count != 8 || rig.m_boards.lookup( other, entry ) )
				return false;

			rig.m_boards.hold( false );
			return rig.m_boards.lookup( other, entry );
		}

		constexpr test_t tests[]{
		    { "boards map ids", test_board_maps },
		    { "boards panel rows", test_panel_rows },
		    { "boards row avatars", test_row_avatars },
		    { "boards avatar pacing", test_avatar_pacing },
		    { "boards row window", test_row_window },
		    { "chamber list density fits the list", test_table_density },
		    { "boards panel text", test_panel_text },
		    { "boards requests", test_boards_requests },
		    { "boards offline and cache", test_boards_offline },
		    { "boards player pbs", test_boards_player_pbs },
		    { "boards board pb on the menu", test_boards_menu_pb },
		    { "boards coop players", test_boards_coop_players },
		    { "boards partner unavailable", test_boards_partner_unavailable },
		    { "boards run cache", test_run_cache },
		    { "boards standing", test_boards_standing },
		    { "boards first answers and hold", test_boards_hold },
		    { "boards held first answer in an open panel", test_held_board_panel },
		};
	}

	test_table_t boards_tests( ) noexcept {
		return make_table( tests );
	}
}
