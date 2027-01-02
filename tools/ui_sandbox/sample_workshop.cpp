#include "sample_workshop.h"

#include "../../tests/fake_steam.h"
#include "../../tests/private_member.h"
#include "bridge/engine_bridge.h"
#include "callback.h"
#include "clock.h"
#include "components.h"
#include "files.h"
#include "json.h"
#include "render/ui_image.h"
#include "sandbox_common.h"
#include "store.h"
#include "text.h"
#include "workshop/map_details.h"
#include "workshop/map_index.h"
#include "workshop/stranger_text.h"
#include "workshop/workshop_run.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// only a start gives the client its folder.
		std::string Client::* g_user_data{ };
	}

	template struct private_member_t< g_user_data, &Client::m_user_data >;
}

namespace p2sr::sandbox {
	namespace {
		using workshop::list_t;
		using workshop::map_t;
		using workshop::players_t;

		namespace fs = std::filesystem;

		constexpr std::size_t map_count{ 4000 };

		// how many of them may be on this PC: every third one is.
		constexpr std::size_t here_count{ 150 };

		// Steam's answers take a moment. a marked map's come after check_jumps.py had its last look: the comments' motion,
		// still running then, would count as left behind.
		constexpr int list_frames{ 1 };
		constexpr int details_frames{ 24 };
		constexpr int download_frames{ 1800 };

		constexpr std::uint64_t first_number{ 3100000000 };
		constexpr std::uint64_t number_step{ 7 };

		constexpr const char* first_address = "https://images.steamusercontent.com/ugc/";

		// the first maps' names: ordinary ones, and what a stranger may write.
		constexpr const char* names[]{
		    "Laser Relay Yard",
		    "Funnel Vision",
		    "Three Cubes, One Button",
		    "<b>Bold</b> &amp; {{ name }} <img src=\"x.tga\"/>",
		    "A chamber whose name goes on and on, past the column and past the card, because nobody told it to stop",
		    "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
		    "\xD0\x9B\xD0\xB0\xD0\xB7\xD0\xB5\xD1\x80\xD0\xBD\xD1\x8B\xD0\xB9 \xD0\xBC\xD0\xBE\xD1\x81\xD1\x82",
		    "\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBF\xE3\x83\xAB\xE3\x81\xAE\xE9\x83\xA8\xE5\xB1\x8B",
		    "two\nlines\tand a tab",
		    "",
		    "\xE2\x80\xAEturned around",
		};

		constexpr const char* first_words[]{ "Quiet", "Broken", "Hidden", "Upper", "Frozen", "Second", "Narrow" };
		constexpr const char* last_words[]{ "Bridge", "Turbine", "Relay", "Shaft", "Garden", "Loop", "Catapult", "Vault" };
		constexpr const char* authors[]{ "Chell", "Wheatley", "Rattmann", "Caroline", "<i>Cave</i> Johnson" };

		map_t make_map( std::size_t index ) {
			map_t map;
			map.m_id   = first_number + index * number_step;
			map.m_item = map.m_id;
			map.m_size = static_cast< std::int64_t >( 2 + index * 13 % 90 ) * 1024 * 1024;

			// past the first names, two words and a number.
			if( index < std::size( names ) )
				map.m_name = names[ index ];
			else {
				map.m_name = std::string( first_words[ index % std::size( first_words ) ] ) + " " +
				             last_words[ index % std::size( last_words ) ] + " " + std::to_string( index );
			}

			// players are numbers, from 1 on.
			map.m_author_id = index % std::size( authors ) + 1;

			// every ninth has no picture, and one more isn't on Steam's servers.
			if( index % 9 != 8 )
				map.m_picture = first_address + std::to_string( map.m_id ) + "/";

			if( index == 5 )
				map.m_picture = "https://example.com/picture.jpg";

			if( index % 3 == 0 && index < here_count )
				map.m_file = "workshop/" + std::to_string( map.m_id ) + "/map";

			map.m_subscribed = index % 4 == 0;
			map.m_coop       = index % 5 == 1 || index % 12 == 0;

			return map;
		}

		// whether the client downloaded it: every other map on this PC, the first one among them.
		bool downloaded( const map_t& map ) {
			return map.m_id % 2 == 0;
		}

		std::size_t index_of( std::uint64_t item ) {
			return static_cast< std::size_t >( ( item - first_number ) / number_step );
		}

