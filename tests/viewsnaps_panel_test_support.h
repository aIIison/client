#pragma once

#include "config.h"
#include "events.h"
#include "fake_game/test_client.h"
#include "hud/share_code.h"
#include "latency/mouse_reads.h"
#include "private_member.h"
#include "settings/held_values.h"
#include "settings/settings_keys.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "text.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "viewsnaps_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// viewsnaps in a client, with the route editor and the Viewsnaps page, for the tests of arming, of the routes and of the
// player's own files.
namespace p2sr::tests {
	namespace {
		// what the card, the editor and the page show.
		hint_view_t Viewsnaps::*   g_hint{ };
		std::vector< route_row_t > ViewsnapsPanel::* g_editor_rows{ };
		std::size_t ViewsnapsPanel::* g_editor_row_count{ };
		std::vector< step_row_t > ViewsnapsPanel::* g_editor_steps{ };
		bool ViewsnapsPanel::* g_editor_recording{ };
		char ( ViewsnapsPanel::*g_editor_note )[ 160 ]{ };
		char ( ViewsnapsPanel::*g_editor_origin )[ 96 ]{ };
		std::vector< page_row_t > ViewsnapsPage::* g_page_rows{ };
		std::vector< broken_row_t > ViewsnapsPage::* g_page_broken{ };
		std::size_t ViewsnapsPage::* g_page_broken_count{ };
	}

	template struct private_member_t< g_hint, &Viewsnaps::m_view >;
	template struct private_member_t< g_editor_rows, &ViewsnapsPanel::m_rows >;
	template struct private_member_t< g_editor_row_count, &ViewsnapsPanel::m_count >;
	template struct private_member_t< g_editor_steps, &ViewsnapsPanel::m_steps >;
	template struct private_member_t< g_editor_recording, &ViewsnapsPanel::m_recording >;
	template struct private_member_t< g_editor_note, &ViewsnapsPanel::m_note >;
	template struct private_member_t< g_editor_origin, &ViewsnapsPanel::m_origin >;
	template struct private_member_t< g_page_rows, &ViewsnapsPage::m_rows >;
	template struct private_member_t< g_page_broken, &ViewsnapsPage::m_broken >;
	template struct private_member_t< g_page_broken_count, &ViewsnapsPage::m_broken_count >;

	// -- viewsnaps in a level --

	// as if the game's mouse read were there, which viewsnaps need to be on.
	inline void add_mouse_read( Client& client ) {
		client.available( )[ static_cast< std::size_t >( Viewsnaps::which( ) ) ] = true;
		client.apply_enabled_state( );
	}

	// a client with the base set's routes, a folder for the player's own, and a key for Arm next snap.
	struct snaps_rig_t {
		TempFolder      m_folder{ "viewsnaps" };
		std::string     m_user{ m_folder.file( "viewsnaps/user" ) };  // the player's own files
		TestClient      m_client;
		FakeGame&       m_game{ m_client.game( ) };
		game_state_t&   m_state{ m_game.m_state };
		Events&         m_events{ m_client.events( ) };
		Config&         m_config{ m_client.config( ) };
		Viewsnaps&      m_snaps{ m_client.get< Viewsnaps >( ) };
		ViewsnapsPanel& m_panel{ m_client.get< ViewsnapsPanel >( ) };
		ViewsnapsPage&  m_page{ m_client.get< ViewsnapsPage >( ) };
		bool            m_challenge{ true };  // levels load in challenge mode
		bool            m_demo{ };            // they are a demo's

		snaps_rig_t( ) {
			m_client.set_user_data( m_folder.path( ) );
			m_game.m_keys[ sdk::KEY_F ] = "p2sr_snap next";

			m_game.m_variables = {
			    { "sensitivity", "3" },
			    { "m_yaw", "0.022" },
			    { "m_pitch", "0.022" },
			    { "m_customaccel", "0" },
			    { "m_rawinput", "1" },
			};
		}

		// before the first frame.
		bool install( ) {
			upstream::install_t base;
			return install_base( base_folder( ).c_str( ), m_folder.path( ), base ) && m_client.start_settings( ) &&
			       m_client.start< settings::HeldValues, Viewsnaps, ViewsnapsPanel, ViewsnapsPage >( );
		}

		// the first frame came, and Viewsnaps is on.
		bool start_client( ) {
			if( !install( ) )
				return false;

			m_client.frame( );
			add_mouse_read( m_client.client( ) );

			return true;
		}

		// the switch in Session settings.
		void turn( bool on ) {
			m_client.client( ).set_feature( Viewsnaps::which( ), on );
		}

		void look( float pitch, float yaw ) {
			m_state.m_player.m_angles = { pitch, yaw, 0.0f };
			m_state.m_player.m_known  = true;
		}

		// in that map, before the client hears of it.
		void enter( const char* map ) {
			m_game.enter( map );
			m_state.m_challenge_mode = m_challenge;
			m_state.m_demo_playback  = m_demo;
			look( 89.0f, 45.0f );
		}

		void load( const char* map ) {
			enter( map );
			m_events.dispatch( map_loaded_event_t{ m_state.m_map } );
			m_events.dispatch( level_start_event_t{ m_state.m_map, 1 } );
		}

		const hint_view_t& hint( ) const {
			return m_snaps.*g_hint;
		}

		// what the mouse's counts are divided by; 1 and 1 while no snap is armed.
		const CountDivider& divider( ) const {
			return m_client.get< MouseReads >( ).mouse( ).count_divider( );
		}

		bool divides( ) const {
			return divider( ).divider_x( ) != 1 || divider( ).divider_y( ) != 1;
		}
	};

	using names_t = std::vector< std::string >;

