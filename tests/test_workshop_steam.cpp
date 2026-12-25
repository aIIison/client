#include "tests.h"

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "screen_input.h"
#include "test_support.h"
#include "text.h"
#include "ui.h"
#include "workshop/steam_lists.h"
#include "workshop/workshop_screen.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// what the Workshop page asks of Steam, and what it makes of the answers, over a stand-in for Steam's library.
namespace p2sr::tests {
	namespace {
		using namespace workshop;

		// Steam's library, as far as the page uses it. it writes down each question, and answers when told to.
		struct fake_steam_t {
			bool m_logged_on{ true };
			bool m_takes_calls{ true };

			std::string                                                    m_log;
			std::vector< sdk::SteamUGCDetails_t >                          m_items;
			std::vector< std::uint64_t >                                   m_subscribed;
			std::vector< std::pair< sdk::CCallbackBase*, std::uint64_t > > m_waiting;
			std::string                                                    m_author;  // empty: not known yet

			std::uint64_t m_queries{ };
			int           m_open_queries{ };
			std::uint64_t m_calls{ };

			bool note( const std::string& what ) {
				m_log += what + ";";

				return true;
			}

			std::uint64_t call( const std::string& what ) {
				note( what );

				return m_takes_calls ? ++m_calls : 0;
			}

			std::uint64_t query( const std::string& what ) {
				note( what );
				++m_open_queries;

				return ++m_queries;
			}

			// like Steam's own, it takes the entry off once its Run is over.
			template < typename answer_t >
			bool answer( answer_t answer, bool broken = false ) {
				for( std::size_t index = 0; index < m_waiting.size( ); ++index ) {
					const auto [ callback, call ] = m_waiting[ index ];

					if( callback->m_iCallback != answer_t::k_iCallback )
						continue;

					callback->Run( &answer, broken, call );
					forget( callback, call );
					return true;
				}

				return false;
			}

			void forget( sdk::CCallbackBase* callback, std::uint64_t call ) {
				m_waiting.erase( std::remove( m_waiting.begin( ), m_waiting.end( ), std::make_pair( callback, call ) ),
				                 m_waiting.end( ) );
			}

			// a page of the items there are, of total ones.
			bool answer_list( std::uint32_t total, std::int32_t result = sdk::result_ok ) {
				sdk::SteamUGCQueryCompleted_t list{ };
				list.m_eResult                = result;
				list.m_unNumResultsReturned   = static_cast< std::uint32_t >( m_items.size( ) );
				list.m_unTotalMatchingResults = total;

				return answer( list );
			}

			// what was asked since the last look.
			std::string log( ) {
				return std::exchange( m_log, { } );
			}
		};

		fake_steam_t g_steam;

		// -- Steam's functions --

		// an interface only has to be there.
		template < typename interface_t >
		interface_t* fake_interface( ) {
			static int place;

			return reinterpret_cast< interface_t* >( &place );
		}

		std::uint64_t query_player( sdk::ISteamUGC*, std::uint32_t account, std::int32_t list, std::int32_t,
		                            std::int32_t, std::uint32_t, std::uint32_t app, std::uint32_t page ) {
			return g_steam.query( "player " + std::to_string( account ) + " list " + std::to_string( list ) + " app " +
			                      std::to_string( app ) + " page " + std::to_string( page ) );
		}

		std::uint64_t query_all( sdk::ISteamUGC*, std::int32_t order, std::int32_t, std::uint32_t, std::uint32_t app,
		                         std::uint32_t page ) {
			return g_steam.query( "all by " + std::to_string( order ) + " app " + std::to_string( app ) + " page " +
			                      std::to_string( page ) );
		}

		std::uint64_t query_items( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t count ) {
			std::string what = "items";

			for( std::uint32_t index = 0; index < count; ++index )
				what += " " + std::to_string( items[ index ] );

			return g_steam.query( what );
		}

		bool read_item( sdk::ISteamUGC*, std::uint64_t, std::uint32_t index, sdk::SteamUGCDetails_t* details ) {
			if( index >= g_steam.m_items.size( ) )
				return false;

			*details = g_steam.m_items[ index ];

			return true;
		}