		// what strangers write about their maps, with Steam's tags, and without.
		constexpr const char* descriptions[]{
		    "[h1]Laser Relay Yard[/h1]\n"
		    "Two rooms, [b]four relays[/b] and one laser that has to be in all of them at once. Nothing here needs a "
		    "[i]ninja[/i] jump or a portal while you fall: if it feels like it does, there is another way.\n\n"
		    "[img]https://example.com/picture.png[/img]\n"
		    "[h2]What is in it[/h2]\n"
		    "[list]\n[*]Lasers, relays and a single reflection cube\n[*]A light bridge you can turn around\n"
		    "[*]About [u]15 to 25 minutes[/u] for a first run\n[/list]\n"
		    "[h2]Changes[/h2]\n"
		    "[quote]v1.3: the last door can't be skipped any more. Thanks to everyone who reported it![/quote]\n"
		    "v1.2: the cube comes back when it falls into the acid.\n"
		    "v1.1: brighter lights in the second room, because half of you didn't see the panel behind the glass.\n\n\n\n\n"
		    "The music is my own. More maps are in [url=https://example.com/maps]my collection[/url]. "
		    "Please rate it, and tell me [spoiler]how long the last room took you[/spoiler].",
		    "",
		    "A short one. Get the cube, then think again.",
		    "[b]Unclosed [i]tags [url=https://example.com and [brackets] that are none",
		    "\xD0\x9C\xD0\xBE\xD1\x81\xD1\x82. \xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBF\xE3\x83\xAB",
		};

		constexpr const char* comment_texts[]{
		    "Great map! The second relay took me ages.",
		    "Is there a way back to the first room once the bridge is gone? I had to load my last save.\n\n"
		    "Everything else worked fine.",
		    "[b]18:42[/b] on my first try, 3:10 on the third",
		    "nice",
		    "\xD0\x9E\xD1\x82\xD0\xBB\xD0\xB8\xD1\x87\xD0\xBD\xD0\xB0\xD1\x8F "
		    "\xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0",
		    "<b>{{ comment.text }}</b> &amp; https://example.com/averylongaddresswithoutanyspacesinitwhichhastobreaksomewhere"
		    "/averylongaddresswithoutanyspacesinitwhichhastobreaksomewhere",
		};

		// -- Steam's library --

		// a question, and the maps it is answered with.
		struct question_t {
			list_t        m_list{ };
			players_t     m_players{ };
			std::string   m_search;
			std::uint32_t m_page{ 1 };
			int           m_frames{ list_frames };  // until its answer comes

			std::vector< const map_t* > m_maps;
			std::uint32_t               m_total{ };
		};

		// all of Steam's maps, its open questions by their number, and the map the player pressed a button for.
		std::vector< map_t >                  g_maps;
		std::map< std::uint64_t, question_t > g_questions;
		std::uint64_t                         g_pressed{ };
		bool                                  g_voted_up{ };

		std::uint64_t open_question( list_t list, std::uint32_t page ) {
			const std::uint64_t number   = ++tests::g_steam.m_calls;
			g_questions[ number ].m_list = list;
			g_questions[ number ].m_page = page;

			return number;
		}

		std::uint64_t query_player( sdk::ISteamUGC*, std::uint32_t, std::int32_t, std::int32_t, std::int32_t, std::uint32_t,
		                            std::uint32_t, std::uint32_t page ) {
			return open_question( list_t::subscribed, page );
		}

		std::uint64_t query_all( sdk::ISteamUGC*, std::int32_t order, std::int32_t, std::uint32_t, std::uint32_t,
		                         std::uint32_t page ) {
			const bool newest = order == sdk::k_EUGCQuery_RankedByPublicationDate;
			return open_question( newest ? list_t::newest : list_t::popular, page );
		}

		// one map's details.
		std::uint64_t query_items( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t ) {
			const std::uint64_t number = open_question( list_t::on_this_pc, 1 );
			question_t&         asked  = g_questions[ number ];
			asked.m_frames             = details_frames;
			asked.m_maps.push_back( &g_maps[ index_of( items[ 0 ] ) ] );

			return number;
		}

		// a list for two players wants one tag; one for a single player wants another, and not that.
		bool require_tag( sdk::ISteamUGC*, std::uint64_t number, const char* tag ) {
			const bool two                  = std::strcmp( tag, "Cooperative" ) == 0;
			g_questions[ number ].m_players = two ? players_t::two : players_t::one;

			return true;
		}

