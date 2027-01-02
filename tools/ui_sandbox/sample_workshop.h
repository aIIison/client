#pragma once

#include "../../tests/fake_game/fake_files.h"
#include "../../tests/fake_game/fake_game.h"
#include "../../tests/workshop_page.h"
#include "client.h"
#include "http.h"
#include "workshop/local_maps.h"
#include "workshop/map_download.h"
#include "workshop/steam_details.h"
#include "workshop/steam_lists.h"
#include "workshop/workshop_screen.h"

#include <cstdint>
#include <string>

// ui_sandbox --workshop: the Workshop page over made-up maps, thousands in Popular and New, with names of every kind.
// the page and its parts are the client's own, but Steam is made up: nothing reaches the network. the pictures are painted,
// the descriptions and comments are written here, and the maps on this PC are files in a temporary folder.
namespace p2sr::sandbox {
	class SampleWorkshop {
	public:
		SampleWorkshop( Client& client, tests::FakeGame& game );
		~SampleWorkshop( );
		SampleWorkshop( const SampleWorkshop& )            = delete;
		SampleWorkshop& operator=( const SampleWorkshop& ) = delete;

		// badge: the --badge state the tag shows. state: full, empty, offline, download, voted, plain, white, delete or
		// delete-game.
		bool start( const std::string& badge, const std::string& state );

		// plays the first map of that list, for the panel at its end. its file, as the game starts it.
		std::string play_first( workshop::list_t list );

		// the screen's frame, as the game sends it at the menu.
		void frame( );

	private:
		// start( )'s steps.
		void make_folder( );
		void record_pbs( );
		bool install( );
		void show_state( );
		void show_list( workshop::list_t list );
		void mark_first( bool ours );

		// Steam's part.
		void answer_questions( );
		void answer_presses( );
		void bring_map( );

		void keep_folder_closed( );

		// a painted picture in a color of its own, in place of the one on Steam's server.
		os::http_response_t paint_picture( const os::http_request_t& request );

		Client&                   m_client;
		tests::FakeGame&          m_game;
		tests::fake_files_t       m_files;
		workshop::LocalMaps&      m_here;
		workshop::MapDownload&    m_download;
		workshop::SteamLists&     m_lists;
		workshop::SteamDetails&   m_details;
		workshop::WorkshopScreen& m_screen;
		tests::WorkshopPage       m_page;

		std::string m_sample;
		std::string m_folder;  // the game's maps and the client's own; empty before start( )
		bool        m_game_away{ };
	};
}
