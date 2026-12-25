#pragma once

#include "events.h"
#include "game_state.h"
#include "http.h"
#include "ui.h"
#include "workshop/workshop_screen.h"

#include <cstdint>
#include <string>
#include <vector>

// ui_sandbox --workshop: the Workshop page over made-up maps, thousands in Popular and New, with names of every kind.
// Nothing reaches Steam, the network or the disk: the pictures are painted and the descriptions and comments written
// here, a download only counts up, and a vote, a subscription or a deletion changes the page alone.
namespace p2sr::sandbox {
	class SampleWorkshop {
	public:
		explicit SampleWorkshop( Ui& ui );
		SampleWorkshop( const SampleWorkshop& )            = delete;
		SampleWorkshop& operator=( const SampleWorkshop& ) = delete;

		// badge: the --badge state the tag shows. state: full, empty, offline, download, voted, plain, white, delete or
		// delete-game.
		bool start( const std::string& badge, const std::string& state );

		// the screen's frame, as the game sends it at the menu.
		void frame( );

	private:
		// the page's sources.
		const char*  missing( );
		bool         ask( const workshop::request_t& request );
		std::int32_t pb( const workshop::map_t& map );
		void         read_download( workshop::download_t& download );
		bool         download( const workshop::map_t& map );
		void         cancel( );
		bool         play( const char* file );
		std::string  file( std::uint64_t id );
		bool         ours( std::uint64_t id );
		bool         delete_map( std::uint64_t id );
		bool         open_folder( std::uint64_t id );

		// a painted picture in a color of its own, in place of the one on Steam's server.
		os::http_response_t paint_picture( const os::http_request_t& request );
		bool                subscribe( std::uint64_t item, bool subscribe );
		bool                vote( std::uint64_t item, workshop::vote_t vote );
		void                read_details( std::uint64_t item );
		void                answer_details( );

		Ui&                            m_ui;
		Events                         m_events;
		game_state_t                   m_state{ };
		std::string                    m_sample;
		std::vector< workshop::map_t > m_maps;
		workshop::download_t           m_download{ };
		std::uint64_t                  m_asked_item{ };    // the map whose details are on their way
		int                            m_answer_frame{ };  // the frames since they were asked for
		workshop::WorkshopScreen       m_screen;
	};
}