		bool search( sdk::ISteamUGC*, std::uint64_t number, const char* text ) {
			g_questions[ number ].m_search = text;
			return true;
		}

		bool answers( const question_t& question, const map_t& map ) {
			const bool listed  = question.m_list != list_t::subscribed || map.m_subscribed;
			const bool players = question.m_players == players_t::any || map.m_coop == ( question.m_players == players_t::two );

			return listed && players && contains_without_case( map.m_name.c_str( ), question.m_search.c_str( ) );
		}

		// its page of the maps that answer it. the call has the question's number.
		std::uint64_t send( sdk::ISteamUGC*, std::uint64_t number ) {
			question_t& question = g_questions[ number ];
			if( !question.m_maps.empty( ) )
				return number;

			std::vector< const map_t* > found;
			for( const map_t& map : g_maps ) {
				if( answers( question, map ) )
					found.push_back( &map );
			}

			if( question.m_list == list_t::newest )
				std::reverse( found.begin( ), found.end( ) );

			constexpr std::size_t maps_a_page{ workshop::SteamLists::page_size };
			const std::size_t     first = std::min( found.size( ), ( question.m_page - 1 ) * maps_a_page );
			const std::size_t     end   = std::min( found.size( ), first + maps_a_page );

			question.m_total = static_cast< std::uint32_t >( found.size( ) );
			question.m_maps  = { found.begin( ) + static_cast< std::ptrdiff_t >( first ),
			                     found.begin( ) + static_cast< std::ptrdiff_t >( end ) };

			return number;
		}

		// the lists open with the first map; its description is the longest.
		bool read_item( sdk::ISteamUGC*, std::uint64_t number, std::uint32_t row, sdk::SteamUGCDetails_t* details ) {
			const question_t& question = g_questions[ number ];
			if( row >= question.m_maps.size( ) )
				return false;

			const map_t&       map      = *question.m_maps[ row ];
			const std::size_t  index    = index_of( map.m_item );
			const std::int64_t days_old = static_cast< std::int64_t >( index % 11 * index % 900 + 3 );

			*details                    = { };
			details->m_nPublishedFileId = map.m_item;
			details->m_hFile            = map.m_id;
			details->m_eResult          = sdk::k_EResultOK;
			details->m_nConsumerAppID   = sdk::portal2_app;
			details->m_ulSteamIDOwner   = map.m_author_id;
			details->m_nFileSize        = static_cast< std::int32_t >( map.m_size );
			details->m_rtimeUpdated     = static_cast< std::uint32_t >( unix_time( ) - days_old * 24 * 60 * 60 );
			details->m_unVotesUp        = static_cast< std::uint32_t >( 1204 + index * 37 % 9000 );
			details->m_unVotesDown      = static_cast< std::uint32_t >( 41 + index * 13 % 300 );

			copy_text( details->m_rgchTitle, map.m_name );
			copy_text( details->m_rgchTags, map.m_coop ? "Cooperative" : "Singleplayer" );
			copy_text( details->m_rgchDescription, descriptions[ index % std::size( descriptions ) ] );

			return true;
		}

		bool read_picture( sdk::ISteamUGC*, std::uint64_t number, std::uint32_t row, char* address, std::uint32_t size ) {
			copy_text( address, size, g_questions[ number ].m_maps[ row ]->m_picture );
			return true;
		}

		bool read_subscribers( sdk::ISteamUGC*, std::uint64_t number, std::uint32_t row, std::int32_t, std::uint64_t* value ) {
			*value = 18342 + index_of( g_questions[ number ].m_maps[ row ]->m_item ) * 911 % 90000;
			return true;
		}

		bool release( sdk::ISteamUGC*, std::uint64_t number ) {
			return g_questions.erase( number ) != 0;
		}

		const char* author_name( sdk::ISteamFriends*, std::uint64_t author ) {
			return authors[ ( author - 1 ) % std::size( authors ) ];
		}

		std::uint64_t press( std::uint64_t item ) {
			g_pressed = item;
			return ++tests::g_steam.m_calls;
		}

		std::uint64_t press_vote( sdk::ISteamUGC*, std::uint64_t item, bool up ) {
			g_voted_up = up;
			return press( item );
		}