		std::uint32_t read_subscribed( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t most ) {
			std::copy_n( g_steam.m_subscribed.begin( ), most, items );

			return most;
		}

		steam_functions_t fake_functions( ) {
			steam_functions_t steam;

			// the interfaces, the player and the authors.
			steam.m_ugc       = &fake_interface< sdk::ISteamUGC >;
			steam.m_user      = &fake_interface< sdk::ISteamUser >;
			steam.m_friends   = &fake_interface< sdk::ISteamFriends >;
			steam.m_logged_on = []( sdk::ISteamUser* ) { return g_steam.m_logged_on; };
			steam.m_steam_id  = []( sdk::ISteamUser* ) -> std::uint64_t { return 0x0110000100000007; };
			steam.m_name      = []( sdk::ISteamFriends*, std::uint64_t ) { return g_steam.m_author.c_str( ); };
			steam.m_ask_name  = []( sdk::ISteamFriends*, std::uint64_t author, bool ) { return g_steam.note( "name " + std::to_string( author ) ); };

			// the lists.
			steam.m_query_player = &query_player;
			steam.m_query_all    = &query_all;
			steam.m_query_items  = &query_items;
			steam.m_read         = &read_item;
			steam.m_require_tag  = []( sdk::ISteamUGC*, std::uint64_t, const char* tag ) { return g_steam.note( std::string( "with " ) + tag ); };
			steam.m_exclude_tag  = []( sdk::ISteamUGC*, std::uint64_t, const char* tag ) { return g_steam.note( std::string( "without " ) + tag ); };
			steam.m_search       = []( sdk::ISteamUGC*, std::uint64_t, const char* text ) { return g_steam.note( std::string( "text " ) + text ); };
			steam.m_trend_days   = []( sdk::ISteamUGC*, std::uint64_t, std::uint32_t days ) { return g_steam.note( "days " + std::to_string( days ) ); };
			steam.m_send         = []( sdk::ISteamUGC*, std::uint64_t ) { return g_steam.call( "send" ); };
			steam.m_read_picture = []( sdk::ISteamUGC*, std::uint64_t, std::uint32_t, char*, std::uint32_t ) {
				return false;
			};
			steam.m_release = []( sdk::ISteamUGC*, std::uint64_t ) { return --g_steam.m_open_queries >= 0; };

			// the player's own account.
			steam.m_subscribed_count = []( sdk::ISteamUGC* ) {
				return static_cast< std::uint32_t >( g_steam.m_subscribed.size( ) );
			};
			steam.m_subscribed = &read_subscribed;
			steam.m_subscribe  = []( sdk::ISteamUGC*, std::uint64_t item ) {
                return g_steam.call( "subscribe " + std::to_string( item ) );
			};
			steam.m_unsubscribe = []( sdk::ISteamUGC*, std::uint64_t item ) {
				return g_steam.call( "unsubscribe " + std::to_string( item ) );
			};
			steam.m_vote = []( sdk::ISteamUGC*, std::uint64_t item, bool up ) {
				return g_steam.call( ( up ? "up " : "down " ) + std::to_string( item ) );
			};
			steam.m_read_vote = []( sdk::ISteamUGC*, std::uint64_t item ) {
				return g_steam.call( "own vote " + std::to_string( item ) );
			};

			// how the answers come.
			steam.m_wait = []( sdk::CCallbackBase* callback, std::uint64_t call ) {
				g_steam.m_waiting.emplace_back( callback, call );
			};
			steam.m_forget = []( sdk::CCallbackBase* callback, std::uint64_t call ) { g_steam.forget( callback, call ); };

			return steam;
		}

		// -- the page over it --

		// a map for one player: its page's number, and its file's after it.
		sdk::SteamUGCDetails_t make_item( std::uint64_t item ) {
			sdk::SteamUGCDetails_t details{ };
			details.m_nPublishedFileId = item;
			details.m_eResult          = sdk::result_ok;
			details.m_nConsumerAppID   = sdk::portal2_app;
			details.m_hFile            = item + 1000;
			details.m_ulSteamIDOwner   = 5;
			details.m_nFileSize        = 1024;
			copy_text( details.m_rgchTitle, "Map " + std::to_string( item ) );
			copy_text( details.m_rgchTags, "Singleplayer,Puzzle" );

			return details;
		}

