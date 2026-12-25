#include "viewsnaps.h"

#include "find_or_add.h"
#include "hud/hud_readouts.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

// which routes each map has, which one it arms, and the player's edits and recordings of them.
namespace p2sr::viewsnaps {
	namespace {
		// what a map's route row shows. Config keeps pointers to it for good and reads the list live, up to its first null
		// id, so it stays where it is and changes in place.
		struct route_row_text_t {
			std::string                m_name;
			std::string                m_label;
			char                       m_first[ 256 ]{ };  // the first choice's id, the row's default
			std::vector< std::string > m_ids;
			std::vector< std::string > m_labels;
			setting_choice_t           m_choices[ max_player_routes + 1 ]{ };
		};

		route_row_text_t& route_row_text( const std::string& map ) {
			static std::map< std::string, route_row_text_t > texts;
			route_row_text_t&                                text = texts[ map ];

			if( text.m_name.empty( ) ) {
				text.m_name  = route_row_prefix + map;
				text.m_label = settings::map_label( map );
			}

			return text;
		}

		// the row offers the routes with these keys from now on; nothing, which hides it, without one.
		void offer( route_row_text_t& text, const std::vector< std::string >& keys, std::vector< std::string > labels ) {
			text.m_ids.clear( );
			for( const std::string& key : keys )
				text.m_ids.push_back( route_choice_id( key ) );

			text.m_labels = std::move( labels );
			if( !text.m_ids.empty( ) )
				copy_text( text.m_first, text.m_ids.front( ) );

			std::fill( std::begin( text.m_choices ), std::end( text.m_choices ), setting_choice_t{ } );

			for( std::size_t index = 0; index < std::min( keys.size( ), max_player_routes ); ++index )
				text.m_choices[ index ] = { text.m_ids[ index ].c_str( ), text.m_labels[ index ].c_str( ) };
		}

		bool contains( const std::vector< std::string >& list, const std::string& text ) {
			return std::find( list.begin( ), list.end( ), text ) != list.end( );
		}

		// two pick keys name the same route, "yours:" and "srconfigs:" aside (pick_matches).
		bool same_pick( const std::string& left, const std::string& right ) {
			return route_choice_id( left ) == route_choice_id( right );
		}

		// the key in a route row's keys that names the same route; the end for none.
		auto find_pick( const std::vector< std::string >& keys, const std::string& key ) {
			return std::find_if( keys.begin( ), keys.end( ),
			                     [ & ]( const std::string& each ) { return same_pick( each, key ); } );
		}

		// takes a map's file out of a list of them. false when it wasn't there.
		template < typename file_t >
		bool drop_file( std::vector< file_t >& files, const std::string& map ) {
			const file_t* const file = find_file( files, map );
			if( !file )
				return false;

			files.erase( files.begin( ) + ( file - files.data( ) ) );
			return true;
		}

		// puts one into such a list, in its map's place.
		template < typename file_t >
		void add_file( std::vector< file_t >& files, file_t file ) {
			const auto place = std::find_if( files.begin( ), files.end( ),
			                                 [ & ]( const file_t& each ) { return each.m_map > file.m_map; } );
			files.insert( place, std::move( file ) );
		}

		// a map's set as a file of the player's own.
		route_file_t own_file( const std::string& map, std::vector< snap_route_t > routes ) {
			route_file_t file;
			file.m_map    = map;
			file.m_routes = std::move( routes );

			for( snap_route_t& route : file.m_routes ) {
				route.m_builtin = false;
				set_file_map( route, map );
			}

			return file;
		}

		// the player's file has this base route already, under the same name and choice.
		bool replaced_by( const std::vector< snap_route_t >& mine, const snap_route_t& base ) {
			for( const snap_route_t& route : mine ) {
				if( route.m_name == base.m_name && route.m_choice == base.m_choice &&
				    route.m_variant == base.m_variant )
					return true;
			}

			return false;
		}