		workshop::steam_functions_t sample_steam( ) {
			workshop::steam_functions_t steam = tests::fake_steam_functions( );

			// the lists and the details.
			steam.m_query_player = &query_player;
			steam.m_query_all    = &query_all;
			steam.m_query_items  = &query_items;
			steam.m_require_tag  = &require_tag;
			steam.m_search       = &search;
			steam.m_send         = &send;
			steam.m_read         = &read_item;
			steam.m_read_picture = &read_picture;
			steam.m_statistic    = &read_subscribers;
			steam.m_release      = &release;
			steam.m_name         = &author_name;

			// the player's own account. nobody knows an earlier vote.
			steam.m_subscribe   = []( sdk::ISteamUGC*, std::uint64_t item ) { return press( item ); };
			steam.m_unsubscribe = []( sdk::ISteamUGC*, std::uint64_t item ) { return press( item ); };
			steam.m_read_vote   = []( sdk::ISteamUGC*, std::uint64_t ) { return std::uint64_t{ }; };
			steam.m_vote        = &press_vote;

			return steam;
		}

		// the comments under a map, as Steam's web has them. every third map has none.
		os::http_response_t answer_comments( void*, const os::http_post_t& post ) {
			constexpr const char* item_key{ "gidfeature=" };
			const std::string     form{ static_cast< const char* >( post.m_body ), post.m_body_size };
			const char* const     item  = form.c_str( ) + form.find( item_key ) + std::strlen( item_key );
			const std::size_t     index = index_of( std::strtoull( item, nullptr, 10 ) );
			const bool            none  = index % 3 == 1;

			json::Writer writer;
			writer.begin_object( );
			writer.key( "response" );
			writer.begin_object( );
			writer.member( "total_count", std::int64_t{ none ? 0 : 287 } );
			writer.key( "comments" );
			writer.begin_array( );

			for( std::size_t row = 0; row < workshop::shown_comments && !none; ++row ) {
				writer.begin_object( );
				writer.member( "steamid", std::to_string( ( index + row ) % std::size( authors ) + 1 ) );
				writer.member( "timestamp", unix_time( ) - static_cast< std::int64_t >( row * row * row ) * 9 * 60 * 60 );
				writer.member( "text", comment_texts[ row % std::size( comment_texts ) ] );
				writer.end_object( );
			}

			writer.end_array( );
			writer.end_object( );
			writer.end_object( );
			post.m_request.m_sink( post.m_request.m_sink_context, writer.str( ).data( ), writer.str( ).size( ) );

			os::http_response_t response;
			response.m_status = os::http_status_t::ok;

			return response;
		}
	}

	SampleWorkshop::SampleWorkshop( Client& client, tests::FakeGame& game )
	    : m_client( client ), m_game( game ), m_here( client.get< workshop::LocalMaps >( ) ),
	      m_download( client.get< workshop::MapDownload >( ) ), m_lists( client.get< workshop::SteamLists >( ) ),
	      m_details( client.get< workshop::SteamDetails >( ) ), m_screen( client.get< workshop::WorkshopScreen >( ) ),
	      m_page( m_screen ) {
	}

	SampleWorkshop::~SampleWorkshop( ) {
		if( m_folder.empty( ) )
			return;

		// their workers use the folder and the painter.
		m_screen.remove( );
		m_client.components( ).remove( stage_t::start, stage_t::display );
		m_client.store( ).close( );

		std::error_code error;
		fs::remove_all( fs::u8path( m_folder ), error );
	}

	bool SampleWorkshop::start( const std::string& badge, const std::string& state ) {
		m_sample                   = state;
		tests::g_steam.m_logged_on = state != "offline";

		for( std::size_t index = 0; index < map_count && state != "empty"; ++index )
			g_maps.push_back( make_map( index ) );

		for( const map_t& map : g_maps ) {
			if( map.m_subscribed )
				tests::g_steam.m_subscribed.push_back( map.m_item );
		}

		make_folder( );
		record_pbs( );

		if( !install( ) )
			return false;

		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		// the maps on this PC come from a worker.
		m_here.refresh( );

		while( m_here.revision( ) == 0 ) {
			std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
			m_here.tick( );
		}

		if( !m_screen.open( ) )
			return false;

		show_state( );
		return true;
	}

