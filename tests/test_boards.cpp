#include "board_maps.h"
#include "render/avatar_cache.h"
#include "boards/board_import.h"
#include "boards/board_panel.h"
#include "boards/board_runs.h"
#include "boards/demo_rules.h"
#include "boards/boards.h"
#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "challenge_mode/cm_screen.h"
#include "demos/demos.h"
#include "hud/hud.h"
#include "menus/menu_model.h"
#include "menus/menu_screen.h"
#include "cm_maps.h"
#include "config.h"
#include "events.h"
#include "files.h"
#include "user_data.h"
#include "leaderboard.h"
#include "elements/row_window.h"
#include "elements/fit_table.h"
#include "store.h"
#include "store_schema.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "ticks.h"
#include "render/ui_images.h"
#include "tests.h"
#include "text.h"
#include "screen_input.h"
#include "run/timer.h"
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

#include <sqlite3.h>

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
				std::snprintf( entry.m_runners[ 0 ].m_profile, sizeof( entry.m_runners[ 0 ].m_profile ), "1000%u",
				               static_cast< unsigned >( place + 1 ) );
				std::snprintf( entry.m_runners[ 0 ].m_name, sizeof( entry.m_runners[ 0 ].m_name ), "runner %u",
				               static_cast< unsigned >( place + 1 ) );
				entry.m_runners[ 0 ].m_demo_id = place % 2 == 0 ? static_cast< std::int64_t >( 500 + place ) : 0;
			}

			return entries;
		}

		// a coop board of count runs (#1100): each run's players have their
		// own demo (700 + 2 * place, and one more for the second) and the
		// second a YouTube video; roles says whether the board knows who was
		// blue (the first) and orange.
		std::vector< leaderboard::board_entry_t > coop_board( std::size_t count, bool roles ) {
			std::vector< leaderboard::board_entry_t > entries( count );

			for( std::size_t place = 0; place < count; ++place ) {
				leaderboard::board_entry_t& entry = entries[ place ];
				entry                             = { };
				entry.m_rank                      = static_cast< std::int32_t >( place + 1 );
				entry.m_score                     = static_cast< std::int32_t >( 3000 + place );
				entry.m_runner_count              = 2;
				entry.m_roles                     = roles;

				for( std::size_t runner = 0; runner < 2; ++runner ) {
					leaderboard::runner_t& who = entry.m_runners[ runner ];
					std::snprintf( who.m_profile, sizeof( who.m_profile ), "3000%u%u",
					               static_cast< unsigned >( place + 1 ), static_cast< unsigned >( runner ) );
					std::snprintf( who.m_name, sizeof( who.m_name ), "%s %u", runner == 0 ? "blue" : "orange",
					               static_cast< unsigned >( place + 1 ) );
					who.m_demo_id = static_cast< std::int64_t >( 700 + 2 * place + runner );
				}

				std::snprintf( entry.m_runners[ 1 ].m_youtube_id, sizeof( entry.m_runners[ 1 ].m_youtube_id ),
				               "video%u", static_cast< unsigned >( place + 1 ) );
			}

			return entries;
		}

		// a coop demo whose sign-on says the recording player was robot.
		std::string coop_demo( robot_t robot ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_doors", 10 );
			add_player( bytes, robot == robot_t::blue ? 0 : 1, 2 );
			add_frame( bytes, 7, 10 );

			return { bytes.begin( ), bytes.end( ) };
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

			if( !leaderboard::parse_maps( maps_body.data( ), maps_body.size( ), maps ) ||
			    !leaderboard::parse_chapters( chapters_body.data( ), chapters_body.size( ), chapters ) )
				return false;

			if( boards::board_map_count != cm_map_count || boards::board_map_id( "sp_a1_intro3" ) == nullptr ||
			    std::strcmp( boards::board_map_id( "sp_a1_intro3" ), "47458" ) != 0 ||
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

					matched = squeeze( map.m_name ) == squeeze( chamber.m_name ) &&
					          multiplayer == ( chamber.m_mode == cm_mode_t::coop );
				}

				if( !matched ) {
					std::printf( "board map: %s has no matching board id\n", chamber.m_file );
					return false;
				}
			}

			return true;
		}

		// a window of the board (#1097): the places from first on, the player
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
			                 rows[ 0 ].m_demos[ 0 ] == 166711 && rows[ 7 ].m_entry == 7;

			// each runner's SteamID64, as a number the avatar cache asks for.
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
			first = 134;
			boards::build_window( board.data( ), board.size( ), "1000142", first, rows.data( ), rows.size( ) );
			const bool slid = rows[ 21 ].m_entry == 141 && rows[ 10 ].m_entry == 154 && rows[ 14 ].m_entry == 134 &&
			                  rows[ 13 ].m_entry == 157;

			// past the end: the last full window; before the start: the top.
			first                  = 490;
			const std::size_t last = boards::build_window( board.data( ), board.size( ), "1000500", first, rows.data( ),
			                                               rows.size( ) );
			const bool        ends = last == boards::max_window_rows &&
			                  first == 500 - static_cast< std::int32_t >( boards::max_window_rows ) &&
			                  rows[ 19 ].m_you && std::strcmp( rows[ 19 ].m_rank, "#500" ) == 0;
			first             = -4;
			const bool starts = boards::build_window( board.data( ), board.size( ), "", first, rows.data( ),
			                                          rows.size( ) ) == boards::max_window_rows &&
			                    first == 0 && rows[ 0 ].m_entry == 0;

			return own && ids && none == 8 && window && slid && ends && starts &&
			       boards::find_entry( board.data( ), board.size( ), "1000142" ) == 141 &&
			       boards::find_entry( board.data( ), board.size( ), "" ) == -1;
		}

		// a fake Steam for the board's pictures: ids 1 and 2 have one, 3 never.
		struct picture_log_t {
			int m_asks[ 4 ]{ };
		};

		// the rows' runners get their pictures once each, however many rows list them; a
		// runner without an id or a picture keeps the neutral square; pictures are freed
		// when the board closes.
		bool test_row_avatars( ) {
			picture_log_t log;
			AvatarCache   cache;
			cache.set_source(
			    []( void* context, std::uint64_t id, avatar_t& out ) {
				    ++static_cast< picture_log_t* >( context )->m_asks[ id ];

				    if( id == 3 )
					    return avatar_status_t::none;

				    out.m_width  = 1;
				    out.m_height = 1;

				    return avatar_status_t::ready;
			    },
			    &log );

			std::array< boards::board_row_t, 3 > rows{ };
			rows[ 0 ].m_ids[ 0 ]     = 1;
			rows[ 0 ].m_ids[ 1 ]     = 2;
			rows[ 1 ].m_ids[ 0 ]     = 2;  // a runner on two rows
			rows[ 2 ].m_ids[ 0 ]     = 3;
			const std::size_t images = ui_image_count( );
			request_row_avatars( cache, rows.data( ), rows.size( ) );
			const bool waits = log.m_asks[ 1 ] == 0 && cache.pending( ) == 3;  // Steam is asked on the frames, not here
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

			cache.release( );
			return waits && asked && shown && kept && ui_image_count( ) == images && cache.ready( ) == 0;
		}

		// a board's pictures, paced and capped (#1097): every id but 0 has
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

			AvatarCache::images_t images( ) {
				AvatarCache::images_t out{ };
				out.m_context = this;
				out.m_add     = []( void* context, const char*, std::int32_t, std::int32_t, const std::uint8_t* ) {
                    auto& log  = *static_cast< paced_log_t* >( context );
                    log.m_most = std::max( log.m_most, ++log.m_images );

                    return true;
				};

				out.m_remove = []( void* context, const char* ) { --static_cast< paced_log_t* >( context )->m_images; };
				return out;
			}

			std::int32_t asks( ) const {
				std::int32_t total = 0;

				for( const std::int32_t each : m_asks )
					total += each;

				return total;
			}
		};

		bool test_avatar_pacing( ) {
			paced_log_t log;
			AvatarCache cache;
			cache.set_source( &paced_log_t::load, &log );
			cache.set_images( log.images( ) );

			// a window of 64 new runners: no frame asks Steam for more than the budget.
			std::array< std::uint64_t, 256 > ids{ };
			for( std::size_t at = 0; at < ids.size( ); ++at )
				ids[ at ] = at + 1;

			cache.request( ids.data( ), 64 );
			bool paced = log.asks( ) == 0;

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

			// the in-view runners are asked for first, in the list's order.
			cache.request( ids.data( ) + 100, 8 );
			cache.tick( 0.0f );

			// a list just bound shows them later, with its next rows or once it settles.
			const bool order = log.m_asks[ 101 ] == 1 && log.m_asks[ 104 ] == 1 && log.m_asks[ 105 ] == 0 &&
			                   !cache.take_arrivals( );

			// scrolled on: the next window's pictures, the earlier ones kept
			// while there is room; never more than capacity, the longest
			// unlisted freed first.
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

			// a runner Steam is still fetching who scrolls away is dropped.
			log.m_pending = true;
			const std::uint64_t far[]{ 401, 402, 403 };
			cache.request( far, 2 );
			cache.tick( 0.0f );
			const bool waiting = cache.pending( ) == 2;
			cache.request( far + 2, 1 );
			const bool dropped = cache.source( 401 )[ 0 ] == '\0' && cache.pending( ) == 1;

			cache.release( );
			return paced && shown && idle && order && capped && kept && waiting && dropped && log.m_images == 0;
		}

		// a chamber list's density (#1113): the tallest rows that all fit,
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

			const bool tiny = table_density( 40, 300.0f ) == table_density_t::dense &&
			                  table_density( 0, 10.0f ) == table_density_t::roomy;
			if( !( same && edge && regular && tiny ) )
				std::printf( "  same=%d edge=%d regular=%d tiny=%d\n", same, edge, regular, tiny );

			return same && edge && regular && tiny;
		}

		// the row window (#1092, #1097): which window of a long list stays bound as it scrolls.
		bool test_row_window( ) {
			// centred on the view: the window stays; else it slides toward the centre a few rows
			// a frame, and binds the view's window at once only when it no longer covers the view.
			const bool stays = row_window_first( 500, 32, 0, 0, 12 ) == 0 &&
			                   row_window_first( 500, 32, 10, 20, 32 ) == 10;
			const bool slides = row_window_first( 500, 32, 20, 20, 32 ) == 20 - row_window_step &&
			                    row_window_first( 500, 32, 0, 25, 37 ) == row_window_step &&
			                    row_window_first( 500, 32, 13, 25, 37 ) == 15;
			const bool jumps = row_window_first( 500, 32, 0, 300, 312 ) == 290;
			const bool ends  = row_window_first( 500, 32, 468, 490, 500 ) == 468 &&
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

		bool test_panel_text( ) {
			// times as the timer shows them, through ticks and back. at 60
			// ticks a second only some hundredths are times a tick count
			// truncates to (0.02 is not: 1 tick is 0.01, 2 ticks 0.03).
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

			// YouTube with its start time, else the autorender; ids only.
			const auto entries = sp_board( );
			char       url[ 160 ];
			const bool youtube = boards::video_url( entries[ 0 ], 0, url, sizeof( url ) ) &&
			                     std::strcmp( url, "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" ) == 0;
			const bool render = boards::video_url( entries[ 1 ], 0, url, sizeof( url ) ) &&
			                    std::strcmp( url, "https://autorender.portal2.sr/videos/F5LbtfazwuA" ) == 0;

			leaderboard::board_entry_t odd = entries[ 0 ];
			copy_text( odd.m_runners[ 0 ].m_youtube_id, "abc\" --x" );
			copy_text( odd.m_runners[ 0 ].m_autorender_id, "../../x" );
			const bool refused = !boards::video_url( odd, 0, url, sizeof( url ) ) && url[ 0 ] == '\0';
			copy_text( odd.m_runners[ 0 ].m_youtube_id, "abc?start=1;x" );
			copy_text( odd.m_runners[ 0 ].m_autorender_id, "" );
			const bool bad_start = !boards::video_url( odd, 0, url, sizeof( url ) );

			// a coop run's players each have their own (#1100): the second
			// runner's alone, and none past the run's runners.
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

			// the board's line says how many runs it has; the rank itself is
			// the panel's Board rank, shown once (#876).
			char rank[ 48 ];
			char note[ 96 ];
			boards::format_rank( 142, 2311, true, rank, sizeof( rank ) );
			const bool ranked = std::strcmp( rank, "2311 runs on the board" ) == 0;
			boards::format_rank( 0, 2311, true, rank, sizeof( rank ) );
			bool unranked = std::strcmp( rank, "2311 runs, none of them yours" ) == 0;
			boards::format_rank( 0, 1, false, rank, sizeof( rank ) );
			unranked = unranked && std::strcmp( rank, "Load a map once to show your place" ) == 0;
			boards::format_note( board_status_t::ok, leaderboard::source_t::new_boards, true, 10, note,
			                     sizeof( note ) );
			const bool fresh = note[ 0 ] == '\0';
			boards::format_note( board_status_t::stale, leaderboard::source_t::new_boards, true, 3 * 3600, note,
			                     sizeof( note ) );
			const bool stale = std::strstr( note, "Offline" ) && std::strstr( note, "3 h ago" );
			boards::format_note( board_status_t::offline, leaderboard::source_t::new_boards, false, 0, note,
			                     sizeof( note ) );
			const bool offline = std::strcmp( note, "The boards are offline" ) == 0;

			return round_trip && std::strcmp( time, "2:13.91" ) == 0 && youtube && render && refused && bad_start &&
			       per_player && demo && ranked && unranked && fresh && stale && offline;
		}

		// --- the boards over the leaderboard, with a fake network ---

		struct fake_boards_network_t {
			bool        m_online{ true };
			int         m_requests{ };
			std::string m_last_url;
			std::string m_urls;     // every URL asked for, one per line
			std::string m_demo;     // what a demo download sends; empty: a few bytes that are no demo
			std::string m_missing;  // a part of the URL no answer exists for

			// what /changelog/<m_segments_id>/segments sends; every other run's is "null".
			std::string m_segments;
			std::string m_segments_id;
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

			if( !network->m_missing.empty( ) && url.find( network->m_missing ) != std::string::npos )
				body.clear( );
			else if( url.find( "/map/sp/" ) != std::string::npos )
				body = fixture( "map_sp_47458.json" );
			else if( url.find( "/map/coop/" ) != std::string::npos )
				body = fixture( "map_coop_47825.json" );
			else if( url.find( "/demos/" ) != std::string::npos )
				body = network->m_demo.empty( ) ? std::string( "HL2DEMO\0demo body", 17 ) : network->m_demo;
			else if( url.find( "/segments" ) != std::string::npos )
				body = !network->m_segments.empty( ) &&
				               url.find( "/changelog/" + network->m_segments_id + "/segments" ) != std::string::npos
				           ? network->m_segments
				           : std::string{ "null" };
			else if( url.find( "/profile/scores/" ) != std::string::npos )
				body = fixture( "profile_scores.json" );
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=47756" ) != std::string::npos )
				body = fixture( "changelog_sp_47756.json" );
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=52740" ) != std::string::npos )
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
			std::string m_switched;
			std::string m_title;
			std::string m_url;
			std::string m_local;  // the map whose local PB stood in
		};

		// the board run's splits through Boards::board_run, as the timer asks:
		// their count, and its time (no_time without a run).
		std::size_t run_splits( boards::Boards& boards, const char* map, timer::comparison_t comparison,
		                        std::int32_t& ticks, split_t* splits, std::size_t capacity ) {
			timer::board_run_t run{ };
			run.m_splits         = splits;
			run.m_split_capacity = capacity;
			boards.board_run( map, comparison, run );
			ticks = run.m_ticks;

			return run.m_split_count;
		}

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
				const auto play       = []( void* context, const char* path, const char* title ) {
                    auto* log     = static_cast< boards_log_t* >( context );
                    log->m_played = path;
                    log->m_title  = title;

                    return true;
				};

				const auto change = []( void* context, const char* path, const char* title ) {
					auto* log       = static_cast< boards_log_t* >( context );
					log->m_switched = path;
					log->m_title    = title;

					return true;
				};

				const auto open_url = []( void* context, const char* url ) {
					static_cast< boards_log_t* >( context )->m_url = url;
					return true;
				};

				const auto play_local = []( void* context, const char* map ) {
					static_cast< boards_log_t* >( context )->m_local = map;
					return true;
				};

				sources.m_actions = { play, change, open_url, play_local, &m_log };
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
			const bool        peeked   = !rig.m_boards.peek( "sp_a1_intro3", entry ) &&
			                    wait_revision( rig.m_boards, revision ) &&
			                    !rig.m_boards.peek( "sp_a1_intro3", entry ) && rig.m_network.m_requests == 0;

			// the browser: the chamber's board and the player's times; the
			// player is hero, fourth.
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

			// the remembered Steam ID.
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
			                   board_pb( "sp_a2_turret_intro" ) == turret &&
			                   board_pb( "mp_coop_paint_longjump_intro" ) ==
			                       ticks_from_centiseconds( 3753, default_interval_per_tick );

			// the history: the current time at once, then the changelog
			// (19 runs, the banned one left out) with it.
			cm::pb_record_t   records[ 64 ]{ };
			const std::size_t first = rig.m_boards.history( "sp_a2_turret_intro", records, 64 );
			const bool        now   = first == 1 && records[ 0 ].m_ticks == turret && records[ 0 ].m_board &&
			                 records[ 0 ].m_set_at == leaderboard::timestamp_seconds( "2026-10-24T14:48:15" );
			std::size_t count{ };
			const bool  changes =
			    wait_until( rig.m_boards,
			                [ & ] {
				                count = rig.m_boards.history( "sp_a2_turret_intro", records, 64 );
				                return count > 1;
			                } ) &&
			    count == 20 && records[ 0 ].m_ticks == turret &&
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

			// another player: nothing known of them until their answers come.
			rig.m_boards.set_steam_id( 76561198254956991ULL );
			const bool dropped = board_pb( "sp_a2_turret_intro" ) == no_time &&
			                     rig.m_boards.history( "sp_a2_turret_intro", records, 64 ) == 0;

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
				                                 return board_pb( "sp_a2_turret_intro" ) == turret &&
				                                        rig.m_boards.history( "sp_a2_turret_intro", records, 64 ) == 20;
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

		// #372: a start with a remembered Steam ID asks for the player's
		// board times at once, with no board screen open, so the main menu's
		// Continue card and Recent PBs show the board PB where it beats the
		// local one; the menu rebuilds when the revision moves.
		bool test_boards_menu_pb( ) {
			boards_rig_t rig;
			rig.m_config.add( { boards::Boards::steam_id_setting, "client", "Leaderboards", "Your Steam ID", "",
			                    setting_type_t::text, 0, 0, 0, "76561198795823814" } );

			// a local Turret Intro PB of 15.50, slower than the board's 14.75.
			const auto record = [ & ]( std::int32_t ticks, std::int64_t at ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, "sp_a2_turret_intro" );
				copy_text( attempt.m_category, timer::cm_category );
				attempt.m_result     = attempt_result_t::finished;
				attempt.m_ticks      = ticks;
				attempt.m_started_at = at;
				rig.m_store.record_attempt( attempt, nullptr, 0 );
			};

			const std::uint32_t before = rig.m_boards.revision( );

			if( !rig.start( ) )
				return false;

			record( ticks_from_centiseconds( 1600, default_interval_per_tick ), 1000 );
			record( ticks_from_centiseconds( 1550, default_interval_per_tick ), 1100 );

			// before the answer (nothing polls the boards yet): the local PB,
			// once the store's worker has it, and Recent PBs lists its newest
			// (one row per chamber, #877).
			menu::menu_view_t view{ };
			for( int attempt = 0; attempt < 500 && std::strcmp( view.m_pb, "15.50" ) != 0; ++attempt ) {
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
				menu::build_view( rig.m_store, "sp_a2_turret_intro", 1200, no_time, view );
			}

			const bool local = std::strcmp( view.m_pb, "15.50" ) == 0 && view.m_recent_count == 1 &&
			                   std::strcmp( view.m_recent[ 0 ].m_time, "15.50" ) == 0;

			// the answer arrives with no lookup, history or peek: the board PB
			// takes over the card, and the local PBs it beat leave Recent PBs.
			const bool asked = wait_revision( rig.m_boards, before ) &&
			                   rig.m_network.m_urls.find( "/profile/scores/76561198795823814" ) != std::string::npos;
			const bool arrived = wait_until( rig.m_boards, [ & ] {
				chamber_stats_t stats{ };
				return rig.m_store.chamber( "sp_a2_turret_intro", timer::cm_category, stats ) &&
				       stats.m_board_pb_ticks != no_time;
			} );
			menu::build_view( rig.m_store, "sp_a2_turret_intro", 1200, no_time, view );
			const bool board = std::strcmp( view.m_pb, "14.75" ) == 0 && view.m_recent_count == 0;

			return local && asked && arrived && board;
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
			const bool quiet = answered && !panel.m_loading && panel.m_count == 0 &&
			                   std::strcmp( panel.m_note, "The boards are offline" ) == 0 &&
			                   !rig.m_boards.lookup( "sp_a1_intro3", entry );

			// the cache, however old, is what the menu reads.
			rig.m_network.m_online         = true;
			Leaderboard&             board = rig.m_leaderboard;
			board_result_t           result;
			const board_request_id_t fetched = board.request_sp_board( "47458" );

			bool filled = false;
			for( int attempt = 0; attempt < 500 && !filled; ++attempt ) {
				filled = board.take_result( result ) && result.m_id == fetched && result.m_status == board_status_t::ok;
				if( !filled )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			g_board_now += Leaderboard::board_ttl * 10;
			const int                requests = rig.m_network.m_requests;
			const board_request_id_t cached   = board.request_cached_board( "47458", false );

			bool read = false;
			for( int attempt = 0; attempt < 500 && !read; ++attempt ) {
				read = board.take_result( result ) && result.m_id == cached;
				if( !read )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			const bool from_cache = read && result.m_status == board_status_t::stale && !result.m_entries.empty( ) &&
			                        rig.m_network.m_requests == requests;

			const board_request_id_t missing = board.request_cached_board( "47455", false );
			read                             = false;
			for( int attempt = 0; attempt < 500 && !read; ++attempt ) {
				read = board.take_result( result ) && result.m_id == missing;
				if( !read )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			const bool nothing = read && result.m_status == board_status_t::offline &&
			                     rig.m_network.m_requests == requests;

			return quiet && filled && from_cache && nothing;
		}

		// each coop player's own robot, video and run (#1100): the board says
		// who was which, or a download of the player's demo does, and an
		// older run's players change places once it has.
		bool test_boards_coop_players( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			const auto now     = static_cast< std::int64_t >( std::time( nullptr ) );
			auto       board   = coop_board( 3, false );
			board[ 0 ].m_roles = true;
			rig.m_boards.set_board( "mp_coop_doors", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        now );

			// a run whose roles the board gives: at once, with no download.
			robot_t    robot{ };
			const int  asked = rig.m_network.m_requests;
			const bool known = rig.m_boards.demo_robot( "mp_coop_doors", 701, robot ) == boards::run_status_t::ready &&
			                   robot == robot_t::orange &&
			                   rig.m_boards.demo_robot( "mp_coop_doors", 700, robot ) == boards::run_status_t::ready &&
			                   robot == robot_t::blue && rig.m_network.m_requests == asked &&
			                   rig.m_boards.demo_robot( "mp_coop_doors", 999, robot ) ==
			                       boards::run_status_t::unknown &&
			                   rig.m_boards.demo_robot( "sp_a1_intro3", 700, robot ) == boards::run_status_t::unknown;

			// an older run: the second player's demo says they were orange,
			// so they stay second.
			rig.m_network.m_demo   = coop_demo( robot_t::orange );
			std::uint32_t revision = rig.m_boards.revision( );
			const bool    asking   = rig.m_boards.demo_robot( "mp_coop_doors", 703, robot ) ==
			                        boards::run_status_t::downloading &&
			                    robot == robot_t::none;
			const bool learned =
			    wait_revision( rig.m_boards, revision ) &&
			    rig.m_boards.demo_robot( "mp_coop_doors", 703, robot ) == boards::run_status_t::ready &&
			    robot == robot_t::orange &&
			    rig.m_boards.demo_robot( "mp_coop_doors", 702, robot ) == boards::run_status_t::ready &&
			    robot == robot_t::blue;

			// the next run's first player turns out orange: they change places,
			// and their video goes with them.
			revision                 = rig.m_boards.revision( );
			const bool second_asking = rig.m_boards.demo_robot( "mp_coop_doors", 704, robot ) ==
			                           boards::run_status_t::downloading;
			const bool swapped =
			    wait_revision( rig.m_boards, revision ) &&
			    rig.m_boards.demo_robot( "mp_coop_doors", 704, robot ) == boards::run_status_t::ready &&
			    robot == robot_t::orange &&
			    rig.m_boards.demo_robot( "mp_coop_doors", 705, robot ) == boards::run_status_t::ready &&
			    robot == robot_t::blue;
			const bool moved_video = rig.m_boards.watch_video( "mp_coop_doors", 2, 0 ) &&
			                         rig.m_log.m_url == "https://www.youtube.com/watch?v=video3" &&
			                         !rig.m_boards.watch_video( "mp_coop_doors", 2, 1 ) &&
			                         rig.m_boards.watch_video( "mp_coop_doors", 1, 1 ) &&
			                         rig.m_log.m_url == "https://www.youtube.com/watch?v=video2";

			// a demo that doesn't say fails; picking a player's run compares
			// against it.
			rig.m_boards.set_board( "mp_coop_doors", coop_board( 1, false ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, now );
			rig.m_network.m_demo = std::string( "HL2DEMO\0demo body", 17 );
			revision             = rig.m_boards.revision( );
			const bool unsaid =
			    rig.m_boards.demo_robot( "mp_coop_doors", 700, robot ) == boards::run_status_t::downloading &&
			    wait_revision( rig.m_boards, revision ) &&
			    rig.m_boards.demo_robot( "mp_coop_doors", 700, robot ) == boards::run_status_t::unreadable &&
			    robot == robot_t::none;
			const bool compared = rig.m_boards.compare_demo( "mp_coop_doors", 701 ) &&
			                      !rig.m_boards.compare_demo( "mp_coop_doors", 999 );

			if( !( known && asking && learned && second_asking && swapped && moved_video && unsaid && compared ) )
				std::printf( "  known=%d asking=%d learned=%d second_asking=%d swapped=%d moved_video=%d unsaid=%d "
				             "compared=%d\n",
				             known, asking, learned, second_asking, swapped, moved_video, unsaid, compared );

			return known && asking && learned && second_asking && swapped && moved_video && unsaid && compared;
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

			const bool started = rig.m_boards.watch( "sp_a1_intro3", 0, 0 ) && rig.m_boards.downloading( ) &&
			                     !rig.m_boards.watch( "sp_a1_intro3", 1, 0 );

			for( int attempt = 0; attempt < 500 && rig.m_boards.downloading( ); ++attempt ) {
				rig.m_boards.poll( );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			const bool played = !rig.m_boards.downloading( ) &&
			                    rig.m_log.m_played.find( "demo_cache" ) != std::string::npos &&
			                    rig.m_log.m_played.find( "board_166711.dem" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "Portal Gun" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "i spider" ) != std::string::npos;

			const bool video = rig.m_boards.watch_video( "sp_a1_intro3", 0, 0 ) &&
			                   rig.m_log.m_url == "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" &&
			                   !rig.m_boards.watch_video( "sp_a1_intro3", 99, 0 ) &&
			                   !rig.m_boards.watch_video( "sp_a1_intro3", 0, 1 ) &&
			                   !rig.m_boards.watch( "sp_a1_intro3", -1, 0 );

			// a run without a demo can't be watched.
			auto board                          = long_board( 20 );
			board[ 1 ].m_runners[ 0 ].m_demo_id = 0;
			rig.m_boards.set_board( "sp_a1_intro4", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const bool no_demo = !rig.m_boards.watch( "sp_a1_intro4", 1, 0 );

			// a coop run: each button plays its runner's demo, and the partner's
			// follows into the cache. the run's segments come with it, for its
			// watched splits (#1146).
			const std::string                         coop = fixture( "map_coop_47825.json" );
			std::vector< leaderboard::board_entry_t > runs;
			const bool parsed = leaderboard::parse_coop_board( coop.data( ), coop.size( ), runs );
			rig.m_boards.set_board( "mp_coop_doors", runs, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			rig.m_network.m_segments    = fixture( "segments_370127.json" );
			rig.m_network.m_segments_id = parsed ? std::to_string( runs[ 0 ].m_runners[ 0 ].m_changelog_id ) : "";

			const auto plays = [ & ]( std::int32_t runner, const char* file, const char* title ) {
				if( !rig.m_boards.watch( "mp_coop_doors", 0, runner ) )
					return false;

				for( int attempt = 0; attempt < 500 && rig.m_boards.downloading( ); ++attempt ) {
					rig.m_boards.poll( );
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
				}

				return rig.m_log.m_played.find( file ) != std::string::npos &&
				       rig.m_log.m_title.find( title ) != std::string::npos;
			};

			const bool sides = parsed && plays( 0, "board_111781.dem", "Blue: Rex" ) &&
			                   plays( 1, "board_111780.dem", "Orange: hero" ) &&
			                   !rig.m_boards.watch( "mp_coop_doors", 4, 0 ) &&
			                   !rig.m_boards.watch( "mp_coop_doors", 0, 2 );

			std::vector< leaderboard::segment_t > segments;

			// the other side of the run that plays (#667): waited for when its
			// demo isn't there yet, and the playing one stays when it never comes.
			char       label[ 96 ];
			char       note[ 64 ];
			const auto change = [ & ]( const char* file ) {
				rig.m_log.m_switched.clear( );
				return rig.m_boards.switch_side( rig.m_log.m_played.c_str( ) ) &&
				       wait_until( rig.m_boards, [ & ] { return !rig.m_log.m_switched.empty( ); } ) &&
				       rig.m_log.m_switched.find( file ) != std::string::npos;
			};

			const bool other =
			    rig.m_boards.other_side( rig.m_log.m_played.c_str( ), label, sizeof( label ), note, sizeof( note ) ) &&
			    text_is( label, "Blue: Rex" ) &&
			    !rig.m_boards.other_side( "another.dem", label, sizeof( label ), note, sizeof( note ) ) &&
			    text_is( label, "" ) && !rig.m_boards.switch_side( "another.dem" ) &&
			    rig.m_boards.watched_run( rig.m_log.m_played.c_str( ), segments ) > 0 && segments.size( ) == 9 &&
			    rig.m_boards.watched_run( "another.dem", segments ) == no_time && segments.empty( );
			const bool first = change( "board_111781.dem" ) &&
			                   rig.m_log.m_title.find( "Blue: Rex" ) != std::string::npos;
			rig.m_log.m_played = rig.m_log.m_switched;

			const bool back = change( "board_111780.dem" );
			if( !other || !first || !back )
				return false;

			runs[ 0 ].m_runners[ 0 ].m_demo_id = 555;
			runs[ 0 ].m_runners[ 1 ].m_demo_id = 556;
			rig.m_network.m_missing            = "556";
			rig.m_boards.set_board( "mp_coop_doors", runs, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			rig.m_log.m_switched.clear( );
			const bool missing = plays( 0, "board_555.dem", "Blue: Rex" ) &&
			                     rig.m_boards.switch_side( rig.m_log.m_played.c_str( ) ) &&
			                     wait_until( rig.m_boards,
			                                 [ & ] {
				                                 rig.m_boards.other_side( rig.m_log.m_played.c_str( ), label,
				                                                          sizeof( label ), note, sizeof( note ) );

				                                 return text_is( note, "The board didn't send the other side's demo" );
			                                 } ) &&
			                     rig.m_log.m_switched.empty( );

			if( !missing )
				return false;

			rig.m_network.m_missing.clear( );
			runs.clear( );
			leaderboard::parse_coop_board( coop.data( ), coop.size( ), runs );
			rig.m_boards.set_board( "mp_coop_doors", runs, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			// the ghost's demo is the one of the same robot.
			const auto ghost = [ & ]( robot_t robot, const char* file ) {
				char path[ 512 ]{ };
				return wait_until( rig.m_boards,
				                   [ & ] {
					                   return rig.m_boards.run_demo( "mp_coop_doors", timer::comparison_t::world_record,
					                                                 robot, path,
					                                                 sizeof( path ) ) == boards::run_status_t::ready;
				                   } ) &&
				       std::strstr( path, file ) != nullptr;
			};

			const bool ghosts = ghost( robot_t::blue, "board_111781.dem" ) &&
			                    ghost( robot_t::orange, "board_111780.dem" );

			return started && played && video && no_demo && sides && ghosts;
		}

		// A friend at place 19 is outside the panel. Resolve the demo by id
		// on the selected map, even if the board has changed in the meantime.
		bool test_boards_watch_friend( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			const char* map = "sp_a1_intro4";
			rig.m_boards.set_board( map, long_board( 20 ), board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			const auto* entries = rig.m_boards.entries( map );
			if( !entries || entries->size( ) != 20 )
				return false;

			const auto demo       = ( *entries )[ 18 ].m_runners[ 0 ].m_demo_id;
			const auto downloaded = [ & ] { return !rig.m_boards.downloading( ); };

			if( rig.m_boards.watch_demo( "sp_a1_intro3", demo ) || !rig.m_boards.watch_demo( map, demo ) ||
			    !wait_until( rig.m_boards, downloaded ) ||
			    rig.m_log.m_played.find( "board_518.dem" ) == std::string::npos )
				return false;

			rig.m_boards.set_board( map, long_board( 10 ), board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			return !rig.m_boards.watch_demo( map, demo );
		}

		// Watch PB demo (#718): the player's board run, unless the local PB is
		// as fast; the local one stands in when its demo can't be downloaded.
		bool test_boards_watch_own( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			const auto board = long_board( 20 );
			rig.m_boards.set_steam_id( 10003 );
			rig.m_boards.set_board( "sp_a1_intro4", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const std::int32_t ticks      = ticks_from_centiseconds( board[ 2 ].m_score, default_interval_per_tick );
			const auto         downloaded = [ & ] { return !rig.m_boards.downloading( ); };
			const bool         local      = !rig.m_boards.watch_own( "sp_a1_intro4", ticks ) &&
			                   !rig.m_boards.watch_own( "sp_a1_intro4", ticks - 1 ) &&
			                   !rig.m_boards.watch_own( "sp_a1_intro3", no_time );
			const bool faster = rig.m_boards.watch_own( "sp_a1_intro4", ticks + 1 ) &&
			                    wait_until( rig.m_boards, downloaded ) &&
			                    rig.m_log.m_played.find( "board_502.dem" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "your PB on the boards" ) != std::string::npos &&
			                    rig.m_log.m_local.empty( );

			// only on the boards, but its demo is gone; then offline.
			rig.m_network.m_missing            = "777";
			auto gone                          = board;
			gone[ 2 ].m_runners[ 0 ].m_demo_id = 777;
			rig.m_boards.set_board( "sp_a1_intro4", gone, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const bool missing = rig.m_boards.watch_own( "sp_a1_intro4", no_time ) &&
			                     wait_until( rig.m_boards, downloaded ) && rig.m_log.m_local == "sp_a1_intro4";

			rig.m_log.m_local.clear( );
			rig.m_network.m_online = false;
			const bool offline     = rig.m_boards.watch_own( "sp_a1_intro4", no_time ) &&
			                     wait_until( rig.m_boards, downloaded ) && rig.m_log.m_local == "sp_a1_intro4";

			// no demo on the board: the local one plays at once.
			gone[ 2 ].m_runners[ 0 ].m_demo_id = 0;
			rig.m_boards.set_board( "sp_a1_intro4", gone, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			return local && faster && missing && offline && !rig.m_boards.watch_own( "sp_a1_intro4", no_time );
		}

		// --- comparing against a board run (#304) ---

		// a run kept per map and run; the least recently used goes first.
		bool test_run_cache( ) {
			boards::RunCache        cache;
			const boards::run_key_t first{ 3, 500, leaderboard::source_t::new_boards, 0 };
			const boards::run_key_t other_map{ 4, 500, leaderboard::source_t::new_boards, 0 };
			boards::cached_run_t&   run = cache.take( first );
			run.m_status                = boards::run_status_t::ready;
			run.m_count                 = 1;
			const bool kept = cache.find( first ) && cache.find( first )->m_status == boards::run_status_t::ready &&
			                  !cache.find( other_map ) && cache.take( first ).m_count == 1;

			// eight more runs push the oldest out; the one just used stays.
			for( std::int64_t demo = 1; demo < static_cast< std::int64_t >( boards::RunCache::capacity ); ++demo )
				cache.take( { 5, demo, leaderboard::source_t::new_boards, 0 } );

			cache.take( first );
			cache.take( { 6, 1, leaderboard::source_t::new_boards, 0 } );
			const bool evicted = cache.find( first ) && !cache.find( { 5, 1, leaderboard::source_t::new_boards, 0 } );
			cache.forget( first );
			const bool forgot = !cache.find( first );

			char note[ 96 ];
			boards::format_run_status( boards::run_status_t::ready, 3, false, note, sizeof( note ) );
			const bool ready = text_is( note, "3 splits from the run's demo" );
			boards::format_run_status( boards::run_status_t::not_replayable, 0, false, note, sizeof( note ) );
			const bool fallback = std::strncmp( note, "Final time only: ", 17 ) == 0;

			return kept && evicted && forgot && ready && fallback;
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
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			// row 2 is the third place, runner 3, with a demo; row 0 is the WR.
			split_t      splits[ 8 ]{ };
			std::int32_t ticks{ };
			const bool   chosen = rig.m_boards.compare( "sp_a1_intro3", 2 ) &&
			                    !rig.m_boards.compare( "sp_a1_intro3", 99 );
			const bool pending = run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks,
			                                 splits, 8 ) == 0 &&
			                     ticks == ticks_from_centiseconds( 2002, default_interval_per_tick );
			const bool replayed = wait_until( rig.m_boards, [ & ] {
				return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 8 ) ==
				       2;
			} );
			const bool times    = replayed && text_is( splits[ 0 ].m_name, "Door" ) && splits[ 0 ].m_ticks == 10 &&
			                   text_is( splits[ 1 ].m_name, "Exit" ) && splits[ 1 ].m_ticks == 20;

			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a1_intro3", panel, timer::comparison_t::board_run );
			const bool shown = panel.m_comparing && std::strstr( panel.m_compare, "runner 3" ) &&
			                   text_is( panel.m_compare_note, "2 splits from the run's demo" ) &&
			                   panel.m_rows[ 2 ].m_compared && !panel.m_rows[ 0 ].m_compared &&
			                   !panel.m_rows[ 1 ].m_compared;

			// kept per map and run: the same run again is known at once; the
			// WR is another run, worked out by itself; another map's run of
			// the same demo id is not this one.
			const bool cached = rig.m_boards.compare( "sp_a1_intro3", 2 ) &&
			                    run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits,
			                                8 ) == 2;
			const bool world =
			    run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::world_record, ticks, splits, 8 ) == 0 &&
			    ticks == ticks_from_centiseconds( 2000, default_interval_per_tick ) && wait_until( rig.m_boards, [ & ] {
				    return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::world_record, ticks, splits,
				                       8 ) == 2;
			    } );

			// a run without a demo: its final time only, and why.
			rig.m_boards.set_board( "sp_a1_intro4", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );
			const bool no_demo = rig.m_boards.compare( "sp_a1_intro4", 1 ) &&
			                     run_splits( rig.m_boards, "sp_a1_intro4", timer::comparison_t::board_run, ticks,
			                                 splits, 8 ) == 0 &&
			                     ticks == ticks_from_centiseconds( 2001, default_interval_per_tick );
			rig.m_boards.panel( "sp_a1_intro4", panel, timer::comparison_t::board_run );
			const bool no_demo_note = text_is( panel.m_compare_note,
			                                   "Final time only: the board has no demo of this run" ) &&
			                          panel.m_rows[ 1 ].m_compared;

			// a chamber without split triggers: the demo downloads, no split
			// replays, and the run's path is what the pace measures against.
			const bool          chosen_other = rig.m_boards.compare( "sp_a1_intro4", 0 );
			const bool          no_triggers  = wait_until( rig.m_boards, [ & ] {
                boards::board_panel_t latest{ };
                rig.m_boards.panel( "sp_a1_intro4", latest, timer::comparison_t::board_run );

                return std::strncmp( latest.m_compare_note, "No splits recorded for this run", 31 ) == 0;
            } );
			timer::path_point_t path[ 64 ]{ };
			timer::board_run_t  walked{ };
			walked.m_splits         = splits;
			walked.m_split_capacity = 8;
			walked.m_path           = path;
			walked.m_path_capacity  = 64;
			const bool none = rig.m_boards.board_run( "sp_a1_intro4", timer::comparison_t::board_run, walked ) &&
			                  walked.m_split_count == 0 &&
			                  walked.m_ticks == ticks_from_centiseconds( 2000, default_interval_per_tick ) &&
			                  walked.m_path_count == 30 && path[ 29 ].m_ticks == 29 &&
			                  path[ 29 ].m_position.m_x == 290.0f && path[ 29 ].m_position.m_z == 0.0f &&
			                  text_is( walked.m_label, "runner 1 (#1)" );

			// comparing against your PB: the panel only says what Compare does,
			// in one plain line (#876).
			rig.m_boards.panel( "sp_a1_intro3", panel, timer::comparison_t::personal_best );
			const bool quiet = !panel.m_comparing && !panel.m_rows[ 2 ].m_compared &&
			                   text_is( panel.m_compare, "Pick a run to race its splits." ) &&
			                   panel.m_compare_note[ 0 ] == '\0';

			if( !( chosen && pending && times && shown && cached && world && no_demo && no_demo_note && chosen_other &&
			       no_triggers && none && quiet ) )
				std::printf( "  chosen=%d pending=%d times=%d shown=%d cached=%d world=%d no_demo=%d note=%d other=%d "
				             "no_triggers=%d none=%d quiet=%d\n",
				             chosen, pending, times, shown, cached, world, no_demo, no_demo_note, chosen_other,
				             no_triggers, none, quiet );

			return chosen && pending && times && shown && cached && world && no_demo && no_demo_note && chosen_other &&
			       no_triggers && none && quiet;
		}

		// the timer, wired to the boards as the client does: choosing a run
		// makes the next attempt compare against its replayed splits.
		bool test_boards_compare_timer( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			Events                 events;
			timer::timer_sources_t sources{ &events, &rig.m_store, nullptr };
			sources.m_config    = &rig.m_config;
			sources.m_board_run = []( void* context, const char* map, timer::comparison_t comparison,
			                          timer::board_run_t& run ) {
				return static_cast< boards::Boards* >( context )->board_run( map, comparison, run );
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
                return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 2 ) ==
                       2;
            } );

			events.dispatch( cm_timer_start_event_t{ 0 } );
			const bool compared = ready && timer.comparison( ) == timer::comparison_t::board_run &&
			                      timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 1 ].m_ticks == 20 &&
			                      timer.compare_ticks( ) == ticks_from_centiseconds( 2002, default_interval_per_tick );
			timer.remove( );

			return compared;
		}

		// #1112: a coop run's segments name each player's split. today's
		// categories as the rules ("Ground Blue"); older ones "Ground B" and
		// "Ground O", or "<rule> - Blue", which match that player's rule;
		// "Flags 1" and "Flags 2" name no colour, so those players' splits
		// stay missing rather than wrong; checkpoints match as they are;
		// and a coop set's segments are never matched in order.
		bool test_match_coop_segments( ) {
			triggers::trigger_set_t set;
			std::string             error;

			const std::string text =
			    read_text( fixture_path( "../src/features/triggers/base/mp_coop_doors.triggers.json" ) );
			if( !triggers::read_set( text.data( ), text.size( ), set, error ) )
				return false;

			split_t     splits[ 16 ]{ };
			std::size_t count{ };
			const auto  at = [ & ]( const char* name ) {
                const split_t* found = timer::find_split( splits, count, name );
                return found ? found->m_ticks : -2;
			};

			// Doors' #1 run as the boards answer it: both players' splits, in run order.
			const std::string                     body = fixture( "segments_370127.json" );
			std::vector< leaderboard::segment_t > today;
			const bool parsed = leaderboard::parse_segments( body.data( ), body.size( ), today ) && today.size( ) == 9;
			count             = boards::match_segments( set, today.data( ), today.size( ), splits, 16 );
			const bool both   = parsed && count == 8 && at( "Ground Blue" ) == 141 && at( "Ground Orange" ) == 149 &&
			                  at( "Portal" ) == 241 && at( "Portal Entry" ) == 262 && at( "End Trigger Blue" ) == 293 &&
			                  at( "End Trigger Orange" ) == 312 && at( "Flags Orange" ) == 371 &&
			                  at( "Flags Blue" ) == 374 && text_is( splits[ 6 ].m_name, "Flags Orange" ) &&
			                  text_is( splits[ 7 ].m_name, "Flags Blue" );

			// an older category: the ground by letter, one end trigger by its
			// colour after " - ", the flags by number.
			const std::vector< leaderboard::segment_t > older{ { "Doors - Ground O", 130 },
			                                                   { "Doors - Ground B", 6 },
			                                                   { "Doors - Portal", 94 },
			                                                   { "Doors - End Trigger - Orange", 40 },
			                                                   { "Doors - End Trigger Blue", 12 },
			                                                   { "Doors - Flags 1", 50 },
			                                                   { "Doors - Flags 2", 4 } };
			count            = boards::match_segments( set, older.data( ), older.size( ), splits, 16 );
			const bool alias = count == 5 && at( "Ground Orange" ) == 130 && at( "Ground Blue" ) == 136 &&
			                   at( "Portal" ) == 230 && at( "End Trigger Orange" ) == 270 &&
			                   at( "End Trigger Blue" ) == 282 && at( "Flags Blue" ) == -2 &&
			                   at( "Flags Orange" ) == -2 && text_is( splits[ 0 ].m_name, "Ground Orange" );

			// a player's split the run lacks: only the other player's.
			const std::vector< leaderboard::segment_t > lone{
			    { "Doors - Ground Blue", 141 }, { "Doors - Portal", 100 }, { "Doors - End", 0 } };
			count           = boards::match_segments( set, lone.data( ), lone.size( ), splits, 16 );
			const bool half = count == 2 && at( "Ground Blue" ) == 141 && at( "Ground Orange" ) == -2 &&
			                  at( "Portal" ) == 241;

			// renamed segments, one per split rule and the finish: no guess
			// for a coop set, as the players' order differs from run to run.
			std::vector< leaderboard::segment_t > renamed;

			for( std::size_t index = 0; index < 9; ++index )
				renamed.push_back( { "", 10 } );

			for( std::size_t index = 0; index < renamed.size( ); ++index )
				std::snprintf( renamed[ index ].m_name, sizeof( renamed[ index ].m_name ), "Old Doors - Part %zu",
				               index );

			const bool guessed = boards::match_segments( set, renamed.data( ), renamed.size( ), splits, 16 ) == 0;

			if( !( both && alias && half && guessed ) )
				std::printf( "  both=%d alias=%d half=%d guessed=%d\n", both, alias, half, guessed );

			return both && alias && half && guessed;
		}

		// #1112: a coop board run as the comparison. Doors' #1 run on the
		// boards (changelog 370127, fixture segments_370127.json, as the
		// boards answer it) names each player's splits; the timer, wired to
		// the boards as the client does, compares each player's split with
		// the same player's in that run.
		bool test_boards_compare_coop( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// Doors' base set as the player's own file, so the worker finds it.
			triggers::trigger_set_t set;
			std::string             error;
			const std::string       text =
			    read_text( fixture_path( "../src/features/triggers/base/mp_coop_doors.triggers.json" ) );
			const std::string path = triggers::user_path( rig.m_folder.path( ), "mp_coop_doors" );
			std::error_code   made;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), made );

			if( !triggers::read_set( text.data( ), text.size( ), set, error ) ||
			    !write_file( path, triggers::write_set( set ) ) )
				return false;

			auto board                               = coop_board( 2, true );
			board[ 0 ].m_score                       = 623;
			board[ 0 ].m_runners[ 0 ].m_changelog_id = 370127;
			board[ 0 ].m_runners[ 1 ].m_changelog_id = 370125;
			rig.m_network.m_segments                 = fixture( "segments_370127.json" );
			rig.m_network.m_segments_id              = "370127";
			rig.m_boards.set_board( "mp_coop_doors", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			Events                 events;
			timer::timer_sources_t sources{ &events, &rig.m_store, nullptr };
			sources.m_config    = &rig.m_config;
			sources.m_board_run = []( void* context, const char* map, timer::comparison_t comparison,
			                          timer::board_run_t& run ) {
				return static_cast< boards::Boards* >( context )->board_run( map, comparison, run );
			};

			sources.m_context = &rig.m_boards;
			timer::Timer timer;

			if( !timer.install( sources ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			timer.set_comparison( timer::comparison_t::world_record );
			std::int32_t ticks{ };
			split_t      splits[ 16 ]{ };
			std::size_t  count{ };
			const bool   ready = wait_until( rig.m_boards, [ & ] {
                count = run_splits( rig.m_boards, "mp_coop_doors", timer::comparison_t::world_record, ticks, splits,
				                      16 );

                return count > 0;
            } );

			// the run as the boards know it: both players' splits, cumulative.
			const auto at = [ & ]( const char* name ) {
				const split_t* found = timer::find_split( splits, count, name );
				return found ? found->m_ticks : -2;
			};

			const bool board_splits = ready && count == 8 && at( "Ground Blue" ) == 141 &&
			                          at( "Ground Orange" ) == 149 && at( "Portal" ) == 241 &&
			                          at( "Portal Entry" ) == 262 && at( "End Trigger Blue" ) == 293 &&
			                          at( "End Trigger Orange" ) == 312 && at( "Flags Orange" ) == 371 &&
			                          at( "Flags Blue" ) == 374;

			// an attempt: Orange first at the ground, then Blue; Blue alone at
			// the end trigger so far.
			events.dispatch( cm_timer_start_event_t{ 0 } );
			timer.split( "Ground Orange", 130 );
			timer.split( "Ground Blue", 139 );
			timer.split( "Portal", 230 );
			timer.split( "Portal Entry", 250 );
			timer.split( "End Trigger Blue", 280 );
			const auto pill = []( const timer::player_pill_t& pill, const char* name, std::int32_t ticks,
			                      std::int32_t compare ) {
				return std::strcmp( pill.m_split, name ) == 0 && pill.m_ticks == ticks && pill.m_compare == compare;
			};

			timer::row_players_t ground{ };
			timer::row_players_t end{ };
			timer::row_players_t flags{ };
			timer.players( "Ground", ground );
			timer.players( "End Trigger", end );
			timer.players( "Flags", flags );
			const bool both = pill( ground.m_players[ 0 ], "Ground Blue", 139, 141 ) &&
			                  pill( ground.m_players[ 1 ], "Ground Orange", 130, 149 );
			const bool one = pill( end.m_players[ 0 ], "End Trigger Blue", 280, 293 ) &&
			                 pill( end.m_players[ 1 ], "End Trigger Orange", no_time, 312 );
			const bool ahead = pill( flags.m_players[ 0 ], "Flags Blue", no_time, 374 ) &&
			                   pill( flags.m_players[ 1 ], "Flags Orange", no_time, 371 );

			const bool counted = timer.compare_player_count( ) == 6;
			if( !( board_splits && both && one && ahead && counted ) ) {
				std::printf( "  board=%d (%zu) both=%d one=%d ahead=%d counted=%d (%zu)\n", board_splits, count, both,
				             one, ahead, counted, timer.compare_player_count( ) );

				for( std::size_t index = 0; index < timer.compare_player_count( ); ++index )
					std::printf( "    %s %d\n", timer.compare_player_splits( )[ index ].m_name,
					             timer.compare_player_splits( )[ index ].m_ticks );

				for( const timer::row_players_t* row : { &ground, &end, &flags } )
					std::printf( "    [%s] %s %d/%d, %s %d/%d\n", row->m_name, row->m_players[ 0 ].m_split,
					             row->m_players[ 0 ].m_ticks, row->m_players[ 0 ].m_compare,
					             row->m_players[ 1 ].m_split, row->m_players[ 1 ].m_ticks,
					             row->m_players[ 1 ].m_compare );
			}

			events.dispatch( cm_timer_stop_event_t{ 290, 290, false } );

			// the second run, read with an older category (changelog 371000):
			// the ground by letter, the flags by number. the ground compares
			// per player; the flags, which name no colour, show muted.
			rig.m_network.m_segments =
			    R"([{"name": "Doors - Ground O", "ticks": 130}, {"name": "Doors - Ground B", "ticks": 6}, {"name": "Doors - Portal", "ticks": 94},
				{"name": "Doors - Flags 1", "ticks": 50}, {"name": "Doors - Flags 2", "ticks": 4}])";
			rig.m_network.m_segments_id              = "371000";
			board[ 1 ].m_runners[ 0 ].m_changelog_id = 371000;
			rig.m_boards.set_board( "mp_coop_doors", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const bool picked = rig.m_boards.compare( "mp_coop_doors", 1 );
			timer.set_comparison( timer::comparison_t::board_run );
			const bool older_ready = picked && wait_until( rig.m_boards, [ & ] {
				                         return run_splits( rig.m_boards, "mp_coop_doors",
				                                            timer::comparison_t::board_run, ticks, splits, 16 ) == 3;
			                         } );
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			timer.split( "Ground Blue", 1139 );
			timer.players( "Ground", ground );
			timer.players( "Flags", flags );

			const bool older = older_ready && pill( ground.m_players[ 0 ], "Ground Blue", 139, 136 ) &&
			                   pill( ground.m_players[ 1 ], "Ground Orange", no_time, 130 ) &&
			                   flags.m_players[ 0 ].m_compare == no_time && flags.m_players[ 1 ].m_compare == no_time;
			if( !older )
				std::printf(
				    "  older: picked=%d ready=%d [%s %d/%d, %s %d/%d] [%s %d/%d, %s %d/%d]\n", picked, older_ready,
				    ground.m_players[ 0 ].m_split, ground.m_players[ 0 ].m_ticks, ground.m_players[ 0 ].m_compare,
				    ground.m_players[ 1 ].m_split, ground.m_players[ 1 ].m_ticks, ground.m_players[ 1 ].m_compare,
				    flags.m_players[ 0 ].m_split, flags.m_players[ 0 ].m_ticks, flags.m_players[ 0 ].m_compare,
				    flags.m_players[ 1 ].m_split, flags.m_players[ 1 ].m_ticks, flags.m_players[ 1 ].m_compare );

			timer.remove( );
			return board_splits && both && one && ahead && counted && older;
		}

		// --- the boards' own splits (#356) ---

		// the shipped Ricochet set: a load start, three entity splits (no
		// demo replays them), a zone split and the flags stop.
		bool ricochet_set( triggers::trigger_set_t& set ) {
			const std::string text =
			    read_text( fixture_path( "../src/features/triggers/base/sp_a2_ricochet.triggers.json" ) );
			std::string error;

			return triggers::read_set( text.data( ), text.size( ), set, error );
		}

		std::vector< leaderboard::segment_t > ricochet_segments( ) {
			const std::string                     body = fixture( "segments_264232.json" );
			std::vector< leaderboard::segment_t > segments;
			leaderboard::parse_segments( body.data( ), body.size( ), segments );

			return segments;
		}

		// the Ricochet WR's segments from the boards become its four splits,
		// cumulative, by name; segments the set lacks still count toward the
		// time, a split the run never reached is left out, another
		// category's name still matches, renamed rules match in order, and
		// anything else matches nothing.
		bool test_match_segments( ) {
			triggers::trigger_set_t set;

			if( !ricochet_set( set ) )
				return false;

			const auto  segments = ricochet_segments( );
			split_t     splits[ 8 ]{ };
			std::size_t count = boards::match_segments( set, segments.data( ), segments.size( ), splits, 8 );
			const bool wr = count == 4 && text_is( splits[ 0 ].m_name, "Door Trigger" ) && splits[ 0 ].m_ticks == 372 &&
			                text_is( splits[ 1 ].m_name, "Cube Area" ) && splits[ 1 ].m_ticks == 560 &&
			                text_is( splits[ 2 ].m_name, "Catapult Trigger" ) && splits[ 2 ].m_ticks == 746 &&
			                text_is( splits[ 3 ].m_name, "Ending Area" ) && splits[ 3 ].m_ticks == 908;

			// an older category: an extra "Portal Enter" and no "Cube Area";
			// "Door Trigger" twice counts once.
			const std::vector< leaderboard::segment_t > other{
			    { "Ricochet - Door Trigger", 370 },    { "Ricochet - Portal Enter", 100 },
			    { "Ricochet - Door Trigger", 1 },      { "Ricochet - Catapult Trigger", 280 },
			    { "Old Ricochet - Ending Area", 160 }, { "Flags", 70 } };
			count             = boards::match_segments( set, other.data( ), other.size( ), splits, 8 );
			const bool routed = count == 3 && text_is( splits[ 0 ].m_name, "Door Trigger" ) &&
			                    splits[ 0 ].m_ticks == 370 && text_is( splits[ 1 ].m_name, "Catapult Trigger" ) &&
			                    splits[ 1 ].m_ticks == 751 && text_is( splits[ 2 ].m_name, "Ending Area" ) &&
			                    splits[ 2 ].m_ticks == 911;

			// the capacity holds.
			const bool capped = boards::match_segments( set, segments.data( ), segments.size( ), splits, 2 ) == 2 &&
			                    splits[ 1 ].m_ticks == 560;

			// the player renamed every rule: one segment per split rule and the finish.
			triggers::trigger_set_t renamed = set;
			for( triggers::rule_t& rule : renamed.m_rules )
				rule.m_name += " (mine)";

			count            = boards::match_segments( renamed, segments.data( ), segments.size( ), splits, 8 );
			const bool order = count == 4 && text_is( splits[ 0 ].m_name, "Door Trigger (mine)" ) &&
			                   splits[ 3 ].m_ticks == 908;
			const bool unsure = boards::match_segments( renamed, segments.data( ), 3, splits, 8 ) == 0 &&
			                    boards::match_segments( set, segments.data( ), 0, splits, 8 ) == 0;

			// the player's own zones (#918): Propulsion Intro's #1 run has the
			// boards' Long Shot, Ending Portal Entry and Flags, as many as the
			// zones and the finish. taken in order they made Ramp 5.96 and
			// Drop 9.26; a set of zones goes to the run's demo instead.
			triggers::trigger_set_t zones;
			zones.m_name           = "Propulsion Intro";
			zones.m_default_action = triggers::action_t::split;
			zones.m_rules.resize( 3 );
			zones.m_rules[ 0 ].m_name   = "Start";
			zones.m_rules[ 0 ].m_kind   = triggers::rule_kind_t::load;
			zones.m_rules[ 0 ].m_action = triggers::action_t::force_start;
			zones.m_rules[ 1 ].m_name   = "Ramp";
			zones.m_rules[ 1 ].m_kind   = triggers::rule_kind_t::zone;
			zones.m_rules[ 2 ].m_name   = "Drop";
			zones.m_rules[ 2 ].m_kind   = triggers::rule_kind_t::zone;
			const std::vector< leaderboard::segment_t > board{ { "Propulsion Intro - Long Shot", 358 },
			                                                   { "Propulsion Intro - Ending Portal Entry", 198 },
			                                                   { "Propulsion Intro - Flags", 117 } };
			const bool own_zones = triggers::replayable( zones ) && !triggers::replayable( set ) &&
			                       boards::match_segments( zones, board.data( ), board.size( ), splits, 8 ) == 0;

			if( !( wr && routed && capped && order && unsure && own_zones ) )
				std::printf( "  wr=%d routed=%d capped=%d order=%d unsure=%d own_zones=%d\n", wr, routed, capped, order,
				             unsure, own_zones );

			return wr && routed && capped && order && unsure && own_zones;
		}

		// a set of split rules and its stop rule, as the chambers' are.
		triggers::trigger_set_t split_set( const char* name, std::initializer_list< const char* > rules,
		                                   const char* stop ) {
			triggers::trigger_set_t set;
			set.m_name           = name;
			set.m_default_action = triggers::action_t::split;

			for( const char* rule : rules ) {
				set.m_rules.emplace_back( );
				set.m_rules.back( ).m_name = rule;
			}

			set.m_rules.emplace_back( );
			set.m_rules.back( ).m_name   = stop;
			set.m_rules.back( ).m_action = triggers::action_t::stop;

			return set;
		}

		// a run's golds add up to its time (#722): the segment to the finish,
		// named after the stop rule, is one of them.
		bool test_import_finish( ) {
			const auto total = []( const std::vector< board_gold_t >& golds ) {
				std::int32_t sum{ };

				for( const board_gold_t& gold : golds )
					sum += gold.m_segment.m_ticks;

				return sum;
			};

			// Bridge Intro, changelog 357487: the set doesn't name every leg.
			const std::vector< leaderboard::segment_t > bridge{
			    { "Bridge Intro - Door Trigger", 404 }, { "Bridge Intro - asd", 268 },
			    { "Bridge Intro - Near Button", 44 },   { "Bridge Intro - Button Press", 50 },
			    { "Bridge Intro - End Wall", 252 },     { "Bridge Intro - Dialogue", 10 },
			    { "Bridge Intro - Flags", 83 } };
			std::vector< board_gold_t > golds;
			boards::import_golds( split_set( "Bridge Intro",
			                                 { "Door Trigger", "Button Press", "Cube Portal Passthrough", "End Wall" },
			                                 "Flags" ),
			                      "sp_a2_bridge_intro", bridge.data( ), bridge.size( ), golds );
			const bool single = golds.size( ) == 4 && total( golds ) == 1111 && golds[ 1 ].m_segment.m_ticks == 362 &&
			                    text_is( golds[ 3 ].m_segment.m_name, "Flags" ) && golds[ 3 ].m_segment.m_ticks == 93;

			// Doors, changelog 370127: its last split is the finish.
			const std::vector< leaderboard::segment_t > doors{ { "Doors - Ground Blue", 141 },
			                                                   { "Doors - Ground Orange", 8 },
			                                                   { "Doors - Portal", 92 },
			                                                   { "Doors - Portal Entry", 21 },
			                                                   { "Doors - End Trigger Blue", 31 },
			                                                   { "Doors - End Trigger Orange", 19 },
			                                                   { "Doors - Flags Orange", 59 },
			                                                   { "Doors - Flags Blue", 3 },
			                                                   { "Doors - End", 0 } };
			golds.clear( );
			boards::import_golds( split_set( "Doors",
			                                 { "Ground Blue", "Ground Orange", "Portal", "Portal Entry",
			                                   "End Trigger Blue", "End Trigger Orange", "Flags Blue", "Flags Orange" },
			                                 "End" ),
			                      "mp_coop_doors", doors.data( ), doors.size( ), golds );

			// its pairs are one checkpoint each (#723), at 149, 312 and 374; the
			// players' own golds follow under their rules' names.
			constexpr const char*  names[]{ "Ground", "Portal", "Portal Entry", "End Trigger", "Flags", "End" };
			constexpr std::int32_t ticks[]{ 149, 241, 262, 312, 374, 374 };
			bool coop = golds.size( ) == 12 && text_is( golds[ 6 ].m_segment.m_name, "Ground Blue" ) &&
			            golds[ 6 ].m_segment.m_ticks == 141;
			std::int32_t sum{ };

			for( std::size_t index = 0; coop && index < 6; ++index ) {
				sum += golds[ index ].m_segment.m_ticks;
				coop = text_is( golds[ index ].m_segment.m_name, names[ index ] ) && sum == ticks[ index ];
			}

			return single && coop;
		}

		// a board of runs on new boards' changelogs: place n has changelog
		// 7000 + n.
		std::vector< leaderboard::board_entry_t > changelog_board( std::size_t count ) {
			auto board = long_board( count );

			for( std::size_t place = 0; place < count; ++place )
				board[ place ].m_runners[ 0 ].m_changelog_id = static_cast< std::int64_t >( 7000 + place );

			return board;
		}

		// the boards' splits first: comparing against Ricochet's WR takes
		// its segments from the boards and never downloads its demo. a run
		// the boards have no segments for falls back to its demo, which
		// can't replay Ricochet's entity splits, so its path is what the
		// timer measures the pace against.
		bool test_boards_compare_segments( ) {
			boards_rig_t            rig;
			triggers::trigger_set_t set;

			if( !rig.start( ) || !ricochet_set( set ) )
				return false;

			// Ricochet's set as the player's own file, so the worker finds it.
			const std::string path = triggers::user_path( rig.m_folder.path( ), "sp_a2_ricochet" );
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

			if( !write_file( path, triggers::write_set( set ) ) )
				return false;

			rig.m_network.m_segments    = fixture( "segments_264232.json" );
			rig.m_network.m_segments_id = "7000";
			rig.m_network.m_demo        = walking_demo( "sp_a2_ricochet" );
			rig.m_boards.set_board( "sp_a2_ricochet", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			split_t             splits[ 8 ]{ };
			timer::path_point_t points[ 64 ]{ };
			timer::board_run_t  run{ };
			const auto          ask = [ & ]( timer::comparison_t comparison ) {
                run                  = { };
                run.m_splits         = splits;
                run.m_split_capacity = 8;
                run.m_path           = points;
                run.m_path_capacity  = 64;

                return rig.m_boards.board_run( "sp_a2_ricochet", comparison, run );
			};

			const bool asked = ask( timer::comparison_t::world_record ) && run.m_split_count == 0 &&
			                   text_is( run.m_label, "runner 1 (WR)" ) &&
			                   run.m_ticks == ticks_from_centiseconds( 2000, default_interval_per_tick );
			const bool from_board = wait_until(
			    rig.m_boards, [ & ] { return ask( timer::comparison_t::world_record ) && run.m_split_count == 4; } );
			const bool splits_ok = from_board && text_is( splits[ 0 ].m_name, "Door Trigger" ) &&
			                       splits[ 0 ].m_ticks == 372 && text_is( splits[ 3 ].m_name, "Ending Area" ) &&
			                       splits[ 3 ].m_ticks == 908 && run.m_path_count == 0 &&
			                       rig.m_network.m_urls.find( "/changelog/7000/segments" ) != std::string::npos &&
			                       rig.m_network.m_urls.find( "/demos/" ) == std::string::npos;
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a2_ricochet", panel, timer::comparison_t::world_record );
			const bool noted = text_is( panel.m_compare_note, "4 splits from the board" );

			// row 2 (changelog 7002, demo 502) has no segments on the boards.
			const std::uint32_t revision = rig.m_boards.runs_revision( );
			const bool          picked   = rig.m_boards.compare( "sp_a2_ricochet", 2 ) &&
			                    rig.m_boards.runs_revision( ) != revision;
			const bool paced = wait_until(
			    rig.m_boards, [ & ] { return ask( timer::comparison_t::board_run ) && run.m_path_count == 30; } );
			const bool fallback = paced && run.m_split_count == 0 && text_is( run.m_label, "runner 3 (#3)" ) &&
			                      rig.m_network.m_urls.find( "/changelog/7002/segments" ) != std::string::npos &&
			                      rig.m_network.m_urls.find( "/demos/502/file" ) != std::string::npos &&
			                      points[ 10 ].m_ticks == 10 && points[ 10 ].m_position.m_x == 100.0f;
			rig.m_boards.panel( "sp_a2_ricochet", panel, timer::comparison_t::board_run );
			const bool path_note = std::strncmp( panel.m_compare_note, "No splits recorded for this run", 31 ) == 0;

			// "Board run" with nothing picked on a chamber measures against its WR.
			rig.m_boards.set_board( "sp_a1_intro3", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );
			const bool unpicked = rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::board_run, run ) &&
			                      text_is( run.m_label, "runner 1 (WR)" );

			if( !( asked && splits_ok && noted && picked && fallback && path_note && unpicked ) )
				std::printf( "  asked=%d splits=%d noted=%d picked=%d fallback=%d path_note=%d unpicked=%d note='%s'\n",
				             asked, splits_ok, noted, picked, fallback, path_note, unpicked, panel.m_compare_note );

			return asked && splits_ok && noted && picked && fallback && path_note && unpicked;
		}

		// a view's comparison (the finish screen's Splits tab, #1211) never
		// replaces the run the timer waits for: the timer asks for the run
		// picked on the board (row 2, from its demo) and the view for the WR
		// (from the boards' segments) while that is still out, both asking
		// again every frame as they do, and each gets its own run.
		bool test_boards_view_run( ) {
			boards_rig_t            rig;
			triggers::trigger_set_t set;

			if( !rig.start( ) || !ricochet_set( set ) )
				return false;

			const std::string path = triggers::user_path( rig.m_folder.path( ), "sp_a2_ricochet" );
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

			if( !write_file( path, triggers::write_set( set ) ) )
				return false;

			rig.m_network.m_segments    = fixture( "segments_264232.json" );
			rig.m_network.m_segments_id = "7000";
			rig.m_network.m_demo        = walking_demo( "sp_a2_ricochet" );
			rig.m_boards.set_board( "sp_a2_ricochet", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			split_t             timer_splits[ 8 ]{ };
			split_t             view_splits[ 8 ]{ };
			timer::path_point_t timer_points[ 64 ]{ };
			timer::board_run_t  timer_run{ };
			timer::board_run_t  view_run{ };
			const auto          ask = [ & ] {
                timer_run                  = { };
                timer_run.m_splits         = timer_splits;
                timer_run.m_split_capacity = 8;
                timer_run.m_path           = timer_points;
                timer_run.m_path_capacity  = 64;
                view_run                   = { };
                view_run.m_splits          = view_splits;
                view_run.m_split_capacity  = 8;
                const bool timer_asked = rig.m_boards.board_run( "sp_a2_ricochet", timer::comparison_t::board_run,
				                                                          timer_run );

                return rig.m_boards.view_run( "sp_a2_ricochet", timer::comparison_t::world_record, view_run ) &&
                       timer_asked;
			};

			// the timer's run (A) goes out first; the view's (B) while it is out.
			const bool picked = rig.m_boards.compare( "sp_a2_ricochet", 2 ) && ask( ) && timer_run.m_path_count == 0 &&
			                    view_run.m_split_count == 0;
			const bool both = wait_until(
			    rig.m_boards, [ & ] { return ask( ) && timer_run.m_path_count == 30 && view_run.m_split_count == 4; } );

			const bool right = both && text_is( timer_run.m_label, "runner 3 (#3)" ) && timer_run.m_split_count == 0 &&
			                   timer_points[ 10 ].m_ticks == 10 && text_is( view_run.m_label, "runner 1 (WR)" ) &&
			                   text_is( view_splits[ 0 ].m_name, "Door Trigger" ) && view_splits[ 3 ].m_ticks == 908 &&
			                   view_run.m_path_count == 0;
			if( !( picked && both && right ) )
				std::printf( "  picked=%d both=%d right=%d timer path %zu, view splits %zu\n", picked, both, right,
				             timer_run.m_path_count, view_run.m_split_count );

			return picked && both && right;
		}

		// the player's own board run (#360): found by their Steam ID, its
		// time and its splits come the way any board
		// run's do while the WR's come beside them (neither fetch cancels
		// the other), and its demo downloads for the PB ghost.
		bool test_boards_own_run( ) {
			boards_rig_t            rig;
			triggers::trigger_set_t set;

			if( !rig.start( ) || !ricochet_set( set ) )
				return false;

			const std::string path = triggers::user_path( rig.m_folder.path( ), "sp_a2_ricochet" );
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

			if( !write_file( path, triggers::write_set( set ) ) )
				return false;

			// the player is runner 3 (changelog 7002, demo 502): the boards
			// have segments for the WR only.
			rig.m_network.m_segments    = fixture( "segments_264232.json" );
			rig.m_network.m_segments_id = "7000";
			rig.m_network.m_demo        = walking_demo( "sp_a2_ricochet" );
			rig.m_boards.set_steam_id( 10003ULL );
			split_t            own_splits[ 8 ]{ };
			split_t            wr_splits[ 8 ]{ };
			std::int32_t       own_ticks{ };
			std::int32_t       wr_ticks{ };
			const std::int32_t expected = ticks_from_centiseconds( 2002, default_interval_per_tick );
			rig.m_boards.set_board( "sp_a2_ricochet", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			char       demo[ 512 ]{ };
			const bool fetched = wait_until( rig.m_boards, [ & ] {
				const std::size_t wr  = run_splits( rig.m_boards, "sp_a2_ricochet", timer::comparison_t::world_record,
				                                    wr_ticks, wr_splits, 8 );
				const std::size_t own = run_splits( rig.m_boards, "sp_a2_ricochet", timer::comparison_t::personal_best,
				                                    own_ticks, own_splits, 8 );

				return wr == 4 && own == 0 && own_ticks == expected &&
				       rig.m_boards.run_demo( "sp_a2_ricochet", timer::comparison_t::personal_best, robot_t::none, demo,
				                              sizeof( demo ) ) == boards::run_status_t::ready;
			} );
			const bool demo_ok = fetched && std::filesystem::exists( std::filesystem::u8path( demo ) ) &&
			                     rig.m_network.m_urls.find( "/changelog/7002/segments" ) != std::string::npos &&
			                     rig.m_network.m_urls.find( "/demos/502/file" ) != std::string::npos;

			// a ghost racing the WR (#371) gets the WR's demo, another run's,
			// the same way; best segments race no board run.
			char       wr_demo[ 512 ]{ };
			const bool wr = wait_until( rig.m_boards,
			                            [ & ] {
				                            return rig.m_boards.run_demo( "sp_a2_ricochet",
				                                                          timer::comparison_t::world_record,
				                                                          robot_t::none, wr_demo, sizeof( wr_demo ) ) ==
				                                   boards::run_status_t::ready;
			                            } ) &&
			                std::strcmp( wr_demo, demo ) != 0 &&
			                rig.m_network.m_urls.find( "/demos/500/file" ) != std::string::npos &&
			                rig.m_boards.run_demo( "sp_a2_ricochet", timer::comparison_t::best_segments, robot_t::none,
			                                       wr_demo, sizeof( wr_demo ) ) == boards::run_status_t::unknown;

			// someone not on the board has no run there.
			rig.m_boards.set_steam_id( 99999ULL );
			const bool none = run_splits( rig.m_boards, "sp_a2_ricochet", timer::comparison_t::personal_best, own_ticks,
			                              own_splits, 8 ) == 0 &&
			                  own_ticks == no_time &&
			                  rig.m_boards.run_demo( "sp_a2_ricochet", timer::comparison_t::personal_best,
			                                         robot_t::none, demo,
			                                         sizeof( demo ) ) == boards::run_status_t::unknown;

			if( !( fetched && demo_ok && wr && none ) )
				std::printf( "  fetched=%d demo=%d wr=%d none=%d\n", fetched, demo_ok, wr, none );

			return fetched && demo_ok && wr && none;
		}

		// your PB is your board run and the split set is your own zones
		// (#918): the boards' segments of the run name another category's
		// rules, one per zone plus the finish, so taken in order they would
		// fit. they aren't: the run's demo replays the zones and gives the
		// ticks the run crossed them.
		bool test_boards_own_zones( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			// the player is runner 3 (changelog 7002, demo 502).
			rig.m_network.m_segments =
			    R"([{"name": "Walk - Long Shot", "ticks": 5}, {"name": "Walk - Ending Portal Entry", "ticks": 20}, {"name": "Walk - Flags", "ticks": 4}])";
			rig.m_network.m_segments_id = "7002";
			rig.m_network.m_demo        = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_steam_id( 10003ULL );
			rig.m_boards.set_board( "sp_a1_intro3", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			split_t      splits[ 8 ]{ };
			std::int32_t ticks{ };
			const bool   replayed = wait_until( rig.m_boards, [ & ] {
                return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::personal_best, ticks, splits,
				                     8 ) == 2;
            } );
			const bool   crossed  = replayed && text_is( splits[ 0 ].m_name, "Door" ) && splits[ 0 ].m_ticks == 10 &&
			                     text_is( splits[ 1 ].m_name, "Exit" ) && splits[ 1 ].m_ticks == 20 &&
			                     rig.m_network.m_urls.find( "/changelog/7002/segments" ) != std::string::npos &&
			                     rig.m_network.m_urls.find( "/demos/502/file" ) != std::string::npos;

			if( !crossed )
				std::printf( "  replayed=%d %s %d, %s %d\n", replayed, splits[ 0 ].m_name, splits[ 0 ].m_ticks,
				             splits[ 1 ].m_name, splits[ 1 ].m_ticks );

			return crossed;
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
			                 []( void* context ) { static_cast< watch_log_t* >( context )->m_log += "back;"; },
			                 &log } );

			game_state_t state{ };
			const auto   frame = [ & ] { events.dispatch( frame_event_t{ 0, 0.0f, &state } ); };

			// plays, waits through playback and a load, and comes back at the menu.
			const bool played = watch.play( "/x/a.dem", "A" ) && watch.waiting( ) &&
			                    events.listener_count( event_t::frame ) == 1 && log.m_log == "play:/x/a.dem:A;";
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
			const bool back = !watch.waiting( ) && log.m_log == "play:/x/a.dem:A;back;" &&
			                  events.listener_count( event_t::frame ) == 0;

			// a demo that never starts: back after start_frames at the menu.
			watch.play( "/x/b.dem", nullptr );

			for( int index = 0; index < boards::DemoWatch::start_frames; ++index )
				frame( );

			const bool still = watch.waiting( );
			frame( );
			const bool given_up = !watch.waiting( ) && log.m_log.size( ) > 5 &&
			                      log.m_log.compare( log.m_log.size( ) - 5, 5, "back;" ) == 0;

			// one that doesn't play doesn't wait.
			log.m_play_result  = false;
			const bool refused = !watch.play( "/x/c.dem", nullptr ) && !watch.waiting( ) &&
			                     events.listener_count( event_t::frame ) == 0;

			return played && during && back && still && given_up && refused;
		}

		// #1480: a list goes on when the demo player read the demo's stop
		// frame, wherever its own tick stopped (a coop level's demo ends
		// paused, short of its length). any other stop (Stop, the pause menu's
		// exit, disconnect, a map) ends the list and brings the screen back
		// (#1475).
		bool test_demo_watch_list( ) {
			struct list_log_t {
				std::string   m_log;
				std::uint32_t m_ends{ };
			} log;
			Events            events;
			boards::DemoWatch watch;
			watch.install( { &events,
			                 []( void* context, const char* path, const char* ) {
				                 static_cast< list_log_t* >( context )->m_log +=
				                     std::filesystem::u8path( path ).filename( ).u8string( ) + ";";

				                 return true;
			                 },
			                 []( void* context ) { static_cast< list_log_t* >( context )->m_log += "back;"; }, &log,
			                 []( void* context ) { return static_cast< list_log_t* >( context )->m_ends; } } );

			game_state_t state{ };
			const auto   play = [ & ]( bool to_end ) {
                copy_text( state.m_map, "mp_coop_start" );
                state.m_demo_playback = true;
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );
                log.m_ends += to_end ? 2 : 0;  // one per split-screen slot
                state.m_demo_playback = false;
                state.m_map[ 0 ]      = '\0';
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			};

			const std::vector< std::string > paths{ "/x/a.dem", "/x/b.dem", "/x/c.dem" };
			if( !watch.play_list( paths, "Run" ) )
				return false;

			play( true );  // played to its stop frame: on to b
			const bool next = watch.waiting( ) && watch.list_index( ) == 1 && log.m_log == "a.dem;b.dem;";
			play( false );  // the player left: the list ends, back to the screen
			const bool left = !watch.waiting( ) && log.m_log == "a.dem;b.dem;back;";

			// without a way to tell, a list's demo that stops ends the list.
			log.m_log.clear( );
			watch.install( { &events, []( void*, const char*, const char* ) { return true; },
			                 []( void* context ) { static_cast< list_log_t* >( context )->m_log += "back;"; }, &log } );

			const bool untold = watch.play_list( paths, "Run" ) && ( play( true ), !watch.waiting( ) ) &&
			                    log.m_log == "back;";
			if( !next || !left || !untold )
				std::printf( "  watch list: %s\n", log.m_log.c_str( ) );

			return next && left && untold;
		}

		// #1486: a jump to another demo of the list is its own intent: the
		// demo it replaces stops without ending the list or moving it on,
		// list_index turns once that demo is gone, and the demo picked goes on
		// to the next at the engine's end as any other.
		bool test_demo_watch_jump( ) {
			struct list_log_t {
				std::string   m_log;
				std::uint32_t m_ends{ };
			} log;
			Events            events;
			boards::DemoWatch watch;
			watch.install( { &events,
			                 []( void* context, const char* path, const char* ) {
				                 static_cast< list_log_t* >( context )->m_log +=
				                     std::filesystem::u8path( path ).filename( ).u8string( ) + ";";

				                 return true;
			                 },
			                 []( void* context ) { static_cast< list_log_t* >( context )->m_log += "back;"; }, &log,
			                 []( void* context ) { return static_cast< list_log_t* >( context )->m_ends; } } );

			game_state_t state{ };
			const auto   frame = [ & ]( bool playing, bool loading ) {
                copy_text( state.m_map, playing || loading ? "sp_a1_intro1" : "" );
                state.m_demo_playback = playing;
                state.m_loading       = loading;
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			};

			const std::vector< std::string > paths{ "/x/a.dem", "/x/b.dem", "/x/c.dem", "/x/d.dem" };
			if( !watch.play_list( paths, "Run" ) )
				return false;

			frame( true, false );

			// forward to c: a still plays a frame, then stops at the menu, then c loads.
			const bool picked = watch.jump( 2 ) && log.m_log == "a.dem;c.dem;";
			frame( true, false );
			const bool before = watch.list_index( ) == 0;
			frame( false, false );
			frame( false, false );
			frame( false, true );
			frame( true, false );
			const bool forward = watch.waiting( ) && watch.list_index( ) == 2 && log.m_log == "a.dem;c.dem;";

			// back to b, straight into its load: then b plays to its end, on to c.
			const bool back_picked = watch.jump( 1 );
			frame( false, true );
			frame( true, false );
			const bool back = back_picked && watch.list_index( ) == 1;
			log.m_ends += 2;
			frame( false, false );
			frame( false, false );
			const bool chained = watch.waiting( ) && watch.list_index( ) == 2 &&
			                     log.m_log == "a.dem;c.dem;b.dem;c.dem;";

			// past the list, or without one, nothing plays.
			const bool refused = !watch.jump( 4 ) && ( watch.cancel( ), !watch.jump( 0 ) );
			if( !picked || !before || !forward || !back || !chained || !refused )
				std::printf( "  watch jump: %d %d %d %d %d %d %s\n", picked, before, forward, back, chained, refused,
				             log.m_log.c_str( ) );

			return picked && before && forward && back && chained && refused;
		}

		// #1486: the map selector's rows: a map a row, with the split that
		// ends in it; a map with several demos lists each under it, in order.
		bool test_playback_list_rows( ) {
			const boards::list_demo_t demos[]{
			    { "Container Ride", 600, 600 },
			    { "Portal Carousel", 300, no_time },
			    { "Portal Carousel", 200, 1100 },
			    { "Portal Gun", 1000, no_time },
			};

			boards::list_row_t rows[ 8 ]{ };
			const std::size_t  count = boards::list_rows( demos, 4, 2, rows, 8 );
			const auto         is = [ & ]( std::size_t row, std::int32_t demo, bool map, bool current, const char* name,
                                   const char* time ) {
                return rows[ row ].m_demo == demo && rows[ row ].m_map == map && rows[ row ].m_current == current &&
                       std::strcmp( rows[ row ].m_name, name ) == 0 && std::strcmp( rows[ row ].m_time, time ) == 0;
			};

			const bool listed = count == 5 && is( 0, 0, true, false, "Container Ride", "10.00" ) &&
			                    is( 1, 1, true, false, "Portal Carousel", "18.33" ) &&
			                    is( 2, 1, false, false, "Demo 1", "5.00" ) &&
			                    is( 3, 2, false, true, "Demo 2", "3.33" ) && is( 4, 3, true, false, "Portal Gun", "" );

			// a map's single demo is its row; rows past the room are left out.
			const bool single = boards::list_rows( demos, 4, 3, rows, 3 ) == 3 &&
			                    is( 0, 0, true, false, "Container Ride", "10.00" ) &&
			                    is( 2, 1, false, false, "Demo 1", "5.00" ) &&
			                    boards::list_rows( demos, 1, 0, rows, 8 ) == 1 && rows[ 0 ].m_current;
			if( !listed || !single )
				std::printf( "  list rows: %zu, %s %s / %s %s\n", count, rows[ 0 ].m_name, rows[ 0 ].m_time,
				             rows[ 1 ].m_name, rows[ 1 ].m_time );

			return listed && single;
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

		// #1130: in a demo that plays its ticks in pairs every jump lands on
		// the parity DemoStart gives: skips, the seek bar, go to a tick, back
		// to the start and the frame step, as absolute seeks, the position
		// showing where it lands.
		bool test_playback_aligned_jumps( ) {
			struct context_t {
				std::string  m_commands;
				std::int32_t m_parity{ 0 };
				std::int32_t m_demo_tick{ 0 };
				std::int32_t m_jumped{ -1 };
			} context;
			Ui                                  ui;
			Events                              events;
			boards::PlaybackControls            controls;
			boards::PlaybackControls::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_context = &context;
			sources.m_command = []( void* context, const char* command ) {
				static_cast< context_t* >( context )->m_commands += std::string( command ) + ";";
				return true;
			};

			sources.m_seek_parity = []( void* context ) { return static_cast< context_t* >( context )->m_parity; };
			sources.m_demo_tick   = []( void* context ) { return static_cast< context_t* >( context )->m_demo_tick; };
			sources.m_jumping     = []( void* context, std::int32_t tick ) {
                static_cast< context_t* >( context )->m_jumped = tick;
			};

			if( !controls.install( sources ) )
				return false;

			// a demo 601 ticks long, at its tick 121.
			TempFolder  folder{ "playback_aligned" };
			std::string header( demos::header_size, '\0' );
			std::memcpy( &header[ 0 ], demos::demo_magic, sizeof( demos::demo_magic ) );
			const std::int32_t ticks = 601;
			std::memcpy( &header[ 8 + 4 + 4 + 4 * 260 + 4 ], &ticks, sizeof( ticks ) );
			const std::string path = folder.file( "run.dem" );
			std::ofstream{ std::filesystem::u8path( path ), std::ios::binary } << header;
			controls.set_demo( path.c_str( ), "Portal Gun" );
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			state.m_tick          = 1121;
			context.m_demo_tick   = 121;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			const bool shown = controls.showing( ) && controls.position( ) == 121;

			// Right from 121 is 421 forward: 422. Left from there 122 back: 122.
			context.m_commands.clear( );
			controls.key( ui_key::right );
			const bool ahead = context.m_commands == "demo_gototick 422 0 0;" && controls.position( ) == 422 &&
			                   context.m_jumped == 422;
			controls.key( ui_key::left );
			const bool back = context.m_commands == "demo_gototick 422 0 0;demo_gototick 122 0 0;" &&
			                  controls.position( ) == 122;

			// the seek bar's step 21 (315) forward: 316; go to 301 back from there:
			// 300; back to the start: 0; past the end: 600.
			context.m_commands.clear( );
			const bool bar =
			    controls.seek_segment( 21 ) && controls.position( ) == 316 && controls.seek_to( 301 ) &&
			    controls.position( ) == 300 && controls.restart( ) && controls.position( ) == 0 &&
			    controls.seek_to( 900 ) && controls.position( ) == 600 &&
			    context.m_commands ==
			        "demo_gototick 316 0 0;demo_gototick 300 0 0;demo_gototick 0 0 0;demo_gototick 600 0 0;";

			// odd ticks: back to the start is 1; a frame step from 1 is 3, paused.
			context.m_parity = 1;
			context.m_commands.clear( );
			const bool odd = controls.restart( ) && controls.position( ) == 1 && controls.step( ) &&
			                 controls.paused( ) && context.m_commands == "demo_gototick 1 0 0;demo_gototick 3 0 1;";

			// a demo without pairs: the steps stay relative, the frame step one tick.
			context.m_parity = -1;
			context.m_commands.clear( );
			const bool pairless = controls.seek( 300 ) && controls.step( ) && controls.seek_to( 301 ) &&
			                      context.m_commands ==
			                          "demo_gototick 300 1 1;demo_gototick 1 1 1;demo_gototick 301 0 1;";
			controls.remove( );

			if( !( shown && ahead && back && bar && odd && pairless ) )
				std::printf( "  shown=%d ahead=%d back=%d bar=%d odd=%d pairless=%d commands=%s\n", shown, ahead, back,
				             bar, odd, pairless, context.m_commands.c_str( ) );

			return shown && ahead && back && bar && odd && pairless;
		}

		// #1480: the demo's last tick is never seen playing; one that ran to
		// its stop frame fills the bar, one the player left stays where it was.
		bool test_playback_full_at_end( ) {
			struct context_t {
				std::int32_t  m_demo_tick{ };
				std::uint32_t m_ends{ };
			} context;
			Ui                                  ui;
			Events                              events;
			boards::PlaybackControls            controls;
			boards::PlaybackControls::sources_t sources{ };
			sources.m_ui        = &ui;
			sources.m_events    = &events;
			sources.m_context   = &context;
			sources.m_command   = []( void*, const char* ) { return true; };
			sources.m_demo_tick = []( void* context ) { return static_cast< context_t* >( context )->m_demo_tick; };
			sources.m_demo_ends = []( void* context ) { return static_cast< context_t* >( context )->m_ends; };

			if( !controls.install( sources ) )
				return false;

			TempFolder  folder{ "playback_end" };
			std::string header( demos::header_size, '\0' );
			std::memcpy( &header[ 0 ], demos::demo_magic, sizeof( demos::demo_magic ) );
			const std::int32_t ticks = 600;
			std::memcpy( &header[ 8 + 4 + 4 + 4 * 260 + 4 ], &ticks, sizeof( ticks ) );
			const std::string path = folder.file( "run.dem" );
			std::ofstream{ std::filesystem::u8path( path ), std::ios::binary } << header;

			game_state_t state{ };
			const auto   play = [ & ]( bool to_end ) {
                controls.set_demo( path.c_str( ), "Run" );
                copy_text( state.m_map, "mp_coop_start" );
                state.m_demo_playback = true;

                for( context.m_demo_tick = 0; context.m_demo_tick < ticks; context.m_demo_tick += 33 ) {
                    state.m_tick = 1000 + context.m_demo_tick;
                    events.dispatch( frame_event_t{ 0, 0.0f, &state } );
                }

                context.m_ends += to_end ? 1 : 0;
                state.m_demo_playback = false;
                state.m_map[ 0 ]      = '\0';
                events.dispatch( frame_event_t{ 0, 0.0f, &state } );

                return controls.position( );
			};

			const std::int32_t ended = play( true );
			const std::int32_t left  = play( false );
			controls.remove( );

			if( ended != ticks || left != 594 )
				std::printf( "  ended at %d, left at %d\n", ended, left );

			return ended == ticks && left == 594;
		}

		bool test_playback_controls( ) {
			Ui                                  ui;
			Events                              events;
			std::string                         commands;
			boards::PlaybackControls            controls;
			boards::PlaybackControls::sources_t sources{ };
			hud::HudRegistry                    registry;
			registry.install( ui, nullptr );
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_hud     = &registry;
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
			const auto   frame = [ & ] { events.dispatch( frame_event_t{ 0, 0.0f, &state } ); };

			// nothing plays: nothing shows, nothing is run.
			frame( );
			const bool idle = !controls.showing( ) && commands.empty( );

			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			state.m_tick          = 1000;
			frame( );
			const bool shown = controls.showing( ) && ui.showing( boards::PlaybackControls::screen_id ) &&
			                   controls.length( ) == 600 && commands == "demo_timescale 1;";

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
			const bool keys = commands == "demo_togglepause;demo_gototick 300 1 1;demo_gototick 1 1 1;demo_timescale "
			                              "2;demo_timescale 1;demo_timescale 0.5;" &&
			                  controls.paused( ) && controls.speed( ) == boards::normal_speed - 1;

			// the seek bar jumps to its step's share; the position follows once the tick moves.
			commands.clear( );
			const bool segment = controls.seek_segment( 20 ) && commands == "demo_gototick 300 0 1;";
			state.m_tick       = 5000;
			frame( );
			const bool rebased = controls.position( ) == 300;
			state.m_tick       = 5900;
			frame( );
			const bool capped = controls.position( ) == 600;

			// a seek back (#426): the game stops the demo, loads its map again
			// and skips to the tick, its own. the controls stay up through
			// that, the same demo with its length, at the new position at once.
			commands.clear( );
			const bool back = controls.seek( -300 ) && controls.position( ) == 300 &&
			                  commands == "demo_gototick -300 1 1;";
			state.m_demo_playback = false;
			frame( );
			state.m_loading       = true;
			state.m_demo_playback = true;
			frame( );
			const bool kept = controls.showing( ) && ui.showing( boards::PlaybackControls::screen_id ) &&
			                  controls.length( ) == 600 && controls.has_length( ) && controls.position( ) == 300;
			state.m_loading = false;
			state.m_tick    = 5010;
			frame( );
			const bool rewound = controls.showing( ) && controls.length( ) == 600 && controls.position( ) == 310;

			// the run's other demo plays on from the moment it is told (#667).
			const std::int32_t shorter = 510;
			std::memcpy( &header[ 8 + 4 + 4 + 4 * 260 + 4 ], &shorter, sizeof( shorter ) );
			const std::string side = folder.file( "side.dem" );
			std::ofstream{ std::filesystem::u8path( side ), std::ios::binary } << header;
			commands.clear( );
			controls.switch_demo( side.c_str( ), "Orange", 220 );
			const bool switched = commands.empty( ) && controls.length( ) == 510 && controls.position( ) == 220 &&
			                      controls.paused( ) && controls.speed( ) == boards::normal_speed - 1;
			state.m_demo_playback = false;
			frame( );
			state.m_demo_playback = true;
			state.m_tick          = 5011;
			frame( );

			if( !switched )
				return false;

			const bool goes_on = commands == "demo_gototick 220 0 1;" && controls.showing( ) &&
			                     controls.position( ) == 220 && controls.paused( );
			frame( );

			if( !goes_on )
				return false;

			commands.clear( );
			const bool console = controls.command( "seek", "-60" ) && controls.command( "stop", "" ) &&
			                     !controls.command( "dance", "" ) && commands == "demo_gototick -60 1 1;stopdemo;";

			// H fades the whole demo UI out and in (#717); the keys still work, and
			// it is back once playback ends.
			commands.clear( );
			controls.key( ui_key::h );
			const bool clean = controls.clean( ) && controls.showing( ) &&
			                   ui.showing( boards::PlaybackControls::screen_id ) && commands.empty( );
			controls.key( ui_key::space );

			const bool still = commands == "demo_togglepause;" && controls.command( "hide", "" ) &&
			                   !controls.clean( ) && controls.set_clean( true );
			if( !clean || !still )
				return false;

			// C fades only the bar (#805): the HUD stays and the keys still work.
			// nothing is left in its place (#948): out of sight at once, nothing
			// takes a click, and C brings it back. the HUD is lifted clear of
			// the bar only while it shows. hiding the whole UI on top keeps the
			// bar hidden, and showing it again brings back the rest without it.
			controls.set_clean( false );
			const bool lifted_up = registry.lifted( );
			commands.clear( );
			controls.key( ui_key::c );
			const bool bar = controls.bar_hidden( ) && !controls.clean( ) &&
			                 ui.showing( boards::PlaybackControls::screen_id ) && commands.empty( );
			const bool nothing = controls.bar_out_of_sight( ) && !registry.lifted( );
			controls.key( ui_key::c );

			const bool shown_again = !controls.bar_hidden( ) && !controls.bar_out_of_sight( ) && registry.lifted( );
			if( !lifted_up || !nothing || !shown_again )
				return false;

			controls.key( ui_key::c );
			controls.key( ui_key::h );
			const bool both = controls.clean( ) && controls.bar_hidden( ) && controls.bar_out_of_sight( ) &&
			                  !registry.lifted( );
			controls.key( ui_key::h );
			const bool rest = !controls.clean( ) && controls.bar_hidden( ) && controls.bar_out_of_sight( ) &&
			                  !registry.lifted( );

			const bool back_bar = controls.command( "bar", "" ) && !controls.bar_hidden( ) &&
			                      !controls.bar_out_of_sight( ) && !controls.set_bar_hidden( false ) &&
			                      controls.set_bar_hidden( true ) && controls.set_clean( true );
			if( !bar || !both || !rest || !back_bar )
				return false;

			// playback ended: the controls close.
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';
			frame( );
			const bool hidden = !controls.clean( ) && !controls.bar_hidden( ) && !controls.showing( ) &&
			                    !ui.showing( boards::PlaybackControls::screen_id ) && !registry.lifted( );

			// the screen has nothing but the bar: no hint or pill shows in its
			// place, and the mouse moving over the demo calls nothing (#948).
			const std::string page    = read_text( fixture_path( "../src/ui/screens/playback/playback.rml" ) );
			const bool        no_hint = !page.empty( ) && page.find( "hint" ) == std::string::npos &&
			                     page.find( "show_bar" ) == std::string::npos &&
			                     page.find( "mousemove" ) == std::string::npos &&
			                     page.find( "data-class-hidden=\"clean || bar_hidden\"" ) != std::string::npos;

			char text[ 64 ];
			boards::format_speed_command( 0, text, sizeof( text ) );
			const bool speed_line = std::strcmp( text, "demo_timescale 0.25" ) == 0;

			controls.remove( );
			registry.remove( );

			return idle && shown && moved && keys && segment && rebased && capped && back && kept && rewound &&
			       console && hidden && no_hint && speed_line && events.listener_count( event_t::frame ) == 0;
		}

		// Escape asks "Leave the demo?" before it stops (#1401): the demo pauses
		// under the question, Escape takes it back and plays on from the same
		// tick, Enter leaves. Other keys wait for the answer.
		bool test_playback_leave( ) {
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

			game_state_t state{ };
			const auto   frame = [ & ] { events.dispatch( frame_event_t{ 0, 0.0f, &state } ); };

			// no demo: nothing to ask.
			const bool idle = !controls.ask_leave( ) && !controls.asking( );

			state.m_demo_playback = true;
			state.m_tick          = 1000;
			frame( );
			state.m_tick = 1120;
			frame( );

			// Escape asks and pauses the playing demo; the position holds.
			commands.clear( );
			controls.key( ui_key::escape );
			const bool asked = controls.asking( ) && controls.paused( ) && controls.showing( ) &&
			                   commands == "demo_togglepause;" && controls.position( ) == 120;

			// under the question the other keys do nothing.
			commands.clear( );
			controls.key( ui_key::space );
			controls.key( ui_key::right );
			controls.key( ui_key::r );
			const bool waited = commands.empty( ) && controls.asking( ) && controls.paused( ) && !controls.ask_leave( );

			// Escape again: Keep watching, playing on from the same tick.
			controls.key( ui_key::escape );
			const bool kept = !controls.asking( ) && !controls.paused( ) && commands == "demo_togglepause;" &&
			                  controls.position( ) == 120 && controls.showing( );

			// a demo the player paused stays paused after Keep watching.
			commands.clear( );
			controls.key( ui_key::space );
			controls.key( ui_key::escape );
			const bool paused_ask  = controls.asking( ) && controls.paused( ) && commands == "demo_togglepause;";
			const bool paused_kept = controls.cancel_leave( ) && !controls.asking( ) && controls.paused( ) &&
			                         commands == "demo_togglepause;" && !controls.cancel_leave( );

			// Enter leaves: the question's pause ends with it, then the demo stops.
			// a demo the player paused just stops.
			commands.clear( );
			controls.key( ui_key::escape );
			controls.key( ui_key::enter );
			const bool left_paused = !controls.asking( ) && commands == "stopdemo;";

			// the stopped demo asks nothing more (Enter on a focused Stop clicks
			// it after the key), and the bar's controls wait under the question.
			const bool no_ask_again = !controls.ask_leave( ) && !controls.asking( );
			state.m_demo_playback   = false;
			frame( );
			state.m_demo_playback = true;
			frame( );
			commands.clear( );
			const bool console_ask = controls.command( "esc", "" ) && controls.asking( ) && controls.paused( );
			const bool held        = !controls.toggle_pause( ) && !controls.seek( 60 ) && !controls.seek_to( 0 ) &&
			                  !controls.step( ) && !controls.set_speed( 0 ) && !controls.set_clean( true ) &&
			                  !controls.set_bar_hidden( true ) && controls.paused( ) && commands == "demo_togglepause;";
			const bool left = controls.command( "enter", "" ) && !controls.asking( ) && !controls.paused( ) &&
			                  commands == "demo_togglepause;demo_togglepause;stopdemo;" &&
			                  !controls.command( "enter", "" );

			// the question closes with the demo, and a new demo starts without it.
			state.m_demo_playback = false;
			frame( );
			state.m_demo_playback = true;
			frame( );
			const bool reasked    = controls.ask_leave( ) && controls.asking( );
			state.m_demo_playback = false;
			frame( );
			const bool closed     = reasked && !controls.asking( ) && !controls.showing( );
			state.m_demo_playback = true;
			frame( );
			const bool fresh = controls.showing( ) && !controls.asking( ) && !controls.paused( );

			// the dialog fades with the asking binding, Stop asks, Leave and Keep
			// watching answer.
			const std::string page   = read_text( fixture_path( "../src/ui/screens/playback/playback.rml" ) );
			const bool        dialog = page.find( "reveal\" data-class-hidden=\"!asking\"" ) != std::string::npos &&
			                    page.find( "data-event-click=\"ask_leave()\">Stop" ) != std::string::npos &&
			                    page.find( "data-event-click=\"stop()\">Leave" ) != std::string::npos &&
			                    page.find( "data-event-click=\"cancel()\">Keep watching" ) != std::string::npos;

			controls.remove( );
			return idle && asked && waited && kept && paused_ask && paused_kept && left_paused && no_ask_again &&
			       console_ask && held && left && closed && fresh && dialog;
		}

		// a chamber's first answer counts as out until it is in, or too late;
		// while a screen holds its times, answers wait (#643).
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

		// the browser lists a chapter's times once all of them are in, and none
		// changes after that; the chapters beside it are asked for then.
		bool test_cm_waits( ) {
			Ui         ui;
			Events     events;
			TempFolder folder{ "cm_waits" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			struct board_t {
				std::int32_t  m_record{ no_time };
				bool          m_pending{ true };
				bool          m_hold{ };
				std::uint32_t m_revision{ 1 };
				std::string   m_asked;
			} board;
			cm::cm_actions_t actions{ };
			actions.m_context = &board;
			actions.m_board   = []( void* context, const char* map, cm::board_entry_t& entry ) {
                auto& from = *static_cast< board_t* >( context );
                from.m_asked += std::string{ map } + ";";
                entry = { from.m_record, 0 };

                return from.m_record != no_time;
			};

			actions.m_board_pending = []( void* context, const char* map, bool ) {
				// the chapter's last chamber answers last.
				return static_cast< board_t* >( context )->m_pending && std::strcmp( map, "sp_a1_intro7" ) == 0;
			};

			actions.m_board_hold = []( void* context, bool hold ) {
				static_cast< board_t* >( context )->m_hold = hold;
			};

			actions.m_board_revision = []( void* context ) { return static_cast< board_t* >( context )->m_revision; };

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool waiting = screen.waiting( ) && !board.m_hold &&
			                     board.m_asked.find( "sp_a2_laser_intro;" ) == std::string::npos;

			game_state_t state{ };
			state.m_loading  = true;
			const auto frame = [ & ] { events.dispatch( frame_event_t{ 0, 0.0f, &state } ); };
			board.m_record   = 600;
			++board.m_revision;
			frame( );
			const bool still = screen.waiting( );
			board.m_pending  = false;
			++board.m_revision;
			frame( );
			const bool shown = !screen.waiting( ) && board.m_hold &&
			                   std::strcmp( screen.rows( )[ 0 ].m_world_record, "10.00" ) == 0 &&
			                   board.m_asked.find( "sp_a2_laser_intro;" ) != std::string::npos;

			// nothing is asked or built while nothing changes.
			const std::uint32_t builds = screen.builds( );
			board.m_asked.clear( );
			frame( );
			const bool idle = screen.builds( ) == builds && board.m_asked.empty( );

			// a known chapter shows at once; closing lets everything in.
			screen.select_chapter( 1 );
			const bool known = !screen.waiting( ) && board.m_hold;
			screen.close( );
			const bool closed = !board.m_hold;
			screen.remove( );
			store.close( );

			return waiting && still && shown && idle && known && closed;
		}

		// the browser's Board tab: the boards' panel for the selected chamber,
		// rebuilt when their answers change; Watch, Video, Compare and Practice
		// with this partner go to the client.
		// a coop board's rows on the panel (#1100): each player has their own
		// Watch, Video and Practice with this partner, which pass that
		// player; practice waits while the client learns their robot; the
		// keyboard walks each player's buttons, then the run's Compare.
		bool test_cm_board_coop_players( ) {
			Ui             ui;
			Events         events;
			TempFolder     folder{ "cm_coop_board" };
			Store          store;
			boards::Boards boards;

			if( !store.open( folder.path( ) ) )
				return false;

			boards::boards_sources_t board_sources{ };
			if( !boards.install( board_sources ) )
				return false;

			boards.set_steam_id( 300010ULL );
			const auto now = static_cast< std::int64_t >( std::time( nullptr ) );
			boards.set_board( "sp_a1_intro1", coop_board( 4, true ), board_status_t::ok,
			                  leaderboard::source_t::new_boards, now );

			struct log_t {
				boards::Boards*     m_boards;
				std::string         m_log;
				cm::partner_ready_t m_ready;
			} log{ &boards, { }, cm::partner_ready_t::ready };

			cm::cm_actions_t actions{ };
			actions.m_context     = &log;
			actions.m_board_panel = []( void* context, const char* map, boards::board_panel_t& panel ) {
				static_cast< log_t* >( context )->m_boards->panel( map, panel );
			};

			actions.m_watch_run = []( void* context, const char*, std::int32_t row, std::int32_t runner ) {
				static_cast< log_t* >( context )->m_log += "watch:" + std::to_string( row ) + ":" +
				                                           std::to_string( runner ) + ";";

				return true;
			};

			actions.m_watch_video = []( void* context, const char*, std::int32_t row, std::int32_t runner ) {
				static_cast< log_t* >( context )->m_log += "video:" + std::to_string( row ) + ":" +
				                                           std::to_string( runner ) + ";";

				return true;
			};

			actions.m_compare_run = []( void* context, const char*, std::int32_t row ) {
				static_cast< log_t* >( context )->m_log += "compare:" + std::to_string( row ) + ";";
				return true;
			};

			actions.m_board_revision = []( void* context ) {
				return static_cast< log_t* >( context )->m_boards->revision( );
			};

			actions.m_partner_ready = []( void* context, const char*, std::int64_t demo ) {
				auto* log = static_cast< log_t* >( context );
				log->m_log += "ready?" + std::to_string( demo ) + ";";

				return log->m_ready;
			};

			actions.m_practice_partner = []( void* context, const char*, std::int64_t demo ) {
				static_cast< log_t* >( context )->m_log += "partner:" + std::to_string( demo ) + ";";
				return true;
			};

			actions.m_partner_offered = []( void* ) { return true; };

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			screen.key( ui_key::b );
			cm::ChamberPanel&            panel = screen.panel( );
			const boards::board_panel_t& rows  = panel.board_panel( );
			const boards::board_row_t&   first = rows.m_rows[ 0 ];
			const bool shown = panel.board_shown( ) && rows.m_count == 4 && first.m_coop && first.m_demos[ 0 ] == 700 &&
			                   first.m_demos[ 1 ] == 701 && !first.m_has_video[ 0 ] && first.m_has_video[ 1 ];

			// each player's buttons pass that player.
			const bool each = panel.watch_run( 1, 1 ) && panel.watch_video( 1, 1 ) && panel.practice_partner( 1, 1 ) &&
			                  panel.practice_partner( 2, 0 ) &&
			                  log.m_log == "watch:1:1;video:1:1;ready?703;partner:703;ready?704;partner:704;";

			// the robot isn't known yet: nothing starts until the boards
			// answer again, then the same player's practice does.
			log.m_log.clear( );
			log.m_ready        = cm::partner_ready_t::waiting;
			const bool waiting = !panel.practice_partner( 3, 1 ) && panel.practice_waiting( ) == 707 &&
			                     log.m_log == "ready?707;";
			log.m_ready     = cm::partner_ready_t::ready;
			const bool idle = !panel.update( ) && panel.practice_waiting( ) == 707;
			boards.set_board( "sp_a1_intro1", coop_board( 4, true ), board_status_t::ok,
			                  leaderboard::source_t::new_boards, now );
			const bool started = panel.update( ) && panel.practice_waiting( ) == 0 &&
			                     log.m_log == "ready?707;ready?707;partner:707;";

			// a robot the client can't learn starts nothing.
			log.m_log.clear( );
			log.m_ready       = cm::partner_ready_t::failed;
			const bool failed = !panel.practice_partner( 0, 0 ) && panel.practice_waiting( ) == 0 &&
			                    log.m_log == "ready?700;";
			log.m_ready = cm::partner_ready_t::ready;

			// the keyboard: Tab focuses the player's own run (the first); its
			// buttons run blue's Watch, Video (none: skipped) and Practice,
			// orange's three, then Compare.
			log.m_log.clear( );
			screen.key( ui_key::tab );
			const auto at          = [ & ]( cm::board_button_t button ) { return panel.board_button( ) == button; };
			const bool watch_first = at( cm::board_button_t::watch );
			screen.key( ui_key::right );
			const bool practice = at( cm::board_button_t::practice );
			screen.key( ui_key::right );
			const bool watch_partner = at( cm::board_button_t::watch_partner );
			screen.key( ui_key::right );
			const bool video_partner = at( cm::board_button_t::video_partner );
			screen.key( ui_key::right );
			const bool practice_partner = at( cm::board_button_t::practice_partner );
			screen.key( ui_key::enter );
			const bool pressed = log.m_log == "ready?701;partner:701;";
			screen.key( ui_key::right );
			const bool compare_last = at( cm::board_button_t::compare ) || at( cm::board_button_t::practice_partner );

			screen.close( );

			const bool keys = watch_first && practice && watch_partner && video_partner && practice_partner &&
			                  pressed && compare_last;
			if( !( shown && each && waiting && idle && started && failed && keys ) )
				std::printf( "  shown=%d each=%d waiting=%d idle=%d started=%d failed=%d keys=%d/%d%d%d%d%d%d log=%s\n",
				             shown, each, waiting, idle, started, failed, keys, watch_first, practice, watch_partner,
				             video_partner, practice_partner, pressed, log.m_log.c_str( ) );

			return shown && each && waiting && idle && started && failed && keys;
		}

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
			boards.set_board( "sp_a1_intro1", long_board( 300 ), board_status_t::ok, leaderboard::source_t::new_boards,
			                  static_cast< std::int64_t >( std::time( nullptr ) ) );

			struct log_t {
				boards::Boards* m_boards;
				std::string     m_log;
				bool            m_offered;
			} log{ &boards, { }, true };

			cm::cm_actions_t actions{ };
			actions.m_context = &log;
			actions.m_board   = []( void* context, const char* map, cm::board_entry_t& entry ) {
                return static_cast< log_t* >( context )->m_boards->lookup( map, entry );
			};

			actions.m_board_panel = []( void* context, const char* map, boards::board_panel_t& panel ) {
				static_cast< log_t* >( context )->m_boards->panel( map, panel );
			};

			actions.m_watch_run = []( void* context, const char* map, std::int32_t row, std::int32_t ) {
				static_cast< log_t* >( context )->m_log += std::string( "watch:" ) + map + ":" + std::to_string( row ) +
				                                           ";";

				return true;
			};

			actions.m_watch_video = []( void* context, const char* map, std::int32_t row, std::int32_t runner ) {
				static_cast< log_t* >( context )->m_log += std::string( "video:" ) + map + ":" + std::to_string( row ) +
				                                           ":" + std::to_string( runner ) + ";";

				return true;
			};

			actions.m_compare_run = []( void* context, const char* map, std::int32_t row ) {
				static_cast< log_t* >( context )->m_log += std::string( "compare:" ) + map + ":" +
				                                           std::to_string( row ) + ";";

				return row >= 0;
			};

			actions.m_board_revision = []( void* context ) {
				return static_cast< log_t* >( context )->m_boards->revision( );
			};

			// #857: Practice with this partner, while a recorded partner is
			// offered; only a coop run's players have it (#1100).
			actions.m_partner_ready    = []( void*, const char*, std::int64_t ) { return cm::partner_ready_t::ready; };
			actions.m_practice_partner = []( void* context, const char* map, std::int64_t demo ) {
				static_cast< log_t* >( context )->m_log += std::string( "partner:" ) + map + ":" +
				                                           std::to_string( demo ) + ";";

				return true;
			};

			actions.m_partner_offered = []( void* context ) { return static_cast< log_t* >( context )->m_offered; };

			Config                  config;
			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_config  = &config;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			// the table has the WR; the panel's own tab first.
			const bool table = screen.selected( ) == 0 &&
			                   std::strcmp( screen.rows( )[ 0 ].m_world_record, "20.00" ) == 0 &&
			                   std::strcmp( screen.detail( ).m_rank, "#142" ) == 0 && !screen.panel( ).board_shown( ) &&
			                   screen.panel( ).board_panel( ).m_count == 0;
			screen.key( ui_key::b );
			const boards::board_panel_t& panel = screen.panel( ).board_panel( );

			// the whole board scrolls (#1097): it opens with the window around the player's place.
			const bool shown =
			    screen.panel( ).board_shown( ) && panel.m_count == boards::max_window_rows && panel.m_total == 300 &&
			    panel.m_own == 141 &&
			    panel.m_first ==
			        row_window_around( 300, static_cast< std::int32_t >( boards::max_window_rows ), 141 ) &&
			    panel.m_rows[ row_window_slot( 141, static_cast< std::int32_t >( boards::max_window_rows ) ) ].m_you &&
			    std::strcmp( panel.m_rank, "300 runs on the board" ) == 0;

			const bool actions_ran =
			    screen.panel( ).watch_run( 12, 0 ) && screen.panel( ).watch_video( 3, 0 ) &&
			    screen.panel( ).compare_run( 2 ) && !screen.panel( ).compare_run( -1 ) &&
			    !screen.panel( ).practice_partner( 141, 0 ) &&
			    log.m_log ==
			        "watch:sp_a1_intro1:12;video:sp_a1_intro1:3:0;compare:sp_a1_intro1:2;compare:sp_a1_intro1:-1;";

			// the partner turned off: the board built again has no practice button.
			log.m_offered = false;
			log.m_log.clear( );
			screen.key( ui_key::b );
			screen.key( ui_key::b );
			const bool not_offered = !screen.panel( ).practice_partner( 141, 0 ) && log.m_log.empty( );
			log.m_offered          = true;

			// the keyboard reaches the rows' buttons (#876): Tab focuses the
			// player's row (no demo: Compare only); Down goes to the next, where
			// Right moves to Watch and Enter presses it; Up goes back, where
			// only Compare is left; Shift+Tab from the board and Escape give
			// the keys back.
			const auto row_focus = []( std::int32_t place ) {
				return static_cast< std::int32_t >( cm::panel_focus_t::board_row ) + place;
			};

			cm::ChamberPanel& keys = screen.panel( );
			screen.key( ui_key::tab );
			const bool on_row = static_cast< std::int32_t >( keys.focus( ) ) == row_focus( 141 ) &&
			                    keys.board_button( ) == cm::board_button_t::compare;
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			screen.key( ui_key::enter );
			const bool pressed = static_cast< std::int32_t >( keys.focus( ) ) == row_focus( 142 ) &&
			                     keys.board_button( ) == cm::board_button_t::watch &&
			                     log.m_log == "watch:sp_a1_intro1:142;";
			screen.key( ui_key::up );
			screen.key( ui_key::right );
			const bool no_demo = static_cast< std::int32_t >( keys.focus( ) ) == row_focus( 141 ) &&
			                     keys.board_button( ) == cm::board_button_t::compare;

			// WR, a scroll far down and My PB: the window follows; a focused
			// row scrolled away is bound again before its button acts.
			keys.jump_board( true );
			const bool at_top = panel.m_first == 0 && panel.m_rows[ 0 ].m_entry == 0;
			keys.show_window( 250 );
			const bool scrolled =
			    panel.m_first == 250 &&
			    panel.m_rows[ row_window_slot( 250, static_cast< std::int32_t >( boards::max_window_rows ) ) ]
			            .m_entry == 250;
			screen.key( ui_key::enter );
			const bool rebound = panel.m_first <= 141 &&
			                     141 < panel.m_first + static_cast< std::int32_t >( panel.m_count ) &&
			                     log.m_log.find( "compare:sp_a1_intro1:141;" ) != std::string::npos;
			keys.jump_board( false );
			const bool own_place =
			    panel.m_rows[ row_window_slot( 141, static_cast< std::int32_t >( boards::max_window_rows ) ) ].m_you;
			screen.key( ui_key::tab, true );
			const bool left_rows = keys.focus( ) == cm::panel_focus_t::none && screen.showing( );
			screen.key( ui_key::tab );
			screen.key( ui_key::escape );

			const bool row_keys = on_row && pressed && no_demo && at_top && scrolled && rebound && own_place &&
			                      left_rows && keys.focus( ) == cm::panel_focus_t::none && screen.showing( );
			if( !row_keys )
				std::printf(
				    "  on_row=%d pressed=%d no_demo=%d at_top=%d scrolled=%d rebound=%d own=%d left_rows=%d log=%s\n",
				    on_row, pressed, no_demo, at_top, scrolled, rebound, own_place, left_rows, log.m_log.c_str( ) );

			log.m_log.clear( );

			// a newer answer is picked up at the next frame.
			auto quicker         = long_board( 300 );
			quicker[ 0 ].m_score = 1500;
			boards.set_board( "sp_a1_intro1", quicker, board_status_t::stale, leaderboard::source_t::new_boards,
			                  static_cast< std::int64_t >( std::time( nullptr ) ) - 7200 );
			game_state_t state{ };
			state.m_loading = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			const bool rebuilt = std::strcmp( screen.rows( )[ 0 ].m_world_record, "15.00" ) == 0 &&
			                     std::strstr( screen.panel( ).board_panel( ).m_note, "2 h ago" ) != nullptr;

			screen.key( ui_key::b );
			const bool back = !screen.panel( ).board_shown( );

			// the runs and the board take turns.
			const bool history = !screen.panel( ).board_shown( );
			screen.panel( ).show_board( true );
			const bool swapped = screen.panel( ).board_shown( ) && screen.panel( ).board_panel( ).m_count > 0;
			screen.panel( ).show_board( false );
			const bool runs = !screen.panel( ).board_shown( ) && screen.panel( ).board_panel( ).m_count == 0;

			// the open tab is remembered: the browser opens on the board again.
			screen.panel( ).show_board( true );
			screen.remove( );
			const bool remembered = screen.install( sources ) && screen.open( ) && screen.panel( ).board_shown( );

			// and so is the chamber it showed, played or not.
			screen.select_chamber( 2 );
			screen.close( );
			const bool browsed = screen.open( ) && screen.selected( ) == 2;

			screen.remove( );
			boards.remove( );
			store.close( );

			return table && shown && actions_ran && not_offered && row_keys && rebuilt && back && history && swapped &&
			       runs && remembered && browsed;
		}

		// --- the first start's import (#523) ---

		// a made-up player; the recorded answers below are public board data.
		constexpr const char*   import_profile = "76561198000000042";
		constexpr std::uint64_t import_steam_id{ 76561198000000042ULL };

		// the player's scores in the boards' format: Turret Intro and the
		// coop Laser Crusher as their recorded changelogs end, and Ricochet,
		// whose newest run's segments are the recorded segments_264232.json.
		constexpr const char* import_scores =
		    R"([{"map_id":"47756","score":1475,"timestamp":"2026-10-24T14:48:15","changelog_id":366394,"is_multiplayer":false,"rank":1},)"
		    R"({"map_id":"47751","score":1631,"timestamp":"2026-09-01T18:00:00","changelog_id":264232,"is_multiplayer":false,"rank":40},)"
		    R"({"map_id":"52740","score":3753,"timestamp":"2025-01-05T10:00:00","changelog_id":131881,"is_multiplayer":true,"rank":3}])";

		// Ricochet's changelog in the boards' format: the run with segments,
		// and an older one the boards read none for.
		constexpr const char* import_ricochet_changes =
		    R"([{"id":264232,"timestamp":"2026-09-01T18:00:00","profile_number":"76561198000000042","score":1631,"map_id":"47751","demo_id":90001,"banned":false,"verified":true},)"
		    R"({"id":264001,"timestamp":"2026-08-20T12:00:00","profile_number":"76561198000000042","score":1702,"map_id":"47751","demo_id":90000,"banned":false,"verified":true}])";

		struct import_network_t {
			std::string m_urls;  // every URL asked for, one per line
			int         m_requests{ };
			bool        m_online{ true };
			bool        m_coop_fails{ };  // the coop changelog answers 500
		};

		os::http_response_t import_transport( void* context, const os::http_request_t& request ) {
			auto* network = static_cast< import_network_t* >( context );
			++network->m_requests;
			network->m_urls += std::string{ request.m_url } + "\n";

			os::http_response_t response{ };

			if( !network->m_online )
				return response;

			const std::string url{ request.m_url };
			std::string       body;

			if( url.find( "/profile/scores/" + std::string{ import_profile } ) != std::string::npos )
				body = import_scores;
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=47756" ) != std::string::npos )
				body = fixture( "changelog_sp_47756.json" );
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=47751" ) != std::string::npos )
				body = import_ricochet_changes;
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=52740" ) != std::string::npos && !network->m_coop_fails )
				body = fixture( "changelog_coop_52740.json" );
			else if( url.find( "/changelog/264232/segments" ) != std::string::npos )
				body = fixture( "segments_264232.json" );
			else if( url.find( "/segments" ) != std::string::npos )
				body = "null";

			if( body.empty( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 500;

				return response;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			response.m_status   = os::http_status_t::ok;
			response.m_code     = 200;
			response.m_received = body.size( );

			return response;
		}

		struct import_rig_t {
			TempFolder                                       m_folder{ "board_import" };
			Store                                            m_store;
			Config                                           m_config;
			import_network_t                                 m_network;
			Leaderboard                                      m_leaderboard;
			boards::Boards                                   m_boards;
			std::vector< std::pair< std::string, toast_t > > m_toasts;

			~import_rig_t( ) {
				m_boards.remove( );
				m_leaderboard.remove( );
				m_store.close( );
			}

			// Ricochet's set is the player's own file, so its segments match.
			bool start( ) {
				g_board_now = static_cast< std::int64_t >( std::time( nullptr ) );
				triggers::trigger_set_t set;
				const std::string       path = triggers::user_path( m_folder.path( ), "sp_a2_ricochet" );
				std::error_code         error;
				std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

				if( !ricochet_set( set ) || !write_file( path, triggers::write_set( set ) ) ||
				    !m_store.open( m_folder.path( ) ) )
					return false;

				m_leaderboard.set_transport( import_transport, &m_network );
				m_leaderboard.set_clock( board_clock, nullptr );

				if( !m_leaderboard.install( m_config, m_store, m_folder.path( ) ) )
					return false;

				boards::boards_sources_t sources{ };
				sources.m_leaderboard = &m_leaderboard;
				sources.m_config      = &m_config;
				sources.m_clock       = &board_clock_plain;
				sources.m_store       = &m_store;
				sources.m_user_data   = m_folder.path( );
				sources.m_toast       = []( void* context, const char* text, toast_t kind ) {
                    static_cast< import_rig_t* >( context )->m_toasts.emplace_back( text, kind );
				};

				sources.m_toast_context      = this;
				sources.m_import_interval_ms = 1;
				sources.m_first_import       = true;

				return m_boards.install( sources );
			}

			bool wait_import( ) {
				return wait_until( m_boards, [ this ] { return !m_boards.board_import( ).running( ); } );
			}

			std::int64_t count( const char* sql ) const {
				sqlite3*      database{ };
				sqlite3_stmt* statement{ };
				std::int64_t  value = -1;

				const auto path = m_folder.file( store_file_name );
				if( sqlite3_open_v2( path.c_str( ), &database, SQLITE_OPEN_READONLY, nullptr ) == SQLITE_OK &&
				    sqlite3_prepare_v2( database, sql, -1, &statement, nullptr ) == SQLITE_OK &&
				    sqlite3_step( statement ) == SQLITE_ROW )
					value = sqlite3_column_int64( statement, 0 );

				sqlite3_finalize( statement );
				sqlite3_close_v2( database );

				return value;
			}

			// cached_response waits until every queued store write landed.
			void flush( ) const {
				std::string  body;
				std::int64_t fetched_at{ };
				m_store.cached_response( "flush", body, fetched_at );
			}
		};

		// the changelog runs the boards count, as the import reads them.
		std::size_t recorded_runs( const char* name ) {
			const std::string                    body = fixture( name );
			std::vector< leaderboard::change_t > changes;
			leaderboard::parse_changelog( body.data( ), body.size( ), changes );

			return changes.size( );
		}

		// once the game told the Steam ID, the player's PBs, their PB
		// history and the golds of their board runs land in the store
		// marked as from the boards, from the recorded answers: a toast says
		// it started and what came in, and it only ever reads. a second
		// import (Settings' button) leaves one copy of each row, and the
		// next start with the same Steam ID doesn't import again.
		bool test_boards_import( ) {
			import_rig_t rig;

			if( !rig.start( ) )
				return false;

			const bool quiet = rig.m_network.m_requests == 0 && !rig.m_boards.board_import( ).running( );
			rig.m_boards.set_steam_id( import_steam_id );

			if( !rig.m_boards.board_import( ).running( ) || !rig.wait_import( ) ||
			    rig.m_boards.board_import( ).state( ) != boards::import_state_t::done )
				return false;

			rig.flush( );

			// the PBs: the board's, the chamber's PB with no local run.
			chamber_stats_t stats{ };
			const bool      pbs = rig.m_store.chamber( "sp_a2_turret_intro", "cm", stats ) &&
			                 stats.m_board_pb_ticks == ticks_from_centiseconds( 1475, default_interval_per_tick ) &&
			                 stats.m_pb_ticks == stats.m_board_pb_ticks && stats.m_local_pb_ticks == no_time &&
			                 rig.m_store.chamber( "mp_coop_paint_longjump_intro", "cm", stats ) &&
			                 stats.m_board_pb_ticks == ticks_from_centiseconds( 3753, default_interval_per_tick ) &&
			                 rig.m_store.chamber( "sp_a2_ricochet", "cm", stats ) &&
			                 stats.m_board_pb_ticks == ticks_from_centiseconds( 1631, default_interval_per_tick );

			// the history: every counted run, newest first, each with the one it replaced.
			const std::size_t turret_runs = recorded_runs( "changelog_sp_47756.json" );
			const std::size_t coop_runs   = recorded_runs( "changelog_coop_52740.json" );
			pb_t              history[ max_store_history ]{ };
			const std::size_t turret = rig.m_store.pb_history( "sp_a2_turret_intro", "cm", history, max_store_history );
			const bool        histories = turret_runs > 1 && turret == turret_runs && history[ 0 ].m_board &&
			                       history[ 0 ].m_ticks == ticks_from_centiseconds( 1475, default_interval_per_tick ) &&
			                       history[ 0 ].m_previous_ticks == history[ 1 ].m_ticks &&
			                       history[ turret - 1 ].m_previous_ticks == no_time &&
			                       rig.m_store.pb_history( "sp_a2_ricochet", "cm", history, max_store_history ) == 2 &&
			                       history[ 1 ].m_ticks == ticks_from_centiseconds( 1702, default_interval_per_tick );

			// the golds: Ricochet's four splits from its run's segments, and the
			// segment to the finish (#722); they add up to its time.
			split_t            golds[ max_store_splits ]{ };
			const char* const  names[]{ "Door Trigger", "Cube Area", "Catapult Trigger", "Ending Area", "Flags" };
			const std::int32_t segments[]{ 372, 188, 186, 162, 71 };

			bool gold = rig.m_store.gold_splits( "sp_a2_ricochet", "cm", golds, max_store_splits ) == 5;
			for( std::size_t index = 0; gold && index < 5; ++index )
				gold = text_is( golds[ index ].m_name, names[ index ] ) && golds[ index ].m_ticks == segments[ index ];

			// marked as from the boards.
			const auto history_rows = static_cast< std::int64_t >( turret_runs + coop_runs + 2 );
			const bool sources      = rig.count( "select count( * ) from board_pbs" ) == 3 &&
			                     rig.count( "select count( * ) from pb_history where source = 1" ) == history_rows &&
			                     rig.count( "select count( * ) from pb_history where source = 0" ) == 0 &&
			                     rig.count( "select count( * ) from golds where source = 1" ) == 5;

			// reads only: the scores, three changelogs and Ricochet's two runs'
			// segments (Turret Intro and the coop chamber have no split rules).
			std::size_t lines{ };
			bool        reads = rig.m_network.m_urls.find( "/changelog/264232/segments" ) != std::string::npos &&
			             rig.m_network.m_urls.find( "/changelog/264001/segments" ) != std::string::npos;

			for( std::size_t start = 0, end = 0;
			     ( end = rig.m_network.m_urls.find( '\n', start ) ) != std::string::npos; start = end + 1, ++lines ) {
				const std::string url = rig.m_network.m_urls.substr( start, end - start );
				reads                 = reads && ( url.find( "/profile/scores/" ) != std::string::npos ||
                                   url.find( "/changelog" ) != std::string::npos );
			}

			reads = reads && lines == 6;

			char summary[ 128 ]{ };
			boards::format_import_summary( 3, 5, static_cast< std::size_t >( history_rows ), summary,
			                               sizeof( summary ) );
			const bool toasts = rig.m_toasts.size( ) == 2 &&
			                    rig.m_toasts[ 0 ].first == "Importing your times from the boards" &&
			                    rig.m_toasts[ 1 ].first == summary && rig.m_toasts[ 1 ].second == toast_t::success;
			const bool marked = text_is( rig.m_config.text( rig.m_config.find( boards::Boards::imported_setting ) ),
			                             import_profile );

			// again, from Settings: nothing doubles.
			const bool again = rig.m_boards.import_again( ) && rig.wait_import( ) &&
			                   rig.m_boards.board_import( ).state( ) == boards::import_state_t::done;
			rig.flush( );
			const bool once = again && rig.count( "select count( * ) from board_pbs" ) == 3 &&
			                  rig.count( "select count( * ) from pb_history" ) == history_rows &&
			                  rig.count( "select count( * ) from golds" ) == 5;

			// the same Steam ID again (the next start) imports nothing.
			const int requests = rig.m_network.m_requests;
			rig.m_boards.set_steam_id( import_steam_id );
			rig.m_boards.poll( );
			const bool not_again = !rig.m_boards.board_import( ).running( ) && rig.m_network.m_requests == requests;

			if( !( quiet && pbs && histories && gold && sources && reads && toasts && marked && once && not_again ) )
				std::printf( "    import: quiet %d pbs %d histories %d gold %d sources %d reads %d (%u) toasts %d "
				             "marked %d once %d not_again %d\n",
				             quiet, pbs, histories, gold, sources, reads, static_cast< unsigned >( lines ), toasts,
				             marked, once, not_again );

			return quiet && pbs && histories && gold && sources && reads && toasts && marked && once && not_again;
		}

		// a local run that beats an imported time wins: the timer's PB is
		// the local one and the gold it beat is the player's own.
		bool test_boards_import_local_wins( ) {
			import_rig_t rig;

			if( !rig.start( ) )
				return false;

			rig.m_boards.set_steam_id( import_steam_id );

			if( !rig.wait_import( ) || rig.m_boards.board_import( ).state( ) != boards::import_state_t::done )
				return false;

			attempt_t attempt{ };
			copy_text( attempt.m_map, "sp_a2_ricochet" );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = 900;
			attempt.m_started_at = g_board_now;
			const split_t splits[]{
			    { "Door Trigger", 360 }, { "Cube Area", 560 }, { "Catapult Trigger", 750 }, { "Ending Area", 900 } };
			rig.m_store.record_attempt( attempt, splits, 4 );
			rig.flush( );

			chamber_stats_t stats{ };
			split_t         golds[ max_store_splits ]{ };

			return rig.m_store.chamber( "sp_a2_ricochet", "cm", stats ) && stats.m_pb_ticks == 900 &&
			       stats.m_local_pb_ticks == 900 &&
			       stats.m_board_pb_ticks == ticks_from_centiseconds( 1631, default_interval_per_tick ) &&
			       rig.m_store.gold_splits( "sp_a2_ricochet", "cm", golds, max_store_splits ) == 5 &&
			       golds[ 0 ].m_ticks == 360 && golds[ 1 ].m_ticks == 188 &&
			       rig.count( "select source from golds where name = 'Door Trigger'" ) == 0 &&
			       rig.count( "select source from golds where name = 'Cube Area'" ) == 1;
		}

		// a request that fails (offline from the start, or one chamber's
		// changelog midway) stops the import with nothing written: the store
		// is as it was, a toast says so, and the next start tries again. the
		// Leaderboards row switched off cancels a running import the same way.
		bool test_boards_import_failed( ) {
			import_rig_t rig;

			if( !rig.start( ) )
				return false;

			// a local run, so "as it was" isn't just empty.
			attempt_t attempt{ };
			copy_text( attempt.m_map, "sp_a2_turret_intro" );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = 1000;
			attempt.m_started_at = g_board_now;
			rig.m_store.record_attempt( attempt, nullptr, 0 );
			rig.flush( );

			const auto untouched = [ & ] {
				rig.flush( );
				chamber_stats_t stats{ };
				pb_t            history[ 4 ]{ };

				return rig.m_store.chamber( "sp_a2_turret_intro", "cm", stats ) && stats.m_pb_ticks == 1000 &&
				       stats.m_board_pb_ticks == no_time &&
				       rig.m_store.pb_history( "sp_a2_turret_intro", "cm", history, 4 ) == 1 && !history[ 0 ].m_board &&
				       !rig.m_store.chamber( "sp_a2_ricochet", "cm", stats ) &&
				       rig.count( "select count( * ) from board_pbs" ) == 0 &&
				       rig.count( "select count( * ) from pb_history where source = 1" ) == 0 &&
				       rig.count( "select count( * ) from golds" ) == 0;
			};

			const auto unmarked = [ & ] {
				return text_is( rig.m_config.text( rig.m_config.find( boards::Boards::imported_setting ) ), "" );
			};

			rig.m_network.m_online = false;
			rig.m_boards.set_steam_id( import_steam_id );
			const bool offline = rig.wait_import( ) &&
			                     rig.m_boards.board_import( ).state( ) == boards::import_state_t::failed &&
			                     untouched( ) && unmarked( ) && !rig.m_toasts.empty( ) &&
			                     rig.m_toasts.back( ).second == toast_t::warning;

			// back online, but the coop chamber's changelog fails after the
			// scores and two changelogs came in.
			rig.m_network.m_online     = true;
			rig.m_network.m_coop_fails = true;
			const std::size_t toasts   = rig.m_toasts.size( );
			const bool        midway   = rig.m_boards.import_again( ) && rig.wait_import( ) &&
			                    rig.m_boards.board_import( ).state( ) == boards::import_state_t::failed &&
			                    rig.m_network.m_urls.find( "chamber=52740" ) != std::string::npos && untouched( ) &&
			                    unmarked( ) && rig.m_toasts.size( ) == toasts + 2 &&
			                    rig.m_toasts.back( ).second == toast_t::warning;

			// switched off while it runs: cancelled, nothing written.
			rig.m_network.m_coop_fails = false;
			const bool started         = rig.m_boards.import_again( ) && rig.m_boards.board_import( ).running( );
			rig.m_boards.set_enabled( false );
			const bool cancelled = started && !rig.m_boards.board_import( ).running( ) &&
			                       rig.m_boards.board_import( ).state( ) != boards::import_state_t::done &&
			                       untouched( ) && !rig.m_boards.import_again( ) && unmarked( );

			if( !( offline && midway && cancelled ) )
				std::printf( "    import failed: offline %d midway %d cancelled %d\n", offline, midway, cancelled );

			return offline && midway && cancelled;
		}

		// the summary toast counts each kind, in the singular for one.
		bool test_import_summary( ) {
			char text[ 128 ]{ };
			boards::format_import_summary( 54, 120, 310, text, sizeof( text ) );
			const bool many = text_is( text, "Imported from the boards: 54 PBs, 120 golds and 310 PB history entries" );
			boards::format_import_summary( 1, 1, 1, text, sizeof( text ) );

			return many && text_is( text, "Imported from the boards: 1 PB, 1 gold and 1 PB history entry" );
		}

		// a coop board run's splits from its demo are on the run's own clock
		// (#1141), as the ghost (#1132): Lasers-style, blue's demo of a 300
		// tick run from server tick 150 skips 20 of its own ticks 90 ticks in
		// and ends 15 after the finish; its timer says where the run started.
		// the player walks a unit a tick from the start, so the run reaches
		// Door (x 90) at 90 and Exit (x 190) at 190. counted back from the
		// demo's end, both came 14 ticks early.
		bool test_coop_demo_splits( ) {
			const TempFolder folder{ "boards_coop_splits" };
			if( !write_walk_set( folder.path( ), "mp_coop_laser_2" ) )
				return false;

			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_laser_2", 400 );
			add_coop_start( bytes, 0 );
			const auto add = [ & ]( std::int32_t tick, std::int32_t command ) {
				// a host's packet is on the tick after its last command.
				const std::int32_t server = command + 1;
				add_tick_command( bytes, tick, command );
				coop_packet_t packet{ };
				packet.m_tick        = tick;
				packet.m_server_tick = static_cast< std::uint32_t >( server );
				packet.m_origin      = { static_cast< float >( std::max( server - 150, 0 ) ), 0.0f, 0.0f };
				packet.m_conditions  = -1;

				if( server == 161 )
					packet.m_seconds = 11.0f / 60.0f;

				add_coop_packet( bytes, packet );
			};

			for( std::int32_t tick = 0; tick < 140; ++tick )
				add( tick, tick + 100 );

			for( std::int32_t tick = 160; tick + 81 <= 465; ++tick )
				add( tick, tick + 80 );

			add_frame( bytes, 7, 385 );
			const std::string path = std::string{ folder.path( ) } + "/coop.dem";
			if( !write_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) )
				return false;

			split_t                            splits[ 4 ]{ };
			std::size_t                        count{ };
			std::int32_t                       start{ };
			std::vector< timer::path_point_t > run_path;
			const boards::run_status_t status = boards::replay_demo( path.c_str( ), folder.path( ), "mp_coop_laser_2",
			                                                         300, splits, 4, count, run_path, &start );
			const auto                 within = []( std::int32_t ticks, std::int32_t wanted ) {
                return ticks >= wanted - 1 && ticks <= wanted + 1;
			};

			const bool timed = status == boards::run_status_t::ready && count == 2 && start == 150 &&
			                   text_is( splits[ 0 ].m_name, "Door" ) && within( splits[ 0 ].m_ticks, 90 ) &&
			                   text_is( splits[ 1 ].m_name, "Exit" ) && within( splits[ 1 ].m_ticks, 190 );
			if( !timed )
				std::printf( "  status=%d count=%zu start=%d Door %d Exit %d\n", static_cast< int >( status ), count,
				             start, splits[ 0 ].m_ticks, splits[ 1 ].m_ticks );

			return timed;
		}

		// #1146: a split set's entity and portal rules judged from what a
		// demo shows, through the map's outputs.
		constexpr char rules_map[]{
		    "{ \"classname\" \"worldspawn\" }\n"
		    "{ \"classname\" \"trigger_once\" \"model\" \"*1\" \"spawnflags\" \"1\" \"OnStartTouch\" "
		    "\"door_0-proxy\x1bOnProxyRelay2\x1b\x1b"
		    "0\x1b"
		    "1\" }\n"
		    "{ \"classname\" \"func_instance_io_proxy\" \"targetname\" \"door_0-proxy\" \"OnProxyRelay2\" "
		    "\"door_0-door\x1bOpen\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"prop_testchamber_door\" \"targetname\" \"door_0-door\" \"OnOpen\" "
		    "\"door_0-opened\x1bTrigger\x1b\x1b"
		    "0.5\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"door_0-opened\" }\n"
		    "{ \"classname\" \"prop_button\" \"targetname\" \"button_1\" \"OnPressed\" "
		    "\"button_relay\x1bTrigger\x1b\x1b"
		    "1\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"button_relay\" \"OnTrigger\" \"panel\x1b"
		    "Enable\x1b\x1b"
		    "0\x1b-1\" \"OnTrigger\" \"late_trigger\x1b"
		    "Enable\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"trigger_multiple\" \"model\" \"*2\" \"spawnflags\" \"8\" \"OnStartTouch\" "
		    "\"cube_relay\x1bTrigger\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"cube_relay\" }\n"
		    "{ \"classname\" \"logic_script\" \"targetname\" \"@glados\" }\n"
		    "{ \"classname\" \"trigger_once\" \"targetname\" \"late_trigger\" \"model\" \"*3\" \"spawnflags\" \"1\" "
		    "\"StartDisabled\" \"1\" \"OnStartTouch\" \"late_relay\x1bTrigger\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"late_relay\" }\n"
		    "{ \"classname\" \"prop_floor_button\" \"origin\" \"0 500 0\" \"OnPressed\" "
		    "\"unnamed_relay\x1bTrigger\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"unnamed_relay\" }\n" };

		bool rules_set( const char* rules, triggers::trigger_set_t& set ) {
			const std::string text =
			    std::string{ R"({ "version": 1, "name": "Rules", "maps": [ "sp_a1_intro3" ], "rules": [ )" } + rules +
			    " ] }";
			std::string error;

			return triggers::read_set( text.data( ), text.size( ), set, error );
		}

		// #1478: a portal placed in a portal detector's box (the moon shot)
		// and a movie the server had the player play (coop's outro, a
		// command the demo keeps) judge the inputs they send and get.
		bool test_demo_rules_portal_and_movie( ) {
			// clang-format off: an entity lump as a map holds it.
			constexpr char                          text[]{ "{ \"classname\" \"worldspawn\" }\n"
			                                                                         "{ \"classname\" \"func_portal_detector\" \"model\" \"*1\" \"OnStartTouchPortal\" "
			                                                                         "\"@glados\x1bRunScriptCode\x1b"
			                                                                         "BBPortalPlaced()\x1b"
			                                                                         "0\x1b-1\" }\n"
			                                                                         "{ \"classname\" \"logic_script\" \"targetname\" \"@glados\" }\n"
			                                                                         "{ \"classname\" \"logic_playmovie\" \"targetname\" \"movie_outro\" }\n" };
			// clang-format on
			const std::vector< demos::map_model_t > models{ { { 0, 0, 0 }, { 0, 0, 0 } },
			                                                { { 900, -100, -100 }, { 1100, 100, 100 } } };
			demos::map_io_t                         map;
			triggers::trigger_set_t                 set;

			if( !demos::parse_map_io( text, sizeof( text ) - 1, models, map ) ||
			    !rules_set(
			        R"rules({ "name": "Moon", "kind": "entity", "target_name": "@glados", "input": "RunScriptCode", "parameter": "BBPortalPlaced()", "action": "start"
		},
			    { "name": "Outro", "kind": "entity", "target_name": "movie_outro", "input": "PlayMovieForAllPlayers" })rules",
			        set ) )
				return false;

			// a portal beside the box on server tick 1100, one in it on 1300;
			// the outro's line on demo tick 350, another movie's before it.
			std::vector< demos::demo_position_t > positions;
			std::vector< demos::server_tick_t >   ticks;

			for( std::int32_t tick = 0; tick <= 400; tick += 2 ) {
				positions.push_back( { tick, { 0.0f, 0.0f, 0.0f } } );
				ticks.push_back( { tick, tick + 1000 } );
			}

			std::vector< demos::gate_change_t > gates( 2 );

			for( std::size_t index = 0; index < gates.size( ); ++index ) {
				gates[ index ].m_kind     = demos::gate_kind_t::portal;
				gates[ index ].m_prop     = demos::gate_prop_t::activated;
				gates[ index ].m_value    = 1;
				gates[ index ].m_tick     = index == 0 ? 1100 : 1300;
				gates[ index ].m_position = { index == 0 ? 800.0f : 1000.0f, 0.0f, 0.0f };
			}

			const std::vector< demos::console_command_t > commands{
			    { 200, "playvideo_exitcommand_nointerrupt intro end_movie other_movie" },
			    { 350, "playvideo_exitcommand_nointerrupt coop_outro end_movie movie_outro\n" } };
			std::vector< boards::judgement_t > judged;
			boards::judge_rules( &map, set, false, judged );
			std::vector< triggers::replay_event_t > events;
			boards::rule_events( map, set, judged, { &positions, nullptr, &gates, &ticks, false, &commands }, events );
			const bool ok = judged.size( ) == 2 && judged[ 0 ] == boards::judgement_t::judged &&
			                judged[ 1 ] == boards::judgement_t::judged && events.size( ) == 2 &&
			                events[ 0 ].m_tick == 300 && events[ 0 ].m_rule == &set.m_rules[ 0 ] &&
			                events[ 1 ].m_tick == 350 && events[ 1 ].m_rule == &set.m_rules[ 1 ];

			// the demo's commands as the file has them.
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_paint_longjump_intro", 400 );
			add_frame( bytes, 4, 350 );
			const char line[]{ "playvideo_exitcommand_nointerrupt coop_outro end_movie movie_outro" };
			add_int( bytes, static_cast< std::int32_t >( sizeof( line ) ) );
			bytes.insert( bytes.end( ), line, line + sizeof( line ) );
			add_frame( bytes, 7, 400 );
			std::vector< demos::console_command_t > read;

			const bool file = demos::read_console_commands( bytes.data( ), bytes.size( ), read ) && read.size( ) == 1 &&
			                  read[ 0 ].m_tick == 350 && read[ 0 ].m_text == line;
			if( !ok || !file )
				std::printf( "    portal and movie: judged %zu events %zu file %d\n", judged.size( ), events.size( ),
				             file );

			return ok && file;
		}

		bool test_demo_rules( ) {
			const std::vector< demos::map_model_t > models{ { { 0, 0, 0 }, { 0, 0, 0 } },
			                                                { { 0, -64, 0 }, { 64, 64, 64 } },
			                                                { { 900, 900, 0 }, { 964, 964, 64 } },
			                                                { { 150, -64, 0 }, { 250, 64, 64 } } };
			demos::map_io_t                         map;
			const bool parsed = demos::parse_map_io( rules_map, sizeof( rules_map ) - 1, models, map ) &&
			                    map.m_entities.size( ) == 14 && map.m_entities[ 1 ].m_box &&
			                    map.m_entities[ 1 ].m_maxs.m_x == 64.0f && map.m_outputs.size( ) == 9 &&
			                    map.m_entities[ 12 ].m_origin.m_y == 500.0f && map.m_outputs[ 2 ].m_delay == 0.5f &&
			                    map.m_outputs[ 0 ].m_times == 1;

			triggers::trigger_set_t set;
			const bool              read = rules_set( R"({ "name": "Start", "kind": "load", "action": "force_start" },
			    { "name": "Door", "kind": "entity", "target_name": "door_0-proxy", "input": "OnProxyRelay2" },
			    { "name": "Opened", "kind": "entity", "target_name": "door_0-opened", "input": "Trigger" },
			    { "name": "Button", "kind": "entity", "target_name": "button_relay", "input": "Trigger" },
			    { "name": "Refire", "kind": "entity", "target_name": "button_relay", "input": "EnableRefire" },
			    { "name": "Portal", "kind": "portal", "center": [ 500, 0, 0 ], "size": [ 100, 100, 100 ], "angle": 0 },
			    { "name": "Script", "kind": "entity", "target_name": "@glados", "input": "RunScriptCode" },
			    { "name": "Cube", "kind": "entity", "target_name": "cube_relay", "input": "Trigger" },
			    { "name": "After", "kind": "entity", "target_name": "button_relay", "input": "Trigger", "after": "Script" },
			    { "name": "Late", "kind": "entity", "target_name": "late_relay", "input": "Trigger" },
			    { "name": "Unnamed", "kind": "entity", "target_name": "unnamed_relay", "input": "Trigger" },
			    { "name": "Flags", "kind": "flags", "action": "stop" })",
			                                          set );

			// the player walks into the trigger (its box meets the player's
			// at x -16) on tick 185, presses the button on server tick 1250,
			// which turns on a trigger reached on 335, places an orange
			// portal on 1300 and an unnamed button goes down on 1350; the
			// demo's ticks are the server's less 1000.
			std::vector< demos::demo_position_t > positions;
			std::vector< demos::server_tick_t >   ticks;

			for( std::int32_t tick = 100; tick <= 400; tick += 2 ) {
				positions.push_back( { tick, { -100.5f + static_cast< float >( tick - 100 ), 0.0f, 0.0f } } );
				ticks.push_back( { tick, tick + 1000 } );
			}

			std::vector< demos::press_change_t > presses( 2 );
			presses[ 0 ].m_tick = 1250;
			presses[ 0 ].m_down = true;
			copy_text( presses[ 0 ].m_name, "button_1" );
			presses[ 1 ].m_tick     = 1350;
			presses[ 1 ].m_down     = true;
			presses[ 1 ].m_position = { 0.0f, 500.0f, 0.0f };
			std::vector< demos::gate_change_t > gates( 1 );
			gates[ 0 ].m_tick     = 1300;
			gates[ 0 ].m_kind     = demos::gate_kind_t::portal;
			gates[ 0 ].m_prop     = demos::gate_prop_t::activated;
			gates[ 0 ].m_value    = 1;
			gates[ 0 ].m_owner    = 1;
			gates[ 0 ].m_portal   = 2;
			gates[ 0 ].m_position = { 500.0f, 10.0f, 0.0f };

			std::vector< boards::judgement_t > judged;
			boards::judge_rules( &map, set, false, judged );
			std::vector< triggers::replay_event_t > events;
			boards::rule_events( map, set, judged, { &positions, &presses, &gates, &ticks, false }, events );
			std::vector< triggers::replay_point_t > points;

			for( const demos::demo_position_t& position : positions )
				points.push_back( { position.m_tick, position.m_origin } );

			split_t           splits[ 8 ]{ };
			const std::size_t count = boards::judged_enough( set, judged )
			                              ? triggers::replay_splits( set, "cm", points.data( ), points.size( ),
			                                                         events.data( ), events.size( ), splits, 8 )
			                              : 0;
			const auto        split = [ & ]( std::size_t index, const char* name, std::int32_t ticks_in ) {
                return index < count && std::strcmp( splits[ index ].m_name, name ) == 0 &&
                       splits[ index ].m_ticks == ticks_in;
			};

			// the trigger's door opens on the touch (0.5 s later its relay),
			// the button's relay a second after the press and its refire a
			// tick after that; a script's input and a trigger only cubes
			// touch can't be judged, nor a rule after one that can't.
			const bool judging = count == 7 && split( 0, "Door", 85 ) && split( 1, "Opened", 115 ) &&
			                     split( 2, "Portal", 200 ) && split( 3, "Button", 210 ) && split( 4, "Refire", 211 ) &&
			                     split( 5, "Late", 235 ) && split( 6, "Unnamed", 250 ) &&
			                     boards::unjudged_names( set, judged ) == "Script, Cube, After" &&
			                     judged.back( ) == boards::judgement_t::skipped;

			// in coop the partner may touch the trigger first: only the button
			// is judged; a set that starts on a rule nothing judges gives none.
			boards::judge_rules( &map, set, true, judged );
			const bool coop = judged[ 1 ] == boards::judgement_t::unjudged &&
			                  judged[ 3 ] == boards::judgement_t::judged && judged[ 5 ] == boards::judgement_t::judged;
			triggers::trigger_set_t scripted;
			const bool              script_start = rules_set(
                R"({ "name": "Start", "kind": "entity", "target_name": "@glados", "input": "RunScriptCode", "action": "start" },
			    { "name": "Button", "kind": "entity", "target_name": "button_relay", "input": "Trigger" })",
                scripted );
			boards::judge_rules( &map, scripted, false, judged );
			const bool unstarted = script_start && !boards::judged_enough( scripted, judged );

			// without the map file, only positions judge.
			boards::judge_rules( nullptr, set, false, judged );
			const bool no_map = judged[ 1 ] == boards::judgement_t::unjudged &&
			                    judged[ 5 ] == boards::judgement_t::judged;

			const bool ok = parsed && read && judging && coop && unstarted && no_map;
			if( !ok )
				std::printf( "    demo rules: parsed %d read %d judging %d (%u splits, unjudged %s) coop %d unstarted "
				             "%d no map %d\n",
				             parsed, read, judging, static_cast< unsigned >( count ),
				             boards::unjudged_names( set, judged ).c_str( ), coop, unstarted, no_map );

			return ok;
		}

		// the shipped sets against the game's maps and a SAR WR demo
		// (P2SR_TEST_GAME, the game's folder, and P2SR_TEST_DEMOS with
		// board_166711.dem, Portal Gun's WR); skipped without them.
		bool test_demo_rules_shipped( ) {
			namespace fs            = std::filesystem;
			const std::string game  = os::environment_variable( "P2SR_TEST_GAME" );
			const std::string demos = os::environment_variable( "P2SR_TEST_DEMOS" );

			if( game.empty( ) ) {
				std::printf( "    shipped sets' entity rules: skipped (no P2SR_TEST_GAME)\n" );
				return true;
			}

			std::size_t     sets{ };
			std::size_t     full{ };
			std::size_t     replayable{ };
			std::size_t     enough{ };
			std::error_code error;

			for( const auto& entry :
			     fs::directory_iterator( fs::u8path( fixture_path( "../src/features/triggers/base" ) ), error ) ) {
				const std::string       text = read_text( entry.path( ).u8string( ) );
				triggers::trigger_set_t set;
				std::string             problem;

				if( !ends_with( entry.path( ).filename( ).u8string( ), ".triggers.json" ) ||
				    !triggers::read_set( text.data( ), text.size( ), set, problem ) || set.m_maps.empty( ) )
					continue;

				++sets;
				replayable += triggers::replayable( set ) ? 1u : 0u;
				demos::map_io_t map;
				const bool      read = demos::read_map_io( demos::map_file( game, set.m_maps[ 0 ].c_str( ) ), map );
				std::vector< boards::judgement_t > judged;
				boards::judge_rules( read ? &map : nullptr, set, starts_with( set.m_maps[ 0 ], "mp_" ), judged );
				const std::string unjudged = boards::unjudged_names( set, judged );
				full += unjudged.empty( ) ? 1u : 0u;
				enough += boards::judged_enough( set, judged ) ? 1u : 0u;

				if( !unjudged.empty( ) )
					std::printf( "    %s (%s): can't judge %s\n", set.m_maps[ 0 ].c_str( ),
					             read ? "map read" : "no map", unjudged.c_str( ) );
			}

			std::printf( "    shipped sets: %u, full splits from positions alone %u, with entity data %u; the judged "
			             "splits of %u\n",
			             static_cast< unsigned >( sets ), static_cast< unsigned >( replayable ),
			             static_cast< unsigned >( full ), static_cast< unsigned >( enough ) );

			// Portal Gun's WR (22.43): its board segments say Door Trigger
			// 5.10, Drop Trigger 9.66, Orange Portal Trigger 20.20 and End
			// Door Trigger 21.33.
			const std::string demo = demos + "/board_166711.dem";
			if( demos.empty( ) || !fs::exists( fs::u8path( demo ), error ) )
				return sets > 0 && full > replayable;

			const TempFolder  folder{ "demo_rules" };
			const std::string user_data = folder.path( );
			const std::string path      = triggers::user_path( user_data.c_str( ), "sp_a1_intro3" );
			fs::create_directories( fs::u8path( path ).parent_path( ), error );
			std::vector< timer::path_point_t > run_path;
			split_t                            splits[ 8 ]{ };
			std::size_t                        count{ };
			std::string                        unjudged;
			const bool                         replayed =
			    write_file( path,
			                read_text( fixture_path( "../src/features/triggers/base/sp_a1_intro3.triggers.json" ) ) ) &&
			    boards::replay_demo( demo.c_str( ), user_data.c_str( ), "sp_a1_intro3", 1346, splits, 8, count,
			                         run_path, nullptr, game.c_str( ), &unjudged ) == boards::run_status_t::ready;
			const std::int32_t board[]{ 306, 580,  838,
			                            898, 1212, 1280 };  // Portal Entry 13.96 and Passthrough 14.96 too
			bool               close = replayed && count == 6;

			for( std::size_t index = 0; index < count; ++index ) {
				std::printf( "    %s %d (board %d)\n", splits[ index ].m_name, splits[ index ].m_ticks,
				             index < 6 ? board[ index ] : 0 );
				close = close && index < 6 && std::abs( splits[ index ].m_ticks - board[ index ] ) <= 2;
			}

			if( !close )
				std::printf( "    Portal Gun WR: %u splits, can't judge %s\n", static_cast< unsigned >( count ),
				             unjudged.c_str( ) );

			return sets > 0 && full > replayable && close;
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
		    { "boards watch", test_boards_watch },
		    { "boards coop players", test_boards_coop_players },
		    { "boards watch friend", test_boards_watch_friend },
		    { "boards watch own pb", test_boards_watch_own },
		    { "boards run cache", test_run_cache },
		    { "boards compare against a run", test_boards_compare },
		    { "boards coop demo splits on the run's clock", test_coop_demo_splits },
		    { "boards compare feeds the timer", test_boards_compare_timer },
		    { "boards compare a coop run per player", test_boards_compare_coop },
		    { "boards match the boards' segments", test_match_segments },
		    { "boards match a coop run's segments", test_match_coop_segments },
		    { "boards import the finish segment", test_import_finish },
		    { "boards compare with the boards' splits", test_boards_compare_segments },
		    { "boards view run", test_boards_view_run },
		    { "boards own run", test_boards_own_run },
		    { "boards own zones replay the run's demo", test_boards_own_zones },
		    { "boards demo watch", test_demo_watch },
		    { "boards demo watch opens above the menu", test_demo_watch_above_menu },
		    { "boards demo watch list", test_demo_watch_list },
		    { "boards demo watch jump", test_demo_watch_jump },
		    { "boards playback list rows", test_playback_list_rows },
		    { "boards playback controls", test_playback_controls },
		    { "boards playback full at its end", test_playback_full_at_end },
		    { "boards playback aligned jumps", test_playback_aligned_jumps },
		    { "boards playback leave question", test_playback_leave },
		    { "boards cm board tab", test_cm_board_tab },
		    { "boards cm board coop players", test_cm_board_coop_players },
		    { "boards first answers and hold", test_boards_hold },
		    { "cm browser waits for its times", test_cm_waits },
		    { "boards import on the first start", test_boards_import },
		    { "boards import: a local better time wins", test_boards_import_local_wins },
		    { "boards import fails closed", test_boards_import_failed },
		    { "boards import summary", test_import_summary },
		    { "boards demo rules judged", test_demo_rules },
		    { "boards demo rules portal detector and movie", test_demo_rules_portal_and_movie },
		    { "boards demo rules: shipped sets and a WR", test_demo_rules_shipped },
		};
	}

	// boards tests go here, in this file only.
	test_table_t boards_tests( ) noexcept {
		return make_table( tests );
	}
}
