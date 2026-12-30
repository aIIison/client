#include "map_download.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "local_maps.h"
#include "shell.h"
#include "user_data.h"
#include "workshop_screen.h"

#include <filesystem>
#include <string>
#include <system_error>

// where downloaded workshop maps go, and how much they may take.
namespace p2sr::workshop {
	namespace {
		// in GB.
		constexpr std::int32_t  default_limit{ 5 };
		constexpr std::int32_t  largest_limit{ 100 };
		constexpr std::uint64_t gigabyte{ 1024ull * 1024 * 1024 };
	}

	void MapDownload::install( ) {
		setting_info_t limit{ };
		limit.m_name        = "workshop_maps_gb";
		limit.m_owner       = "client";
		limit.m_section     = "Workshop";
		limit.m_label       = "Downloaded workshop maps (GB)";
		limit.m_description = "The ones not played for longest go first.";
		limit.m_type        = setting_type_t::integer;
		limit.m_default     = default_limit;
		limit.m_minimum     = 1;
		limit.m_maximum     = largest_limit;
		m_limit             = config( ).add( limit );

		sources_t sources{ };
		sources.m_events  = &events( );
		sources.m_folder  = client( ).user_data( ) + "/workshop";
		sources.m_usable  = component_callback< &MapDownload::use_folder >;
		sources.m_limit   = component_callback< &MapDownload::limit >;
		sources.m_arrived = component_callback< &LocalMaps::arrived >;
		sources.m_context = &client( );
		install( sources );

		listen< &MapDownload::on_level_start >( );
	}

	void MapDownload::on_level_start( const level_start_event_t& event ) {
		played( event.m_map );
	}

	void MapDownload::first_frame( ) {
		if( !get< WorkshopScreen >( ).available( ) )
			return;

		// no map of ours, no search path: a player without one has no lookup more.
		std::error_code error;
		if( std::filesystem::exists( std::filesystem::u8path( client( ).user_data( ) ) / "workshop" / "maps", error ) )
			client( ).require( use_folder( ), "downloaded workshop maps can't be played: the game can't read the client's "
			                                  "data folder" );

		client( ).require( connect( find_download_functions( ) ),
		                   "workshop maps can't be downloaded: Steam's library lacks a function" );
	}

	std::uint64_t MapDownload::limit( ) const {
		return static_cast< std::uint64_t >( config( ).integer( m_limit ) ) * gigabyte;
	}

	// false when the game can't open the folder: its path is too long, or has letters the game can't read.
	bool MapDownload::use_folder( ) {
		const std::string own = client( ).user_data( ) + "/workshop";
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( own ), error );

		const std::string folder = os::game_path( own );

		return game( ).search_paths( ).use_workshop( folder.c_str( ) );
	}
}