	// the maps on this PC, and what the client knows of them.
	void SampleWorkshop::make_folder( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		const fs::path  path  = fs::temp_directory_path( error ) / ( "p2sr_ui_sandbox_workshop_" + std::to_string( stamp ) );
		m_folder              = path.u8string( );

		m_client.*tests::g_user_data = m_folder;
		fs::create_directories( path / "workshop", error );

		// what is known of a map isn't read from its file, so the files needn't be real maps.
		workshop::index_t index;

		for( const map_t& map : g_maps ) {
			workshop::index_entry_t& known = index[ map.m_id ];
			known.m_item                   = map.m_item;
			known.m_author_id              = map.m_author_id;
			known.m_name                   = workshop::clean_line( map.m_name, "" );
			known.m_author                 = workshop::clean_line( author_name( nullptr, map.m_author_id ), "" );
			known.m_picture                = map.m_picture;
			known.m_coop                   = map.m_coop;

			if( map.m_file.empty( ) )
				continue;

			const fs::path file = path / ( downloaded( map ) ? "workshop" : "portal2" ) / "maps" / ( map.m_file + ".bsp" );
			fs::create_directories( file.parent_path( ), error );
			write_file( file.u8string( ), "made up" );
		}

		write_file( m_folder + "/workshop/index.json", workshop::write_index( index ) );
	}

	// some of the maps on this PC were played. the store's worker has written them once it closed.
	void SampleWorkshop::record_pbs( ) {
		Store& store = m_client.store( );
		store.open( m_folder.c_str( ) );

		for( const map_t& map : g_maps ) {
			if( map.m_id % 5 != 0 || map.m_file.empty( ) )
				continue;

			attempt_t attempt{ };
			copy_text( attempt.m_map, map.m_file );
			copy_text( attempt.m_category, map.m_coop ? workshop::coop_category : workshop::category );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = static_cast< std::int32_t >( map.m_id % 7919 + 900 );
			attempt.m_started_at = unix_time( );
			store.record_attempt( attempt, nullptr, 0 );
		}

		store.close( );
		store.open( m_folder.c_str( ) );
	}

	bool SampleWorkshop::install( ) {
		const auto painter = member_callback< &SampleWorkshop::paint_picture >;
		m_screen.set_picture_transport( painter, this );
		m_download.set_picture_transport( painter, this );
		m_details.set_transport( &answer_comments, nullptr );
		m_client.game( ).search_paths( ).connect( m_files.files( ) );

		// the page needs the main menu, which is another sample's.
		m_screen.install( );

		for( Component* const component : std::initializer_list< Component* >{ &m_here, &m_download, &m_lists, &m_details } )
			m_client.components( ).install( *component );

		m_here.connect( m_folder + "/portal2", m_folder );
		m_details.connect( sample_steam( ) );

		return m_screen.installed( ) && m_lists.connect( sample_steam( ) ) &&
		       m_download.connect( tests::fake_download_functions( ) );
	}

	void SampleWorkshop::show_state( ) {
		if( m_sample == "download" || m_sample == "voted" || m_sample == "plain" )
			show_list( list_t::popular );

		if( m_sample == "delete" || m_sample == "delete-game" )
			show_list( list_t::on_this_pc );

		// the first map in Popular that isn't here yet.
		if( m_sample == "download" ) {
			m_screen.mark( 1 );
			m_screen.play( );
		}

		if( m_sample == "voted" ) {
			m_screen.mark( 2 );
			m_screen.vote( workshop::vote_t::down );
		}

		// neither a description nor comments.
		if( m_sample == "plain" )
			m_screen.mark( 1 );

		if( m_sample == "delete" || m_sample == "delete-game" ) {
			mark_first( m_sample == "delete" );
			m_screen.request_delete( );
		}
	}

	// with its maps there at once.
	void SampleWorkshop::show_list( list_t list ) {
		m_screen.show_list( list );
		answer_questions( );
		m_lists.tick( 0.0f );
	}

	std::string SampleWorkshop::play_first( list_t list ) {
		if( !start( "", "full" ) )
			return { };

		show_list( list );
		m_screen.mark( 0 );
		m_screen.play( );
		m_game.m_commands.clear( );

		const map_t* const map = m_page.map( 0 );
		return map ? map->m_file : std::string{ };
	}

	// the first map in the list that is the client's own, or the game's.
	void SampleWorkshop::mark_first( bool ours ) {
		for( std::int32_t row = 0; const map_t* const map = m_page.map( row ); ++row ) {
			if( m_here.ours( map->m_id ) == ours ) {
				m_screen.mark( row );
				return;
			}
		}
	}

