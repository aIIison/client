#include "demos_part.h"

#include "chat_takeover.h"
#include "cm_maps.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "custom_actions/custom_actions_page.h"
#include "demo_files/demo_positions.h"
#include "demos/demo_timing.h"
#include "display_format.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud_part.h"
#include "import/livesplit_import.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "run_part.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "shell.h"
#include "triggers/triggers.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnaps.h"
#include "vulkan_layer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr {

	void DemosPart::install_watch( ) {
		// a session's chamber list: the Practice screen at its chamber
		// for one started there, else the browser.
		static constexpr auto open_chamber_list = []( void* context, cm::chamber_list_t list, const char* map ) {
			auto& client = *static_cast< Client* >( context );
			if( list == cm::chamber_list_t::practice && client.menus( ).m_practice.open_at( map ) )
				return true;

			return client.menus( ).m_cm.open( );
		};

		// back from a demo: the browser, or the list of the session whose
		// finish panel played it.
		m_cm_watch.install( { &m_client->events( ), member_callback< &Client::demos, &DemosPart::play_demo >,
		                      []( void* context ) {
			                      auto&              client = *static_cast< Client* >( context );
			                      const std::int32_t index  = client.menus( ).m_cm_finish.view( ).m_index;
			                      open_chamber_list( context, client.menus( ).m_cm_finish.take_watch_list( ),
			                                         index >= 0 ? cm_maps[ index ].m_file : nullptr );
		                      },
		                      m_client,
		                      member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::demo_ends > } );
	}

	void DemosPart::install_playback( ) {
		// the controls show over any demo.
		boards::PlaybackControls::sources_t playback_sources{ };
		playback_sources.m_ui      = &m_client->ui( );
		playback_sources.m_events  = &m_client->events( );
		playback_sources.m_hud     = m_client->feature_available( feature_t::hud ) ? &m_client->hud( ).m_hud.registry( )
		                                                                           : nullptr;
		playback_sources.m_context = m_client;
		playback_sources.m_command = member_callback< &Client::run_command >;

		// they wait for a demo's start to be aligned, and open at its tick.
		playback_sources.m_starting =
		    member_callback< &Client::demos, &DemosPart::m_demo_start, &demos::DemoStart::starting >;
		playback_sources.m_demo_tick =
		    member_callback< &Client::demos, &DemosPart::m_demo_start_engine, &demos::EngineStartFix::playback_tick >;
		playback_sources.m_seek_parity =
		    member_callback< &Client::demos, &DemosPart::m_demo_start, &demos::DemoStart::seek_parity >;
		playback_sources.m_jumping =
		    member_callback< &Client::demos, &DemosPart::m_demo_start, &demos::DemoStart::jump >;
		playback_sources.m_other_side =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::other_side >;
		playback_sources.m_switch_side =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::switch_side >;
		playback_sources.m_boards_revision =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::revision >;
		playback_sources.m_demo_ends = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::demo_ends >;

		// a fullgame run's demos from the board: its maps, splits and jumps.
		playback_sources.m_list = []( void* context, boards::list_demo_t* demos, std::size_t capacity,
		                              std::size_t& current ) -> std::size_t {
			auto&                           client = *static_cast< Client* >( context );
			const boards::DemoWatch&        watch  = client.menus( ).m_fullgame_menu.watch( );
			const fullgame::Timer&          timer  = client.run( ).m_fullgame;
			const fullgame::watch_bounds_t& bounds = timer.watched_bounds( );
			if( !watch.waiting( ) || !timer.watching( ) || watch.list_size( ) != bounds.m_times.size( ) )
				return 0;
			const std::size_t count = std::min( capacity, bounds.m_times.size( ) );
			for( std::size_t demo = 0; demo < count; ++demo ) {
				fullgame::map_split_name( bounds.m_times[ demo ].m_map.c_str( ), demos[ demo ].m_map,
				                          sizeof( demos[ demo ].m_map ) );
				demos[ demo ].m_ticks = bounds.m_times[ demo ].m_ticks;
				demos[ demo ].m_split = timer.watched_split( demo );
			}
			current = watch.list_index( );
			return count;
		};
		playback_sources.m_list_play = []( void* context, std::size_t index ) {
			return static_cast< Client* >( context )->menus( ).m_fullgame_menu.watch( ).jump( index );
		};

		m_client->require( m_playback.install( playback_sources ),
		                   "the playback controls couldn't start: the UI refused their document or data" );
	}

	void DemosPart::install_screen( ) {
		// the Demos screen lists the demo index; Play goes through the
		// bridge's play_demo (an absolute path into user data) with the
		// playback controls, Delete through Demos, which forgets the row
		// and removes the file on its worker, and Open folder through the
		// system's file manager.
		demos::DemosScreen::sources_t demos_sources{ };
		demos_sources.m_ui      = &m_client->ui( );
		demos_sources.m_store   = &m_client->store( );
		demos_sources.m_events  = &m_client->events( );
		demos_sources.m_folder  = m_demo_folder.c_str( );
		demos_sources.m_actions = { member_callback< &Client::demos, &DemosPart::play_demo >,
		                            member_callback< &Client::demos, &DemosPart::m_demos, &demos::Demos::delete_demo >,
		                            []( void*, const char* folder ) { return os::open_folder( folder ); }, m_client };
		m_client->require( m_demos_screen.install( demos_sources ),
		                   "the Demos screen couldn't start: the UI refused its document or data" );
	}

	// the controls learn the demo's title and length before it plays, and
	// the timer a challenge mode demo's run once its start is
	// aligned.
	bool DemosPart::play_demo( const char* path, const char* title ) {
		m_playback.set_demo( path, title );
		const std::string file   = demos::even_demo( path, m_client->user_data( ) + "/demo_cache" );
		const bool        played = m_client->game( ).m_engine.play_demo( file.c_str( ) );
		if( played ) {
			m_demo_start.play( path );
			m_demo_values.read( file );
		}

		return played;
	}

	// the newest PB demo of a chamber in the demo index.
	bool DemosPart::local_pb( const char* map, demo_t& pb ) const {
		std::vector< demo_t > found( 64 );
		const std::size_t     count = m_client->store( ).demos( map, found.data( ), found.size( ) );
		for( std::size_t index = 0; index < count; ++index ) {
			// a fullgame run's PB demos (in their run's folder) are no chamber's.
			if( found[ index ].m_pb && !std::strchr( found[ index ].m_file, '/' ) ) {
				pb = found[ index ];
				return true;
			}
		}

		return false;
	}

	bool DemosPart::play_local_pb( const char* map ) {
		demo_t demo{ };
		if( !local_pb( map, demo ) )
			return false;

		char            time[ 24 ];
		char            title[ 128 ];
		const cm_map_t* chamber = find_cm_map( map );
		timer::format_time( demo.m_ticks, time, sizeof( time ) );
		std::snprintf( title, sizeof( title ), "%s \xC2\xB7 your PB on this computer \xC2\xB7 %s",
		               chamber ? chamber->m_name : map, time );
		return m_cm_watch.play( ( m_demo_folder + "/" + demo.m_file ).c_str( ), title );
	}

	// the same run from its coop partner's side, on from the same moment: the
	// controls, the timer and the browser behind them stay with the run.
	bool DemosPart::switch_demo( const char* path, const char* title ) {
		std::vector< demos::server_tick_t > ticks;
		demos::read_server_ticks_file( path, ticks );
		const std::int32_t tick = demos::demo_tick_at( ticks, m_client->game_state( ).m_tick );
		if( tick < 0 )
			return false;

		const std::string file = demos::even_demo( path, m_client->user_data( ) + "/demo_cache" );
		if( !m_client->game( ).m_engine.play_demo( file.c_str( ) ) )
			return false;

		m_demo_values.read( file );
		m_cm_watch.keep( );
		m_playback.switch_demo( path, title, tick );
		return true;
	}
}