		struct rig_t {
			Ui             m_ui;
			Events         m_events;
			game_state_t   m_state{ };
			LocalMaps      m_here;
			SteamLists     m_lists;
			WorkshopScreen m_screen;

			bool start( ) {
				g_steam          = { };
				g_steam.m_author = "Chell";
				g_steam.m_items  = { make_item( 1 ), make_item( 2 ), make_item( 3 ) };

				page_sources_t sources{ };
				sources.m_ui        = &m_ui;
				sources.m_events    = &m_events;
				sources.m_tick      = member_callback< &SteamLists::tick >;
				sources.m_stop      = member_callback< &SteamLists::stop >;
				sources.m_missing   = member_callback< &SteamLists::missing >;
				sources.m_ask       = member_callback< &SteamLists::ask >;
				sources.m_download  = []( void*, const map_t& ) { return false; };
				sources.m_subscribe = member_callback< &SteamLists::subscribe >;
				sources.m_vote      = member_callback< &SteamLists::vote >;
				sources.m_read_vote = member_callback< &SteamLists::read_vote >;
				sources.m_context   = &m_lists;

				return m_screen.install( sources ) && m_lists.install( m_screen, m_here, fake_functions( ) );
			}

			// opened, with the subscribed maps there and the first one's vote asked for.
			bool open( ) {
				if( !start( ) || !m_screen.open( ) || !g_steam.answer_list( 3 ) )
					return false;

				frame( 1.0f );
				g_steam.log( );

				return m_screen.map_count( ) == 3;
			}

			void frame( float seconds = 0.01f ) {
				m_events.dispatch( frame_event_t{ 0, seconds, &m_state } );
			}
		};

		// each list asks for the right thing, and every question is given back.
		bool test_questions( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t check;
			check( g_steam.log( ) == "player 7 list 6 app 620 page 1;send;" );

			rig.m_screen.show_list( list_t::popular );
			check( g_steam.log( ) == "all by 3 app 620 page 1;with Singleplayer;without Cooperative;days 7;send;" );
			check( g_steam.m_open_queries == 1 && g_steam.m_waiting.size( ) == 1 );

			rig.m_screen.show_list( list_t::newest );
			check( g_steam.log( ) == "all by 1 app 620 page 1;with Singleplayer;without Cooperative;send;" );

			rig.m_screen.search( "relay" );
			rig.frame( 1.0f );
			check( g_steam.log( ) == "all by 11 app 620 page 1;with Singleplayer;without Cooperative;text relay;send;" );

			// closed, nothing is open or waited for.
			rig.m_screen.close( );
			check( g_steam.m_open_queries == 0 && g_steam.m_waiting.empty( ) );

			return check.m_passed;
		}

		// only maps for one player that can be downloaded, with the player's subscriptions marked.
		bool test_items( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			sdk::SteamUGCDetails_t coop = make_item( 4 );
			copy_text( coop.m_rgchTags, "Cooperative" );
			sdk::SteamUGCDetails_t banned     = make_item( 5 );
			banned.m_bBanned                  = true;
			sdk::SteamUGCDetails_t collection = make_item( 6 );
			collection.m_eFileType            = 2;
			sdk::SteamUGCDetails_t no_file    = make_item( 7 );
			no_file.m_hFile                   = sdk::no_ugc_handle;
			sdk::SteamUGCDetails_t other_game = make_item( 8 );
			other_game.m_nConsumerAppID       = 440;
			sdk::SteamUGCDetails_t deleted    = make_item( 9 );
			deleted.m_eResult                 = 9;

			g_steam.m_items      = { coop, banned, make_item( 1 ), collection, no_file, other_game, deleted, make_item( 2 ) };
			g_steam.m_subscribed = { 2 };
			rig.m_screen.open( );
			g_steam.answer_list( 8 );
			rig.frame( );

			const WorkshopScreen& screen = rig.m_screen;

			return screen.map_count( ) == 2 && screen.map( 0 )->m_item == 1 && screen.map( 0 )->m_id == 1001 &&
			       !screen.map( 0 )->m_subscribed && screen.map( 1 )->m_subscribed &&
			       text_is( screen.row( 0 ).m_author, "Chell" ) && g_steam.m_open_queries == 0;
		}

