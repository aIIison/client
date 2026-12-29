#include "local_maps.h"

#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "client/run_part.h"
#include "map_files.h"
#include "map_picture.h"
#include "workshop_screen.h"

#include <string>

// the workshop maps on this PC, for the rest of the client.
namespace p2sr::workshop {
	// the client starts before the game's modules, which tell the game's folder.
	void LocalMaps::first_frame( ) {
		if( !get< WorkshopScreen >( ).available( ) )
			return;

		connect( get< WorkshopScreen >( ), Client::game_root( ) + "/portal2", client( ).user_data( ) );
		set_last_played( component_callback< &LocalMaps::last_played >, &client( ) );
	}

	map_names_t LocalMaps::names( ) const {
		return { component_callback< &LocalMaps::name_of >, &client( ), component_callback< &LocalMaps::author_of > };
	}

	bool LocalMaps::picture( const char* map, image_t& behind ) const {
		return read_picture_behind( Client::game_root( ) + "/portal2", client( ).user_data( ) + "/workshop", map, behind );
	}

	std::int64_t LocalMaps::last_played( const std::string& file ) const {
		chamber_stats_t stats{ };
		const bool      played = read_stats( store( ), file.c_str( ), stats );

		return played ? stats.m_last_attempt_at : 0;
	}

	bool LocalMaps::here( const char* map ) const {
		return map_is_here( Client::game_root( ), client( ).user_data( ) + "/workshop", map );
	}

	bool LocalMaps::for_two( const char* map ) const {
		return cm::coop_map( map ) || ( map && coop( map ) );
	}
}