		// an angle rounded to the decimals a readout may have in Run mode.
		float run_readout( float value ) noexcept {
			const double steps = std::pow( 10.0, static_cast< double >( hud::run_readout_decimals ) );

			// adding zero makes a rounded -0 read as 0.
			return static_cast< float >( std::round( value * steps ) / steps + 0.0 );
		}
	}

	// -- the sets --

	void Viewsnaps::read_sets( ) {
		if( m_sources.m_base_folder )
			m_base = read_route_files( m_sources.m_base_folder, true );

		read_user_files( true );
		rebuild( );
	}

	void Viewsnaps::rebuild( ) {
		m_route = nullptr;
		m_routes.clear( );

		for( const route_file_t& file : m_user )
			m_routes.insert( m_routes.end( ), file.m_routes.begin( ), file.m_routes.end( ) );

		// the base set's, for the maps without a set of the player's, each under the name the client has for its map.
		for( const route_file_t& file : m_base ) {
			if( find_file( m_user, file.m_map ) )
				continue;

			const std::string map = known_map( file.m_map );
			for( const snap_route_t& route : file.m_routes ) {
				m_routes.push_back( route );
				set_file_map( m_routes.back( ), map );
			}
		}
	}

	std::vector< snap_route_t > Viewsnaps::set_of( const std::string& map ) const {
		std::vector< snap_route_t > set;

		for( const snap_route_t& route : m_routes ) {
			if( file_map( route ) == map )
				set.push_back( route );
		}

		return set;
	}

	void Viewsnaps::changed_routes( ) {
		// record sets m_recorded after this; every other edit makes it stale.
		m_recorded = -1;
		rebuild( );
		update_route_rows( );
		update_route( );
	}

	void Viewsnaps::tell_changed( ) {
		if( m_changed )
			m_changed( m_changed_context );
	}

	// -- the player's files --

	Viewsnaps::file_state_t Viewsnaps::read_user_file( const std::string& map, bool waits ) {
		route_file_t file;
		std::string  error;
		file.m_map = map;

		const own_file_t    found = read_route_file( m_sources.m_user_folder, file, error, waits );
		const route_file_t* known = find_file( m_user, map );

		// an edit of what can be read would lose the rest.
		if( !file.m_whole )
			error = "a route or a snap in it can't be read";

		// another program holds it: the client keeps the set it knows.
		if( known && found == own_file_t::locked )
			return file_state_t::unread;

		// the set may hold an edit that couldn't be saved: the file is still the one it was made on.
		if( known && error.empty( ) && file.m_text == known->m_text )
			return file_state_t::same;

		// what the client knew of it goes.
		const bool had_routes = drop_file( m_user, map );
		drop_file( m_broken, map );

		if( !error.empty( ) ) {
			add_file( m_broken, { map, error } );
			return had_routes ? file_state_t::changed : file_state_t::unread;
		}

		if( found == own_file_t::missing )
			return had_routes ? file_state_t::changed : file_state_t::same;

		migrate( file );
		keep_file( std::move( file ) );

		return file_state_t::changed;
	}

	void Viewsnaps::read_user_files( bool waits ) {
		if( !m_sources.m_user_folder )
			return;

		// those the client knows may have changed, or be gone.
		std::vector< std::string > maps;

		for( const route_file_t& file : m_user )
			maps.push_back( file.m_map );

		for( const broken_file_t& file : m_broken )
			maps.push_back( file.m_map );

		for( const std::string& map : maps )
			read_user_file( map, waits );

		// the others in the folder are new.
		for( const std::string& map : route_maps( m_sources.m_user_folder ) ) {
			if( !find_file( m_user, map ) && !find_file( m_broken, map ) )
				read_user_file( map, waits );
		}
	}

	void Viewsnaps::read_again( ) {
		if( !m_installed )
			return;

		read_user_files( false );
		changed_routes( );
	}

