#pragma once

#include "settings/held_values.h"
#include "test_support.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/srconfigs_routes.h"
#include "viewsnaps/viewsnap_logic.h"

#include <cmath>
#include <string>
#include <vector>

// what the test files split from test_viewsnaps.cpp share.
namespace p2sr::tests {
	using namespace viewsnaps;
	using namespace settings::only_in;

	inline std::vector< snap_route_t > srconfigs_routes( ) {
		return parse_srconfigs_routes(
		    read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) ) );
	}

	// the base set the client ships (tools/viewsnaps_import writes it).
	inline std::string base_folder( ) {
		return fixture_path( "../src/features/viewsnaps/base" );
	}

	// every route of the files in a folder.
	inline std::vector< snap_route_t > read_route_folder( const std::string& folder, bool builtin ) {
		std::vector< snap_route_t > routes;
		for( const route_file_t& file : read_route_files( folder, builtin ) )
			routes.insert( routes.end( ), file.m_routes.begin( ), file.m_routes.end( ) );

		return routes;
	}

	inline const snap_route_t* find_route( const std::vector< snap_route_t >& routes, const char* map,
	                                       const char* variant = "" ) {
		for( const snap_route_t& route : routes ) {
			if( route.m_places.m_maps.size( ) == 1 && route.m_places.m_maps[ 0 ] == map && route.m_variant == variant )
				return &route;
		}

		return nullptr;
	}

	inline snap_step_t step_of( float from_pitch, float from_yaw, float to_pitch, float to_yaw,
	                            snap_kind_t kind = snap_kind_t::snap, axis_lock_t lock = axis_lock_t::both ) {
		snap_step_t step;
		step.m_from_pitch = from_pitch;
		step.m_from_yaw   = from_yaw;
		step.m_to_pitch   = to_pitch;
		step.m_to_yaw     = to_yaw;
		step.m_kind       = kind;
		step.m_lock       = lock;

		return step;
	}

	inline bool close( float left, float right, float within = 0.0001f ) {
		return std::fabs( left - right ) <= within;
	}

	// the held values of a rig, read and set by the functions its snaps use.
	template < auto run, auto cvar >
	struct rig_values_t {
		static bool read( void* rig, settings::held_kind_t, const char* name, std::string& text ) {
			float value{ };

			if( !cvar( rig, name, value ) )
				return false;

			text = viewsnaps::value_text( value );
			return true;
		}

		static bool send( void* rig, settings::held_kind_t, const char* name, const char* text, bool ) {
			return run( rig, ( std::string{ name } + " " + text ).c_str( ) );
		}
	};
}
