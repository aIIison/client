#include "demos.h"

#include "board_submit/board_submit.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "demo_stamps.h"
#include "engine_demo_recorder.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_categories.h"
#include "run/timer.h"

#include <filesystem>
#include <string>
#include <system_error>

// what recording asks of the client: the engine's recorder, and which attempts and maps count.
namespace p2sr::demos {
	Demos::Demos( ) : Feature{ "auto_demos", "record every attempt to a demo and keep PB demos forever" } {
		row( "Demos", "Record every attempt", "PB demos are kept forever." );
		goes_in( stage_t::demos );
		needs< EngineDemoRecorder >( );

		// the stamps hear a run's end first, so it is in the demo before its recording stops.
		after< DemoStamps >( );
	}

	void Demos::install( ) {
		// the client's demos stay in the user data folder.
		m_folder = ( std::filesystem::u8path( client( ).user_data( ) ) / "demos" ).u8string( );

		if( !install( client_sources( ) ) ) {
			fail( "there is no demos folder" );
			return;
		}

		// how many it keeps, as the setting says from now on.
		client( ).require( follow_keep( config( ) ),
		                   "a new number of demos to keep waits for the next start: no room for its listener" );
	}

	demos_sources_t Demos::client_sources( ) const {
		demos_sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, and where it puts the demos.
		sources.m_events   = &events( );
		sources.m_store    = &store( );
		sources.m_recorder = &get< EngineDemoRecorder >( );
		sources.m_folder   = m_folder;
		sources.m_print    = &console_print_line;
		sources.m_notice   = &show_toast< toast_t::warning >;

		// which ones can be a PB: a chamber's attempt or a run that counts.
		sources.m_counts     = component_callback< &timer::Timer::counts >;
		sources.m_run_counts = component_callback< &fullgame::Timer::counts >;

		// a run goes to the boards with its own demo.
		sources.m_attempt_filed = component_callback< &board_submit::BoardSubmit::demo_filed >;

		// only the demo requested with the level can set its first tick.
		sources.m_level_demo = component_callback< &fullgame::Timer::expect_level_demo >;

		// which maps are the run's.
		sources.m_run_map = component_callback< &Demos::in_run_map >;

		return sources;
	}

	// an attempt at a chamber is none of the run's, whatever map it is on.
	bool Demos::in_run_map( const char* map ) const {
		const fullgame::category_t& category = get< fullgame::Timer >( ).category( );

		return !client( ).game_state( ).m_challenge_mode && fullgame::run_map( category, map );
	}

	bool Demos::local_pb( const char* map, demo_t& pb ) const {
		if( !find_pb_demo( store( ), map, pb ) )
			return false;

		const std::string path = m_folder + "/" + pb.m_file;
		std::error_code   error;

		return std::filesystem::exists( std::filesystem::u8path( path ), error );
	}
}
