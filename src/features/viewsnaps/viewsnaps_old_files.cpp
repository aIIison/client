#include "viewsnaps.h"

#include "find_or_add.h"
#include "text.h"

// what older versions kept of the routes, brought into the maps' files and the picks once.
namespace p2sr::viewsnaps {
	namespace {
		// the player's file has this base route already, under the same name and choice.
		bool replaced_by( const std::vector< snap_route_t >& mine, const snap_route_t& base ) {
			for( const snap_route_t& route : mine ) {
				if( route.m_name == base.m_name && route.m_choice == base.m_choice &&
				    route.m_variant == base.m_variant )
					return true;
			}

			return false;
		}
	}

	void Viewsnaps::migrate( route_file_t& file ) {
		if( file.m_version >= file_version )
			return;

		// a version 1 file sat beside the base routes: those it didn't replace join it once, after its own, so the map
		// keeps every route it had.
		const route_file_t* const base = find_file( m_base, file.m_map );

		if( base && file.m_version < 2 ) {
			for( const snap_route_t& route : base->m_routes ) {
				if( replaced_by( file.m_routes, route ) || file.m_routes.size( ) >= max_player_routes )
					continue;

				file.m_routes.push_back( route );
				file.m_routes.back( ).m_builtin = false;
			}
		}

		// written again in this version's format.
		write_route_file( m_sources.m_user_folder, file );
	}

	void Viewsnaps::move_config_routes( ) {
		if( m_routes_setting == invalid_setting || !m_sources.m_user_folder )
			return;

		const std::vector< snap_route_t > moved = parse_routes( m_sources.m_config->text( m_routes_setting ) );
		if( moved.empty( ) )
			return;

		// which maps are they for?
		std::vector< std::string > maps;

		for( const snap_route_t& route : moved ) {
			if( !listed( maps, file_map( route ) ) )
				maps.push_back( file_map( route ) );
		}

		// those that can't join their map's file wait in the setting for the next start.
		std::vector< snap_route_t > left;

		for( const std::string& map : maps ) {
			std::vector< snap_route_t > routes;

			for( const snap_route_t& route : moved ) {
				if( file_map( route ) == map )
					routes.push_back( route );
			}

			if( !join_set( known_map( map ), routes ) )
				left.insert( left.end( ), routes.begin( ), routes.end( ) );
		}

		write_setting( m_routes_setting, routes_text( left ) );
		changed_routes( );
	}

	void Viewsnaps::migrate_choices( ) {
		for( const char* name : retired_choice_settings ) {
			const setting_id_t setting = find_or_add(
			    *m_sources.m_config, { name, "client", section, "Retired viewsnap route choice", "",
			                           setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

			const std::string value = setting != invalid_setting ? m_sources.m_config->text( setting ) : "";
			if( value.empty( ) )
				continue;

			// it becomes the pick of each map with a route of that choice and variant, unless the map
			// has a pick.
			std::string picks = m_sources.m_config->text( m_picks_setting );

			for( const snap_route_t& route : m_routes ) {
				const bool chosen = route.m_choice == name &&
				                    equal_without_case( route.m_variant.c_str( ), value.c_str( ) );
				if( chosen && picks_get( picks, file_map( route ) ).empty( ) )
					picks = picks_set( picks, file_map( route ), pick_key( route ) );
			}

			write_setting( m_picks_setting, picks );
			write_setting( setting, "" );
		}
	}
}
