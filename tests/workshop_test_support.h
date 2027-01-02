#pragma once

#include "bridge/engine_bridge.h"
#include "events.h"
#include "fake_game/fake_files.h"
#include "fake_game/fake_pause.h"
#include "fake_game/test_client.h"
#include "fake_steam.h"
#include "http.h"
#include "test_support.h"
#include "text.h"
#include "workshop/local_maps.h"
#include "workshop/steam_details.h"
#include "workshop_page.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>

// the Workshop over a made-up Steam, which its test files share.
namespace p2sr::tests {
	// a map with one entity.
	inline std::string make_bsp( const char* class_name ) {
		return map_text( std::string( "{\n\"classname\" \"" ) + class_name + "\"\n}\n" );
	}

	// a map for one player: its page's number, and its file's 1000 after it.
	inline sdk::SteamUGCDetails_t make_item( std::uint64_t item ) {
		sdk::SteamUGCDetails_t details{ };
		details.m_nPublishedFileId = item;
		details.m_eResult          = sdk::k_EResultOK;
		details.m_nConsumerAppID   = sdk::portal2_app;
		details.m_hFile            = item + 1000;
		details.m_ulSteamIDOwner   = 5;
		details.m_nFileSize        = 5000;
		copy_text( details.m_rgchTitle, "Map " + std::to_string( item ) );
		copy_text( details.m_rgchTags, "Singleplayer,Puzzle" );

		return details;
	}

	// two people wrote under every map.
	inline os::http_response_t answer_comments( void*, const os::http_post_t& post ) {
		const std::string answer = R"({"response":{"comments":[{"steamid":"8","timestamp":1,"text":"nice"},)"
		                           R"({"steamid":"9","timestamp":1,"text":"[b]good[/b]"}],"total_count":2}})";
		post.m_request.m_sink( post.m_request.m_sink_context, answer.data( ), answer.size( ) );

		os::http_response_t response;
		response.m_status = os::http_status_t::ok;

		return response;
	}

	// a server that has no picture.
	inline os::http_response_t answer_no_picture( void*, const os::http_request_t& ) {
		return { };
	}

	// whether it comes to be so, within ten seconds.
	template < typename condition_t >
	bool waits_until( condition_t condition ) {
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );

		while( std::chrono::steady_clock::now( ) < deadline ) {
			if( condition( ) )
				return true;

			std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
		}