	void SampleWorkshop::frame( ) {
		answer_questions( );
		answer_presses( );
		bring_map( );
		keep_folder_closed( );

		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_game.m_state } );
		show_commands( m_client, m_game );

		// nobody reads what Steam was asked.
		tests::g_steam.log( );
		tests::g_storage.m_log.clear( );
		tests::fake_files_t::log( );
	}

	// -- Steam's part --

	void SampleWorkshop::answer_questions( ) {
		const auto waiting = tests::g_steam.m_waiting;

		for( const auto& [ callback, call ] : waiting ) {
			const auto question = g_questions.find( call );
			if( question == g_questions.end( ) || --question->second.m_frames > 0 )
				continue;

			sdk::SteamUGCQueryCompleted_t list{ };
			list.m_eResult                = sdk::k_EResultOK;
			list.m_unNumResultsReturned   = static_cast< std::uint32_t >( question->second.m_maps.size( ) );
			list.m_unTotalMatchingResults = question->second.m_total;

			callback->Run( &list, false, call );
			tests::g_steam.forget( callback, call );
		}
	}

	// at most one of them waits.
	void SampleWorkshop::answer_presses( ) {
		tests::g_steam.answer( sdk::RemoteStorageSubscribePublishedFileResult_t{ sdk::k_EResultOK, g_pressed } );
		tests::g_steam.answer( sdk::RemoteStorageUnsubscribePublishedFileResult_t{ sdk::k_EResultOK, g_pressed } );
		tests::g_steam.answer( sdk::SetUserItemVoteResult_t{ g_pressed, sdk::k_EResultOK, g_voted_up } );
	}

	// a download takes half a minute at 60 fps. then Steam writes its file, which is a small one.
	void SampleWorkshop::bring_map( ) {
		constexpr std::int32_t size{ 5000 };

		tests::fake_storage_t& storage = tests::g_storage;
		if( !storage.m_waiting ) {
			storage.m_received = 0;
			return;
		}

		if( !storage.m_place.empty( ) ) {
			write_file( std::exchange( storage.m_place, { } ), tests::map_bytes( size ) );
			storage.answer( sdk::k_EResultOK );
			return;
		}

		storage.m_total = download_frames;
		if( ++storage.m_received >= download_frames )
			storage.answer( sdk::k_EResultOK, size, "map.bsp" );
	}

	// -- what it must not do here --

	// Delete, pressed twice, opens the folder of one of the game's maps. no window may open from here, so that folder is
	// away while the page asks.
	void SampleWorkshop::keep_folder_closed( ) {
		const bool away = m_page.confirming( ) && !m_page.card( ).m_ours;
		if( away == m_game_away )
			return;

		std::error_code error;
		const fs::path  folder = fs::u8path( m_folder + "/portal2" );
		const fs::path  aside  = fs::u8path( m_folder + "/aside" );
		fs::rename( away ? folder : aside, away ? aside : folder, error );
		m_game_away = away;
	}

	// on the workers of the pictures.
	os::http_response_t SampleWorkshop::paint_picture( const os::http_request_t& request ) {
		constexpr std::int32_t width{ sample_picture_width };
		constexpr std::int32_t height{ sample_picture_height };

		const auto  seed = std::strtoull( request.m_url + std::strlen( first_address ), nullptr, 10 );
		std::string pixels( static_cast< std::size_t >( width * height * 4 ), '\xFF' );
		std::size_t at{ };

		// a floor under a wall, both lighter to the right.
		for( std::int32_t y = 0; y < height && m_sample != "white"; ++y ) {
			for( std::int32_t x = 0; x < width; ++x, at += 4 ) {
				const std::int32_t light = ( y > height * 2 / 3 ? 30 : 70 ) + x * 60 / width;

				for( std::uint32_t channel = 0; channel < 3; ++channel )
					pixels[ at + channel ] = static_cast< char >( light + static_cast< std::int32_t >( ( seed >> channel ) % 8 * 10 ) );
			}
		}

		const std::string file = encode_png( reinterpret_cast< const std::uint8_t* >( pixels.data( ) ), width, height,
		                                     static_cast< std::size_t >( width ) * 4 );
		request.m_sink( request.m_sink_context, file.data( ), file.size( ) );

		os::http_response_t response;
		response.m_status = os::http_status_t::ok;

		return response;
	}
}