	// the map's set from now on.
	void Viewsnaps::keep_file( route_file_t file ) {
		drop_file( m_user, file.m_map );
		drop_file( m_broken, file.m_map );
		add_file( m_user, std::move( file ) );
	}

	// why the player's file for a map may not be written or deleted now; null when it may.
	const char* Viewsnaps::why_kept( const std::string& map, bool over_unread ) {
		if( !m_sources.m_user_folder )
			return nullptr;

		const file_state_t state = read_user_file( map, true );
		if( state == file_state_t::changed )
			changed_routes( );

		const bool broken = find_file( m_broken, map ) != nullptr;
		if( state == file_state_t::same || ( broken && over_unread ) )
			return nullptr;

		if( broken || state == file_state_t::unread )
			return "Your file for this map couldn't be read, so it stays as it is.";

		return "Your file for this map has changed and was read again. Try once more.";
	}

	// -- what older versions kept --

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
			if( !contains( maps, file_map( route ) ) )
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

	// a map's set gets these routes before its own (the base set's, the first time). false when its file can't take them.
	bool Viewsnaps::join_set( const std::string& map, std::vector< snap_route_t > routes ) {
		if( why_kept( map ) )
			return false;

		const std::vector< snap_route_t > set = set_of( map );
		routes.insert( routes.end( ), set.begin( ), set.end( ) );

		route_file_t file = own_file( map, std::move( routes ) );
		if( file.m_routes.size( ) > max_player_routes || !write_route_file( m_sources.m_user_folder, file ) )
			return false;

		keep_file( std::move( file ) );
		rebuild( );

		return true;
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

	// -- the route a map arms --

	settings::here_t Viewsnaps::here( std::string* category ) const {
		settings::here_t here;
		bool             challenge{ };
		std::string      words;

		if( m_installed )
			m_sources.m_where( m_sources.m_context, here, challenge, words );

		if( category )
			*category = std::move( words );

		here.m_map = known_map( route_map( here.m_map ) );
		return here;
	}

	// the map as its file spells it: the game may give the name in other letters.
	std::string Viewsnaps::known_map( const std::string& map ) const {
		if( const route_file_t* const file = find_file( m_user, map ) )
			return file->m_map;

		if( const broken_file_t* const file = find_file( m_broken, map ) )
			return file->m_map;

		const route_file_t* const file = find_file( m_base, map );
		return file ? file->m_map : map;
	}

	bool Viewsnaps::holds_here( const snap_route_t& route ) const {
		std::string            category;
		const settings::here_t place = here( &category );

		return route_holds( route, place, category );
	}

	void Viewsnaps::update_route( ) {
		find_route( );
		show( );
		tell_changed( );
	}

	void Viewsnaps::find_route( ) {
		std::string            category;
		const settings::here_t place = here( &category );

		m_map   = place.m_map;
		m_route = route_for( m_routes, place, category, pick_of( m_map ) );
		sync_route_rows( );
	}

	std::string Viewsnaps::pick_of( const std::string& map ) const {
		if( m_picks_setting == invalid_setting )
			return { };

		return picks_get( m_sources.m_config->text( m_picks_setting ), map );
	}

	bool Viewsnaps::pick( const snap_route_t& route ) {
		const settings::here_t place = here( );
		if( !m_installed || place.m_map.empty( ) || !holds_here( route ) )
			return false;

		if( &route == m_route )
			return true;

		set_pick( place.m_map, pick_key( route ) );
		return true;
	}

	bool Viewsnaps::pick_map( const std::string& map, const snap_route_t& route ) {
		if( !m_installed || map.empty( ) )
			return false;

		set_pick( map, pick_key( route ) );
		return true;
	}

	void Viewsnaps::set_pick( const std::string& map, const std::string& key ) {
		write_setting( m_picks_setting, picks_set( m_sources.m_config->text( m_picks_setting ), map, key ) );
		update_route( );

		// a snap armed from the route before is put back.
		if( m_armed >= 0 && !armed_in_route( ) )
			restore( );
	}

	// of several routes with the pick's name, the one that arms here, else the first.
	const snap_route_t* Viewsnaps::picked_route( ) const {
		const std::string map = here( ).m_map;
		const std::string key = pick_of( map );
		if( m_route && pick_matches( *m_route, key ) )
			return m_route;

		for( const snap_route_t& route : m_routes ) {
			if( pick_matches( route, key ) && contains( route.m_places.m_maps, map ) )
				return &route;
		}

		return nullptr;
	}

	void Viewsnaps::drop_lost_pick( ) {
		if( picked_route( ) )
			return;

		const std::string picks = m_sources.m_config->text( m_picks_setting );
		write_setting( m_picks_setting, picks_set( picks, here( ).m_map, "" ) );
	}

	// -- the maps' route rows in Settings --

	// at the start and after each change of the routes: the rows offer what there is now.
	void Viewsnaps::update_route_rows( ) {
		std::vector< std::string > maps;

		for( const route_row_t& row : m_route_rows )
			maps.push_back( row.m_map );

		for( const snap_route_t& route : m_routes ) {
			for( const std::string& map : route.m_places.m_maps ) {
				if( !contains( maps, map ) )
					maps.push_back( map );
			}
		}

		for( const std::string& map : maps )
			update_route_row( map );
	}

	void Viewsnaps::update_route_row( const std::string& map ) {
		std::vector< std::string > keys;
		std::vector< std::string > labels;

		// a choice for each route of the map; those with the same pick key share one.
		for( const snap_route_t& route : m_routes ) {
			const std::string key = pick_key( route );
			if( !contains( route.m_places.m_maps, map ) || find_pick( keys, key ) != keys.end( ) )
				continue;

			// the row is labelled with the map, so each choice is the route's own name.
			keys.push_back( key );
			labels.push_back( route_label( route ) );
		}

		// one route: nothing to choose.
		if( keys.size( ) < 2 )
			keys.clear( );

		// the map has a row: its choices change.
		for( route_row_t& row : m_route_rows ) {
			if( row.m_map != map )
				continue;

			offer( route_row_text( map ), keys, std::move( labels ) );
			row.m_keys = std::move( keys );

			return;
		}

		if( keys.empty( ) )
			return;

		// it gets one.
		route_row_text_t& text = route_row_text( map );
		offer( text, keys, std::move( labels ) );

		setting_info_t info{ };
		info.m_name         = text.m_name.c_str( );
		info.m_owner        = "client";
		info.m_section      = section;
		info.m_label        = text.m_label.c_str( );
		info.m_description  = "Which of this map's viewsnap routes arms.";
		info.m_type         = setting_type_t::choice;
		info.m_default_text = text.m_first;
		info.m_choices      = text.m_choices;
		info.m_choice_count = std::size( text.m_choices );

		const setting_id_t setting = find_or_add( *m_sources.m_config, info );
		if( setting != invalid_setting )
			m_route_rows.push_back( { setting, map, std::move( keys ) } );
	}

	void Viewsnaps::sync_route_rows( ) {
		if( m_picks_setting == invalid_setting )
			return;

		for( const route_row_t& row : m_route_rows ) {
			if( row.m_keys.empty( ) )
				continue;

			std::string key = pick_of( row.m_map );

			// the map loaded has no pick, or one that no route answers to: its row shows the route that arms there.
			const bool lost = key.empty( ) || find_pick( row.m_keys, key ) == row.m_keys.end( );
			if( lost && m_route && file_map( *m_route ) == row.m_map )
				key = pick_key( *m_route );

			// a key no choice answers to shows the first.
			const auto        found = find_pick( row.m_keys, key );
			const std::string id    = route_choice_id( found == row.m_keys.end( ) ? row.m_keys.front( ) : *found );
			if( id != m_sources.m_config->text( row.m_setting ) )
				write_setting( row.m_setting, id );
		}
	}

	void Viewsnaps::pick_from_row( setting_id_t setting ) {
		for( const route_row_t& row : m_route_rows ) {
			if( row.m_setting != setting )
				continue;

			// which route does the row's choice name?
			const std::string id = m_sources.m_config->text( setting );

			for( const std::string& key : row.m_keys ) {
				if( route_choice_id( key ) == id ) {
					set_pick( row.m_map, key );
					return;
				}
			}

			return;
		}
	}

	// -- the map loaded now's set, as the route editor edits it --

	Viewsnaps::set_origin_t Viewsnaps::origin( ) const {
		const std::string map = here( ).m_map;
		if( find_file( m_user, map ) )
			return set_origin_t::user;

		if( find_file( m_broken, map ) )
			return set_origin_t::unread;

		return find_file( m_base, map ) ? set_origin_t::base : set_origin_t::none;
	}

	bool Viewsnaps::base_available( ) const {
		return find_file( m_base, here( ).m_map ) != nullptr;
	}

	std::vector< const snap_route_t* > Viewsnaps::map_set( ) const {
		std::vector< const snap_route_t* > set;
		const std::string                  map = here( ).m_map;

		for( const snap_route_t& route : m_routes ) {
			if( !map.empty( ) && file_map( route ) == map )
				set.push_back( &route );
		}

		return set;
	}

	bool Viewsnaps::save_set( std::vector< snap_route_t > routes, bool over_unread ) {
		const std::string map = here( ).m_map;
		if( !m_installed || map.empty( ) || routes.size( ) > max_player_routes )
			return false;

		for( const snap_route_t& route : routes ) {
			if( route.m_name.empty( ) || route.m_steps.size( ) > max_steps )
				return false;
		}

		// is their file still as the client knows it?
		if( const char* const why = why_kept( map, over_unread ) ) {
			toast( why, true );
			return false;
		}

		// a pick left by a route that is gone isn't meant for a new one of its name.
		const std::string pick = pick_of( map );
		if( std::any_of( routes.begin( ), routes.end( ),
		                 [ & ]( const snap_route_t& route ) { return pick_matches( route, pick ); } ) )
			drop_lost_pick( );

		// a set that can't be written still works until the game closes.
		route_file_t file = own_file( map, std::move( routes ) );

		if( m_sources.m_user_folder && !write_route_file( m_sources.m_user_folder, file ) ) {
			toast( "Your viewsnap routes couldn't be saved.", true );

			if( const route_file_t* const before = find_file( m_user, map ) )
				file.m_text = before->m_text;
		}

		keep_file( std::move( file ) );
		changed_routes( );

		return true;
	}

	bool Viewsnaps::reset_to_base( ) {
		return reset_to_base( here( ).m_map );
	}

	bool Viewsnaps::reset_to_base( const std::string& map ) {
		if( !m_installed || !find_file( m_user, map ) )
			return false;

		if( const char* const why = why_kept( map ) ) {
			toast( why, true );
			return false;
		}

		if( m_sources.m_user_folder && !remove_route_file( m_sources.m_user_folder, map ) ) {
			toast( "Your viewsnap routes for this map couldn't be deleted.", true );
			return false;
		}

		drop_file( m_user, map );
		m_editing = -1;
		changed_routes( );

		return true;
	}

	bool Viewsnaps::make_yours( const std::string& map, std::string& error ) {
		error = "This map's routes couldn't be copied.";

		const route_file_t* const base = find_file( m_base, map );
		if( !m_installed || !m_sources.m_user_folder || !base || find_file( m_user, map ) )
			return false;

		// a file of theirs that can't be read stays.
		if( const char* const why = why_kept( map ) ) {
			error = why;
			return false;
		}

		// the community's routes for the map, as the player's.
		route_file_t file = own_file( base->m_map, base->m_routes );
		if( !write_route_file( m_sources.m_user_folder, file ) ) {
			error = "Your file for this map couldn't be written.";
			return false;
		}

		error.clear( );
		keep_file( std::move( file ) );
		changed_routes( );

		return true;
	}

	// -- Record snap from this view --

	bool Viewsnaps::record( ) {
		if( !m_installed )
			return false;

		// where does the player look?
		float      pitch{ };
		float      yaw{ };
		const bool known = m_sources.m_view && m_sources.m_view( m_sources.m_context, pitch, yaw );

		if( !known || !std::isfinite( pitch ) || !std::isfinite( yaw ) ) {
			toast( "Load a map to record a snap.", false );
			return false;
		}

		// the first press keeps the start.
		if( !m_from_on ) {
			keep_start( pitch, yaw );
			return true;
		}

		// the second adds the step, to the route it belongs to.
		std::vector< snap_route_t > set    = set_of( here( ).m_map );
		const std::int32_t          target = record_target( set );

		if( target < 0 || set[ static_cast< std::size_t >( target ) ].m_steps.size( ) >= max_steps ) {
			toast( target < 0 ? "No room for another route." : "That route has as many snaps as it can take.", true );
			return false;
		}

		snap_route_t& route = set[ static_cast< std::size_t >( target ) ];
		route.m_steps.push_back( recorded_step( m_from.m_pitch, m_from.m_yaw, pitch, yaw ) );

		const std::size_t steps = route.m_steps.size( );
		const std::string text  = "Snap " + std::to_string( steps ) + " added to " + route.m_name + ".";

		// one that can't be added leaves the start as it is, to try again.
		if( !save_set( std::move( set ) ) )
			return false;

		// the panel shows the new snap: it shows again with it marked.
		m_from_on  = false;
		m_editing  = target;
		m_recorded = static_cast< std::int32_t >( steps - 1 );
		tell_changed( );
		toast( text.c_str( ), false );

		return true;
	}

	void Viewsnaps::keep_start( float pitch, float yaw ) {
		m_from    = { clamp_pitch( pitch ), wrap_yaw( yaw ) };
		m_from_on = true;

		const std::string text = "Snap start kept at " + recorded_from_text( ) +
		                         ". Turn to where it lands and press Record snap again.";
		toast( text.c_str( ), false );
		tell_changed( );
	}

	std::string Viewsnaps::recorded_from_text( ) const {
		const bool run_mode = m_sources.m_run_mode && m_sources.m_run_mode( m_sources.m_context );

		const float pitch = run_mode ? run_readout( m_from.m_pitch ) : m_from.m_pitch;
		const float yaw   = run_mode ? run_readout( m_from.m_yaw ) : m_from.m_yaw;

		return format_decimal( pitch ) + "\xC2\xB0, " + format_decimal( yaw ) + "\xC2\xB0";
	}

	std::int32_t Viewsnaps::record_target( std::vector< snap_route_t >& set ) const {
		// the route being edited, while it is for here.
		const bool editing = m_editing >= 0 && static_cast< std::size_t >( m_editing ) < set.size( );
		if( editing && holds_here( set[ static_cast< std::size_t >( m_editing ) ] ) )
			return m_editing;

		// else the first of the player's own set that is. the base set's are left alone.
		if( origin( ) == set_origin_t::user ) {
			for( std::size_t index = 0; index < set.size( ); ++index ) {
				if( holds_here( set[ index ] ) )
					return static_cast< std::int32_t >( index );
			}
		}

		// else a new one, while there is room.
		if( set.size( ) >= max_player_routes )
			return -1;

		snap_route_t route;
		route.m_name = free_route_name( set );
		route.m_places.m_maps.push_back( here( ).m_map );
		set.push_back( std::move( route ) );

		return static_cast< std::int32_t >( set.size( ) - 1 );
	}
}