		// the next page is asked for near the end, and not over and over when it fails.
		bool test_pages( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t check;
			g_steam.answer_list( 120 );
			rig.frame( );
			check( g_steam.log( ).find( "page 2" ) != std::string::npos );

			// it fails, and isn't asked for again until the player moves on.
			g_steam.answer_list( 0, 2 );
			rig.frame( );
			rig.frame( );
			check( g_steam.log( ).find( "page" ) == std::string::npos && rig.m_screen.map_count( ) == 3 );
			rig.m_screen.key( ui_key::end );
			rig.frame( );
			check( g_steam.log( ).find( "page 2" ) != std::string::npos );

			return check.m_passed;
		}

		// Steam that is away, silent or refuses: the page says so, and Retry asks again.
		bool test_failures( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			screen.open( );
			rig.frame( SteamLists::answer_seconds );
			check( text_is( screen.note( ), "Steam didn't answer." ) && g_steam.m_waiting.empty( ) );

			screen.key( ui_key::r );
			g_steam.answer_list( 0, 15 );
			rig.frame( );
			check( text_is( screen.note( ), "Steam didn't give the list (error 15)." ) );

			screen.key( ui_key::r );
			g_steam.answer_list( 0, 84 );
			rig.frame( );
			check( text_is( screen.note( ), "Steam got too many questions. Try again in a minute." ) );

			// a call that broke.
			screen.key( ui_key::r );
			g_steam.answer( sdk::SteamUGCQueryCompleted_t{ }, true );
			rig.frame( );
			check( text_is( screen.note( ), "Steam can't be reached." ) && g_steam.m_open_queries == 0 );

			// not logged on: nothing is asked.
			screen.close( );
			g_steam.log( );
			g_steam.m_logged_on = false;
			screen.open( );
			screen.show_list( list_t::popular );
			check( g_steam.log( ).empty( ) && text_is( screen.note( ), "Steam can't be reached." ) );

			// a library without one of the functions.
			steam_functions_t old_library = fake_functions( );
			old_library.m_trend_days      = nullptr;
			check( !rig.m_lists.install( screen, rig.m_here, old_library ) && rig.m_lists.missing( ) );

			return check.m_passed;
		}

		// opening, moving, searching and waiting send no vote and no subscription. a press sends one, one at a time, and
		// shows once Steam did it.
		bool test_presses( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			for( int frame = 0; frame < 1000; ++frame ) {
				screen.key( frame % 2 == 0 ? ui_key::down : ui_key::up );
				screen.search( frame % 3 == 0 ? "map" : "" );
				rig.frame( );
			}

			check( g_steam.log( ).find_first_not_of( "own vote 123;" ) == std::string::npos );
			screen.key( ui_key::home );

			// subscribing.
			screen.key( ui_key::s );
			screen.key( ui_key::s );
			check( g_steam.log( ) == "subscribe 1;" && !screen.card( ).m_subscribed );
			g_steam.answer( sdk::RemoteStorageSubscribePublishedFileResult_t{ sdk::result_ok, 1 } );
			check( screen.card( ).m_subscribed );

			// refused, it stays as it was.
			screen.key( ui_key::s );
			check( g_steam.log( ) == "unsubscribe 1;" );
			g_steam.answer( sdk::RemoteStorageUnsubscribePublishedFileResult_t{ 2, 1 } );
			check( screen.card( ).m_subscribed );

			// voting.
			screen.key( ui_key::t, true );
			check( g_steam.log( ) == "down 1;" && screen.card( ).m_vote == 0 );
			g_steam.answer( sdk::SetUserItemVoteResult_t{ 1, sdk::result_ok, false } );
			check( screen.card( ).m_vote == static_cast< std::int32_t >( vote_t::down ) );

			// one that is never answered doesn't block the next.
			screen.key( ui_key::t );
			rig.frame( SteamLists::answer_seconds );
			g_steam.log( );
			screen.key( ui_key::t );
			check( g_steam.log( ) == "up 1;" );

			return check.m_passed;
		}

