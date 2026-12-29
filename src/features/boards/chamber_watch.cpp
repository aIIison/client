#include "chamber_watch.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "cm_maps.h"
#include "demos/demos.h"
#include "display_format.h"
#include "menus/menu_screen.h"
#include "playback.h"
#include "practice/practice_screen.h"

#include <cstdint>
#include <cstdio>
#include <string>

// watching a chamber's demo, and the way back from it.
namespace p2sr::boards {
	ChamberWatch::ChamberWatch( ) : SelfAdding{ "chamber_watch", stage_t::menus } {
		needs< menu::MenuScreen >( );
	}

	void ChamberWatch::install( ) {
		DemoWatch::sources_t sources{ };
		sources.m_context   = &client( );
		sources.m_events    = &events( );
		sources.m_play      = component_callback< &PlaybackControls::play >;
		sources.m_back      = component_callback< &ChamberWatch::come_back >;
		sources.m_demo_ends = engine_callback< &EngineBridge::demo_ends >;

		m_watch.install( sources );
	}

	void ChamberWatch::remove( ) {
		m_watch.remove( );
	}

	// the browser again, or the list of the session whose finish panel played the demo.
	void ChamberWatch::come_back( ) {
		cm::CmFinishScreen& finish = get< cm::CmFinishScreen >( );

		// the chamber the panel showed; none when it wasn't an official one.
		const std::int32_t index = finish.view( ).m_index;
		const char*        map   = index >= 0 ? cm_maps[ index ].m_file : nullptr;

		// a session from the Practice screen goes back to its chamber there.
		const bool from_practice = finish.take_watch_list( ) == cm::chamber_list_t::practice;

		if( from_practice && get< practice::PracticeScreen >( ).open_at( map ) )
			return;

		// any other goes to the browser.
		get< cm::CmScreen >( ).open( );
	}

	bool ChamberWatch::play_local_pb( const char* map ) {
		const demos::Demos& demos = get< demos::Demos >( );
		demo_t              demo{ };

		if( !demos.local_pb( map, demo ) )
			return false;

		// the chamber's name, or the map's when it is no chamber.
		const cm_map_t* chamber = find_cm_map( map );
		const char*     name    = chamber ? chamber->m_name : map;

		char time[ 24 ];
		display::format_time( demo.m_ticks, time, sizeof( time ) );

		// the title on the playback controls.
		char title[ 128 ];
		std::snprintf( title, sizeof( title ), "%s \xC2\xB7 your PB on this computer \xC2\xB7 %s", name, time );

		const std::string path = demos.folder( ) + "/" + demo.m_file;

		return m_watch.play( path.c_str( ), title );
	}
}
