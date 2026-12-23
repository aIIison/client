#include "demos_part.h"

#include "feature_table.h"
#include "game_part.h"
#include "hud/hud.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "run_part.h"

namespace p2sr {

	void DemosPart::install_recording( ) {
		demos::demos_sources_t demo_sources{ };
		demo_sources.m_events   = &m_client->events( );
		demo_sources.m_store    = &m_client->store( );
		demo_sources.m_recorder = &m_demo_recorder;
		demo_sources.m_folder   = m_demo_folder;
		demo_sources.m_keep     = demos::keep_setting( m_client->config( ) );
		demo_sources.m_context  = m_client;
		demo_sources.m_counts   = member_callback< &Client::run, &RunPart::m_timer, &timer::Timer::counts >;

		m_client->require( feature_t::auto_demos, m_demos.install( demo_sources ),
		                   "automatic demos unavailable: no demos folder" );

		// the commands any demo carries pass the block on their way
		// from the demo player to the console.
		if( m_demo_commands.install( m_client->config( ) ) )
			DemoPlayer::set_command_filter( &demos::CommandBlock::filter_command, &m_demo_commands );
		else
			m_client->require( false, "demo command block unavailable: the config refused its settings" );
	}

	void DemosPart::install_start( ) {
		// a demo the client plays counts as started once its start is
		// aligned. its frame listener goes before the timer's, so the
		// watched run's timer bases on the frame the alignment ends.
		m_demo_start_engine.connect( &m_client->game( ).m_engine );
		demos::demo_start_sources_t start_sources{
		    &m_client->events( ), &m_demo_start_engine,
		    member_callback< &Client::demos, &DemosPart::m_watched_run, &demos::WatchedRun::watch >, m_client };
		m_client->require( m_demo_start.install( start_sources ),
		                   "demos start without alignment: no room for their event listener" );
	}

	void DemosPart::install_watched_run( ) {
		// a challenge mode demo the client plays shows its run on the timer:
		// read from the file, never stored.
		m_client->require(
		    m_watched_run.install(
		        { &m_client->run( ).m_timer, &m_client->store( ), m_demo_folder, m_client->user_data( ),
		          &Client::game_root,
		          member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::watched_run >, m_client } ),
		    "watched demos' runs unavailable: no timer" );
	}
}