		// the vote the player gave before shows, and no vote at all is no fault.
		bool test_own_vote( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t check;
			g_steam.answer( sdk::GetUserItemVoteResult_t{ 1, sdk::result_ok, true, false, false } );
			check( rig.m_screen.card( ).m_vote == static_cast< std::int32_t >( vote_t::up ) );

			rig.m_screen.key( ui_key::down );
			check( rig.m_screen.card( ).m_vote == 0 );
			rig.frame( 1.0f );
			check( g_steam.log( ) == "own vote 2;" );
			g_steam.answer( sdk::GetUserItemVoteResult_t{ 2, 9, false, false, false } );
			check( rig.m_screen.card( ).m_vote == 0 );

			return check.m_passed;
		}

		// a name Steam doesn't have yet is asked for once for each author, and shows when it comes.
		bool test_author_names( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t check;
			g_steam.m_author = "[unknown]";
			rig.m_screen.open( );
			g_steam.log( );
			g_steam.answer_list( 3 );
			rig.frame( );
			check( g_steam.log( ) == "name 5;" && text_is( rig.m_screen.row( 0 ).m_author, "" ) );

			g_steam.m_author = "Rattmann";
			rig.frame( SteamLists::name_seconds );
			check( text_is( rig.m_screen.row( 2 ).m_author, "Rattmann" ) );

			return check.m_passed;
		}

		// the maps on this PC get their names in one question. one that fails isn't asked again until the page is opened
		// again, and a map Steam has nothing of isn't at all.
		bool test_local_names( ) {
			const TempFolder folder{ "workshop_names" };

			for( const char* number : { "1001", "1002", "2003" } ) {
				const auto path = std::filesystem::u8path( folder.path( ) ) / "maps/workshop" / number;
				std::filesystem::create_directories( path );
				std::ofstream{ path / "map.bsp", std::ios::binary } << map_text( "{\n\"classname\" \"info_player_start\"\n}\n" );
				std::ofstream{ path / ( std::string( "thumb" ) + ( number + 3 ) + ".jpg" ) } << "picture";
			}

			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			rig.m_here.install( rig.m_screen, folder.path( ), folder.file( "data" ) );
			rig.m_here.refresh( );

			for( int tries = 0; tries < 5000 && rig.m_here.revision( ) == 0; ++tries ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				rig.m_here.tick( );
			}

			// the list names the first two; the third is asked for by itself.
			checks_t check;
			g_steam.m_items = { make_item( 1 ), make_item( 2 ) };
			g_steam.answer_list( 3 );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ).find( "items 3;send;" ) != std::string::npos && rig.m_here.maps( )[ 0 ].m_name == "Map 1" );

			// a failure is left alone until the page is opened again.
			g_steam.answer_list( 0, 16 );
			rig.m_lists.tick( 0.0f );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ).empty( ) && g_steam.m_open_queries == 0 );
			rig.m_lists.stop( );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ) == "items 3;send;" );

			// Steam names it, by its newer file too.
			g_steam.m_items = { make_item( 3 ) };
			g_steam.answer_list( 1 );
			rig.m_lists.tick( 0.0f );
			check( rig.m_here.maps( )[ 2 ].m_name == "Map 3" && rig.m_here.maps( )[ 2 ].m_author == "Chell" );
			rig.m_here.tick( );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ).empty( ) && g_steam.m_open_queries == 0 );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop steam local names", test_local_names },
		    { "workshop steam questions", test_questions },
		    { "workshop steam items", test_items },
		    { "workshop steam pages", test_pages },
		    { "workshop steam failures", test_failures },
		    { "workshop steam presses", test_presses },
		    { "workshop steam own vote", test_own_vote },
		    { "workshop steam author names", test_author_names },
		};
	}

	test_table_t workshop_steam_tests( ) noexcept {
		return make_table( tests );
	}
}
