#include "sample_viewsnaps.h"

#include "../../tests/private_member.h"
#include "components.h"
#include "files.h"
#include "hud/share_code.h"
#include "viewsnaps/viewsnaps_base.h"

#include <chrono>
#include <filesystem>
#include <system_error>

namespace p2sr::tests {
	namespace {
		// only a start gives the client its folder.
		std::string Client::* g_user_data{ };
	}

	template struct private_member_t< g_user_data, &Client::m_user_data >;
}

namespace p2sr::sandbox {
	namespace {
		constexpr const char* crazy_box{ "sp_a3_crazy_box" };

		// the base set in the source.
		std::string base_folder( ) {
			const std::filesystem::path client = std::filesystem::path{ __FILE__ }.parent_path( ).parent_path( ).parent_path( );
			return ( client / "src" / "features" / "viewsnaps" / "base" ).u8string( );
		}
	}

	SampleViewsnaps::SampleViewsnaps( Client& client, tests::FakeGame& game )
	    : m_client( client ), m_game( game ), m_viewsnaps( client.get< viewsnaps::Viewsnaps >( ) ),
	      m_panel( client.get< viewsnaps::ViewsnapsPanel >( ) ), m_page( client.get< viewsnaps::ViewsnapsPage >( ) ) {
	}

	SampleViewsnaps::~SampleViewsnaps( ) {
		m_page.remove( );
		m_panel.remove( );
		m_client.components( ).remove( stage_t::start, stage_t::display );

		if( !m_folder.empty( ) ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( m_folder ), error );
		}
	}

	bool SampleViewsnaps::start( const std::string& state ) {
		if( !make_folder( ) )
			return false;

		// the page needs routes of the player's own.
		const bool page = state.rfind( "page", 0 ) == 0;

		if( page || state == "unread" )
			write_own_routes( );

		if( state == "page-broken" )
			write_broken_routes( );

		// the end of the map's own file is missing.
		if( state == "unread" )
			write_file( m_folder + "/viewsnaps/user/sp_a3_crazy_box.viewsnaps.json", "{ \"version\": 3, \"routes\": [ {" );

		// the panel and the page need Settings, which is the sandbox's to put in.
		m_client.components( ).install( m_viewsnaps );
		m_panel.install( );

		if( !m_viewsnaps.works( ) || !m_panel.problem( ).empty( ) )
			return false;

		load_level( state );
		return page ? show_page( state ) : show_panel( state );
	}

	// the user data, with the base set as the client puts it there.
	bool SampleViewsnaps::make_folder( ) {
		std::error_code error;
		const auto      stamp = std::chrono::steady_clock::now( ).time_since_epoch( ).count( );
		m_folder              = ( std::filesystem::temp_directory_path( error ) /
                     ( "p2sr_ui_sandbox_viewsnaps_" + std::to_string( stamp ) ) )
		               .u8string( );
		m_client.*tests::g_user_data = m_folder;

		upstream::install_t result;
		return viewsnaps::install_base( base_folder( ).c_str( ), m_folder.c_str( ), result );
	}

	// the page: a file of the player's own for Crazy Box, made from its base routes.
	void SampleViewsnaps::write_own_routes( ) {
		// the base routes of Crazy Box, renamed as the player's own.
		for( const viewsnaps::route_file_t& file : viewsnaps::read_route_files( base_folder( ), true ) ) {
			if( file.m_map != crazy_box )
				continue;

			// a copy to change.
			viewsnaps::route_file_t mine = file;

			for( viewsnaps::snap_route_t& route : mine.m_routes )
				route.m_name += " (mine)";

			viewsnaps::write_route_file( m_folder + "/viewsnaps/user", mine );
		}
	}

	// one from a newer client and one with a typo.
	void SampleViewsnaps::write_broken_routes( ) {
		write_file( m_folder + "/viewsnaps/user/sp_a1_intro4.viewsnaps.json", "{ \"version\": 4, \"routes\": [ ] }" );
		write_file( m_folder + "/viewsnaps/user/sp_a2_bts4.viewsnaps.json", "{ \"version\": 3, \"routes\": [ {" );
	}

	// in challenge mode, looking straight down: the map's load finds the route that arms there.
	void SampleViewsnaps::load_level( const std::string& state ) {
		if( state == "menu" )
			return;

		m_game.enter( state == "empty" ? "sp_a1_intro1" : crazy_box );
		m_game.m_state.m_challenge_mode  = true;
		m_game.m_state.m_player.m_angles = { -89.0f, 90.0f, 0.0f };
		m_game.m_state.m_player.m_known  = true;

		m_client.events( ).dispatch( level_start_event_t{ m_game.m_state.m_map, 1 } );
	}

	// the Viewsnaps page in Settings; page-revert asks before the player's own file is deleted.
	bool SampleViewsnaps::show_page( const std::string& state ) {
		m_page.install( );
		if( !m_page.problem( ).empty( ) || !m_page.open( ) )
			return false;

		m_page.refresh( );

		// the player's own are listed first.
		return state != "page-revert" || m_page.ask_revert( 0 );
	}

	// the route editor's panel, in the state asked for.
	bool SampleViewsnaps::show_panel( const std::string& state ) {
		// open a route or record one first, as the state asks.
		if( state == "builtin" )
			m_panel.open_route( 0 );

		if( state == "edit" || state == "long" || state == "reset" || state == "import-own" )
			record_snap( );

		// one state at a time.
		if( state == "long" )
			m_panel.rename( std::string( 47, 'W' ).c_str( ) );

		if( state == "reset" )
			m_panel.ask_reset( );

		if( state == "share" )
			m_panel.share_panel( ).open( share::panel_mode_t::exporting );

		if( state == "import" || state == "import-own" )
			preview_import( );

		if( state == "record" ) {
			m_panel.add( );
			m_panel.record( );
		}

		if( state == "left" )
			m_panel.set_panel_left( true );

		// then show the panel.
		const bool shown = m_panel.open( );

		if( state == "collapsed" )
			m_panel.set_collapsed( true );

		return shown;
	}

	// Crazy Box's first route, then a snap recorded from straight down
	// to the shot: the edit makes the base routes the player's own.
	void SampleViewsnaps::record_snap( ) {
		m_panel.open_route( 0 );
		m_panel.record( );
		m_game.m_state.m_player.m_angles = { -12.375f, 134.25f, 0.0f };
		m_panel.record( );
	}

	// someone's two routes for Crazy Box, pasted.
	void SampleViewsnaps::preview_import( ) {
		std::vector< viewsnaps::snap_route_t > theirs;

		for( const char* name : { "Safe route", "Fast route" } ) {
			theirs.push_back( *m_viewsnaps.map_set( ).front( ) );
			theirs.back( ).m_name = name;
			theirs.back( ).m_choice.clear( );
			theirs.back( ).m_variant.clear( );
		}

		share::SharePanel& panel = m_panel.share_panel( );
		panel.open( share::panel_mode_t::importing );
		panel.load( share::encode( share::kind_t::viewsnap_routes, viewsnaps::file_version,
		                           viewsnaps::route_file_text( theirs, { } ) ) );
	}
}