	// what the route row of the map loaded offers, by name. its list ends at the first null id.
	inline names_t offered( const snaps_rig_t& rig ) {
		const std::string     name = route_row_prefix + rig.m_snaps.map( );
		const setting_info_t* info = rig.m_config.info( rig.m_config.find( name.c_str( ) ) );
		names_t               names;

		for( std::size_t index = 0; info && index < info->m_choice_count; ++index ) {
			if( !info->m_choices[ index ].m_id )
				break;

			names.emplace_back( info->m_choices[ index ].m_label );
		}

		return names;
	}

	// -- made-up routes --

	inline snap_route_t page_route( const char* name, std::size_t steps, bool builtin ) {
		snap_route_t made;
		made.m_name = name;
		made.m_steps.resize( steps );
		made.m_builtin = builtin;

		return made;
	}

	inline snap_route_t choice_route( const char* variant, settings::condition_t where, bool builtin,
	                                  const char* name = "Secret Panel" ) {
		snap_route_t made;
		made.m_name           = name;
		made.m_choice         = *variant ? "viewsnap_secret_panel" : "";
		made.m_variant        = variant;
		made.m_places.m_where = where;
		made.m_places.m_maps  = { "sp_a1_intro7" };
		made.m_builtin        = builtin;
		made.m_steps.resize( 2 );

		return made;
	}

	// -- the route editor and the Viewsnaps page --

	struct panel_rig_t : snaps_rig_t {
		// Viewsnaps on, in a map's challenge mode.
		bool start( const char* map ) {
			if( !start_client( ) )
				return false;

			load( map );
			return true;
		}

		// the client starts again, on the same map.
		bool start_again( ) {
			const std::string map = m_state.m_map;
			m_client.stop( );

			return start( map.c_str( ) );
		}

		// New route, then Record snap twice: from straight ahead to this yaw.
		bool new_route( float yaw ) {
			look( 0.0f, 0.0f );
			if( !m_panel.add( ) || !m_panel.record( ) )
				return false;

			look( 0.0f, yaw );
			return m_panel.record( );
		}

		// Delete, whose first press only asks.
		bool delete_route( std::size_t row ) {
			return !m_panel.ask_delete( row ) && m_panel.ask_delete( row );
		}

		bool open_row( std::size_t row ) {
			return ( m_panel.*g_editor_rows )[ row ].m_open || m_panel.open_route( row );
		}

		// Try snap on a row's first snap arms it, and the card says which way it turns.
		bool tries( std::size_t row, const char* way ) {
			if( !open_row( row ) || !m_panel.try_snap( 0 ) || !m_snaps.armed( ) )
				return false;

			return hint( ).m_move.find( way ) != std::string::npos;
		}

		// the map arms this row's route: the editor and the page say so on that row alone, and the page has a Use on the
		// others that would arm here.
		bool in_use( std::size_t row ) {
			m_page.refresh( );
			const std::vector< const snap_route_t* > set = m_snaps.map_set( );

			for( std::size_t index = 0; index < set.size( ); ++index ) {
				const page_row_t&  shown     = ( m_page.*g_page_rows )[ index ];
				const route_row_t& edited    = ( m_panel.*g_editor_rows )[ index ];
				const bool         arms      = index == row;
				const bool         arms_here = std::strstr( edited.m_summary, "Arms here" ) != nullptr;
				if( arms_here != arms || shown.m_in_use != arms )
					return false;

				if( m_snaps.holds_here( *set[ index ] ) && shown.m_can_use == arms )
					return false;
			}

			return row < set.size( ) && m_snaps.route( ) == set[ row ];
		}

		names_t names( ) const {
			names_t names;
			for( const snap_route_t* route : m_snaps.map_set( ) )
				names.push_back( route->m_name );

			return names;
		}

		// the route picked for a map, as the setting keeps it; empty for none.
		std::string pick( const char* map ) const {
			return picks_get( m_config.text( m_snaps.picks_id( ) ), map );
		}

		// the player's file for a map, and what is in it.
		std::string own_path( const char* map ) const {
			return m_user + "/" + map + route_extension;
		}

		std::string own_text( const char* map ) const {
			return read_text( own_path( map ) );
		}

		// the route row of the map loaded, in the Session settings panel.
		bool route_row_shown( ) {
			settings::session_where_t where{ };
			copy_text( where.m_map, m_snaps.map( ) );

			settings::SettingsModel session( m_config, true );
			session.set_where( where );
			session.show_page( settings::session_page_id );

			const std::string name = route_row_prefix + m_snaps.map( );
			return row_for( session, m_config.find( name.c_str( ) ) ) != nullptr;
		}
	};

	// what Import does to the player's own routes for the map, as the panel says it.
	inline constexpr const char* import_saves{ ". Import saves them as your own routes for this map." };
	inline constexpr const char* import_replaces{ ". Import replaces your own routes for this map." };
	inline constexpr const char* import_over_unread{ ". Import replaces your file for this map, which can't be read." };

	// the code of two routes for a map is pasted: the panel says what they are, and this.
	inline bool says_on_import( panel_rig_t& rig, const char* map, const char* ending ) {
		snap_route_t first     = page_route( "First", 1, false );
		first.m_places.m_maps  = { map };
		snap_route_t second    = page_route( "Second", 2, false );
		second.m_places.m_maps = { map };

		share::SharePanel& share = rig.m_panel.share_panel( );
		share.act( "import" );
		if( !share.load( share::encode( share::kind_t::viewsnap_routes, file_version,
		                                route_file_text( { first, second }, { } ) ) ) )
			return false;

		const std::string summary = "2 routes, 3 snaps for " + settings::map_label( map ) + ending;
		return share.ready( ) && text_is( share.summary( ), summary.c_str( ) );
	}
}
