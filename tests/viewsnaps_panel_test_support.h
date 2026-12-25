#pragma once

#include "config.h"
#include "events.h"
#include "hud/share_code.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "text.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "viewsnaps_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// viewsnaps with a view to record, the route editor and the Viewsnaps page, for the tests of the routes and of the
// player's own files.
namespace p2sr::tests {
	// -- viewsnaps in a level --

	struct recorder_rig_t {
		Events                     m_events;
		Config                     m_config;
		settings::HeldValues       m_held;
		viewsnaps::Viewsnaps       m_snaps;
		float                      m_pitch{ 89.0f };
		float                      m_yaw{ 45.0f };
		bool                       m_run_mode{ true };
		bool                       m_challenge{ true };  // the level is played in challenge mode
		std::string                m_map{ "sp_a2_bts3" };
		std::vector< std::string > m_toasts;
	};

	// nothing to read from the console, toasts kept.
	inline bool accept_command( void*, const char* ) {
		return true;
	}

	inline bool no_cvar( void*, const char*, float& ) {
		return false;
	}

	inline void keep_toast( void* context, const char* text, bool ) {
		static_cast< recorder_rig_t* >( context )->m_toasts.emplace_back( text );
	}

	inline void recorder_where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
		const auto& rig = *static_cast< const recorder_rig_t* >( context );

		challenge = rig.m_challenge;
		here      = { single_player | ( challenge ? challenge_mode : fullgame ), rig.m_map };
		category  = srconfigs_category( challenge, false, false );
	}

	inline bool read_view( void* context, float& pitch, float& yaw ) {
		pitch = static_cast< recorder_rig_t* >( context )->m_pitch;
		yaw   = static_cast< recorder_rig_t* >( context )->m_yaw;

		return true;
	}

	inline bool rig_in_run_mode( void* context ) {
		return static_cast< recorder_rig_t* >( context )->m_run_mode;
	}

	// the rig's sources, without a folder of routes.
	inline viewsnaps::sources_t rig_sources( recorder_rig_t& rig ) {
		viewsnaps::sources_t sources{ };
		sources.m_events  = &rig.m_events;
		sources.m_config  = &rig.m_config;
		sources.m_held    = &rig.m_held;
		sources.m_context = &rig;
		sources.m_run     = accept_command;
		sources.m_cvar    = no_cvar;
		sources.m_toast   = keep_toast;
		sources.m_where   = recorder_where;
		sources.m_view    = read_view;

		return sources;
	}

	using names_t = std::vector< std::string >;

	// what the route row of the map loaded offers, by name. its list ends at the first null id.
	inline names_t offered( const recorder_rig_t& rig ) {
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

	// the rig with both, and a folder for the player's files.
	struct panel_rig_t : recorder_rig_t {
		TempFolder     m_folder{ "viewsnaps_panel" };
		std::string    m_base{ base_folder( ) };
		std::string    m_user{ m_folder.file( "viewsnaps/user" ) };
		Ui             m_ui;
		ViewsnapsPanel m_panel;
		ViewsnapsPage  m_page;

		static void set_divider( void*, std::uint32_t, std::uint32_t ) {
		}

		bool install( ) {
			viewsnaps::sources_t sources = rig_sources( *this );
			sources.m_base_folder        = m_base.c_str( );
			sources.m_user_folder        = m_user.c_str( );
			sources.m_set_divider        = set_divider;

			panel_sources_t panel{ };
			panel.m_ui        = &m_ui;
			panel.m_viewsnaps = &m_snaps;

			page_sources_t page{ };
			page.m_ui        = &m_ui;
			page.m_config    = &m_config;
			page.m_viewsnaps = &m_snaps;
			page.m_events    = &m_events;

			return m_snaps.install( sources ) && m_panel.install( panel ) && m_page.install( page );
		}

		// Viewsnaps on, in a map's challenge mode.
		bool start( const char* map ) {
			using values_t             = rig_values_t< accept_command, no_cvar >;
			recorder_rig_t* const self = this;
			if( !m_held.install( m_config, { self, values_t::read, values_t::send } ) )
				return false;

			m_map = map;
			return start_client( );
		}

		// the client starts again, on the same map.
		bool start_again( ) {
			m_page.remove( );
			m_panel.remove( );
			m_snaps.remove( );

			return start_client( );
		}

		bool start_client( ) {
			if( !install( ) )
				return false;

			m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			m_snaps.set_enabled( true );
			load( m_map );

			return true;
		}

		void load( const std::string& map ) {
			m_map = map;
			m_events.dispatch( map_loaded_event_t{ m_map.c_str( ) } );
			m_events.dispatch( level_start_event_t{ m_map.c_str( ), 1 } );
		}

		// New route, then Record snap twice: from straight ahead to this yaw.
		bool new_route( float yaw ) {
			m_pitch = 0.0f;
			m_yaw   = 0.0f;
			if( !m_panel.add( ) || !m_panel.record( ) )
				return false;

			m_yaw = yaw;
			return m_panel.record( );
		}

		// Delete, whose first press only asks.
		bool delete_route( std::size_t row ) {
			return !m_panel.ask_delete( row ) && m_panel.ask_delete( row );
		}

		bool open_row( std::size_t row ) {
			return m_panel.rows( )[ row ].m_open || m_panel.open_route( row );
		}

		// Try snap on a row's first snap arms it, and the card says which way it turns.
		bool tries( std::size_t row, const char* way ) {
			if( !open_row( row ) || !m_panel.try_snap( 0 ) || !m_snaps.armed( ) )
				return false;

			return m_snaps.hint( ).m_move.find( way ) != std::string::npos;
		}

		// the map arms this row's route: the editor and the page say so on that row alone, and the page has a Use on the
		// others that would arm here.
		bool in_use( std::size_t row ) {
			m_page.refresh( );
			const std::vector< const snap_route_t* > set = m_snaps.map_set( );

			for( std::size_t index = 0; index < set.size( ); ++index ) {
				const page_row_t& shown     = m_page.rows( )[ index ];
				const bool        arms      = index == row;
				const bool        arms_here = std::strstr( m_panel.rows( )[ index ].m_summary, "Arms here" ) != nullptr;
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