		return false;
	}

	// the Workshop page in a client of its own, with a game folder and the client's own, both with the maps a test puts
	// there first.
	struct workshop_page_rig_t {
		TempFolder   m_folder{ "workshop" };
		fake_files_t m_files;
		TestClient   m_client;
		FakePause    m_pause{ m_client.client( ) };

		// what the page goes with.
		workshop::LocalMaps&    m_here{ m_client.get< workshop::LocalMaps >( ) };
		workshop::MapDownload&  m_download{ m_client.get< workshop::MapDownload >( ) };
		workshop::SteamLists&   m_lists{ m_client.get< workshop::SteamLists >( ) };
		workshop::SteamDetails& m_details{ m_client.get< workshop::SteamDetails >( ) };
		WorkshopScreen&         m_screen{ m_client.get< WorkshopScreen >( ) };
		WorkshopPage            m_page{ m_screen };
		game_state_t&           m_state{ m_client.game( ).m_state };

		// the two folders with maps.
		static constexpr const char* game{ "portal2" };
		static constexpr const char* own{ "data/workshop" };

		~workshop_page_rig_t( ) {
			m_screen.remove( );
		}

		workshop_page_rig_t( ) {
			g_steam          = { };
			g_steam.m_author = "Chell";
			g_storage        = { };

			m_client.set_user_data( m_folder.file( "data" ).c_str( ) );
			m_client.client( ).game( ).search_paths( ).connect( m_files.files( ) );
		}

		// -- the maps on this PC --

		std::string map_folder( const char* folder, const char* number ) const {
			return m_folder.file( folder ) + "/maps/workshop/" + number;
		}

		void add_file( const char* folder, const char* number, const char* file, const std::string& text ) const {
			put_file( map_folder( folder, number ) + "/" + file, text );
		}

		// one of the client's own, for one player: its name, and the file's after it.
		void add_own( const char* number, const char* name ) const {
			add_file( own, number, ( std::string{ name } + ".bsp" ).c_str( ), make_bsp( "info_player_start" ) );
		}

		// the revision of what is known about them by now: the worker and Steam may have told something.
		std::uint32_t revision_now( ) {
			m_here.tick( );
			return m_here.revision( );
		}

		// reads the folders again, and waits for what is in them.
		bool read_folders( ) {
			const std::uint32_t before = revision_now( );
			m_here.refresh( );

			return waits_until( [ & ] { return revision_now( ) != before; } );
		}

		// whether the map is on this PC by now.
		bool here_now( std::uint64_t number ) {
			m_here.tick( );
			return !m_here.file( number ).empty( );
		}

		// -- the page --

		// its parts are in, and nothing is read yet. Steam's web and its picture servers are made up too.
		bool connect( ) {
			m_screen.set_picture_transport( &answer_no_picture, nullptr );
			m_download.set_picture_transport( &answer_no_picture, nullptr );
			m_details.set_transport( &answer_comments, nullptr );

			// the page needs the main menu, which doesn't go in here.
			m_screen.install( );
			if( !m_client.start< workshop::LocalMaps, workshop::MapDownload, workshop::SteamLists, workshop::SteamDetails >( ) )
				return false;

			m_here.connect( m_folder.file( game ), m_folder.file( "data" ) );
			m_details.connect( fake_steam_functions( ) );

			return m_screen.installed( ) && m_lists.connect( fake_steam_functions( ) ) &&
			       m_download.connect( fake_download_functions( ) );
		}

		// and it knows the maps that are here.
		bool start( ) {
			return connect( ) && read_folders( );
		}

		// opened at the subscribed maps, which are there.
		bool open( ) {
			return start( ) && m_screen.open( ) && answer( );
		}

		// Steam gives the page that was asked for last. the player has a hundred maps, and the other lists one more page.
		bool answer( ) {
			constexpr std::uint64_t maps_a_page{ 100 };

			const std::uint64_t last = g_steam.m_page * maps_a_page;
			g_steam.m_items.clear( );

			for( std::uint64_t item = last - maps_a_page + 1; item <= last; ++item )
				g_steam.m_items.push_back( make_item( item ) );

			return answer_items( whole_list( m_page.list( ) ) ? workshop::SteamLists::page_size : maps_a_page );
		}

		// it gives the items it has, of total ones.
		bool answer_items( std::size_t total ) {
			const bool asked = g_steam.answer_list( static_cast< std::uint32_t >( total ) );
			m_lists.tick( 0.0f );

			return asked;
		}

		void frame( float seconds = 0.01f ) {
			m_client.events( ).dispatch( frame_event_t{ 0, seconds, &m_state } );
		}

		// whether it is so after one more frame.
		template < typename condition_t >
		bool after_frame( condition_t condition ) {
			frame( );
			return condition( );
		}

		// frames until this is so.
		template < typename condition_t >
		bool frames_until( condition_t condition ) {
			return waits_until( [ & ] { return after_frame( condition ); } );
		}

		// until Steam's storage was asked for this.
		bool frames_until_asked( const char* what ) {
			return frames_until( [ what ] { return g_storage.m_log.find( what ) != std::string::npos; } );
		}

		// -- what came of it --

		// what the game was told since the last call.
		std::string commands( ) {
			std::string lines;
			for( const std::string& line : std::exchange( m_client.game( ).m_commands, { } ) )
				lines += line + ";";

			return lines;
		}

		bool toasted( const char* text ) const {
			return m_client.toasts( ).find( text ) != std::string::npos;
		}

		std::size_t frame_listeners( ) {
			return m_client.events( ).listener_count( event_t::frame );
		}
	};
}
