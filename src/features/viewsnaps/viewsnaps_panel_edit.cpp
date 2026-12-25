#include "viewsnaps_panel.h"

#include "text.h"

#include <cmath>
#include <string>
#include <utility>

// the route editor's edits: its routes, the open one's steps, recording, and Share.
namespace p2sr::viewsnaps {
	// -- the list --

	bool ViewsnapsPanel::open_route( std::size_t row ) {
		if( row >= m_count )
			return false;

		set_open( m_rows[ row ].m_open ? -1 : static_cast< std::int32_t >( row ) );
		m_confirm   = -1;
		m_note[ 0 ] = '\0';
		refresh( );

		return true;
	}

	bool ViewsnapsPanel::save( std::vector< snap_route_t > routes ) {
		if( m_previewing )
			return false;

		m_note[ 0 ] = '\0';

		if( !m_sources.m_viewsnaps->save_set( std::move( routes ) ) )
			return refuse( m_in_map ? "That change couldn't be kept." : "Load a map to edit its routes." );

		return true;
	}

	bool ViewsnapsPanel::refuse( const char* why ) {
		copy_text( m_note, why );
		refresh( );

		return false;
	}

	bool ViewsnapsPanel::ask_delete( std::size_t row ) {
		std::vector< snap_route_t > routes = set( );
		if( row >= routes.size( ) || m_previewing )
			return false;

		// the first press asks.
		const auto index = static_cast< std::int32_t >( row );
		if( m_confirm != index ) {
			m_confirm = index;
			m_sources.m_ui->dirty( m_model, "confirm" );

			return false;
		}

		m_confirm = -1;

		// which route is open, and is this the one picked for the map?
		Viewsnaps&         snaps  = *m_sources.m_viewsnaps;
		const std::int32_t open   = m_open_index;
		const bool         picked = snaps.picked_route( ) == snaps.map_set( )[ row ];

		routes.erase( routes.begin( ) + static_cast< std::ptrdiff_t >( row ) );
		if( !save( std::move( routes ) ) )
			return false;

		// its pick goes with it.
		if( picked )
			snaps.drop_lost_pick( );

		// the open route stays open in its new place.
		if( open == index )
			set_open( -1 );
		else if( open > index )
			set_open( open - 1 );

		refresh( );
		return true;
	}

	void ViewsnapsPanel::cancel_delete( ) {
		m_confirm       = -1;
		m_confirm_reset = false;

		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	bool ViewsnapsPanel::ask_reset( ) {
		if( !m_user_set )
			return false;

		// the first press asks.
		if( !m_confirm_reset ) {
			m_confirm_reset = true;
			m_sources.m_ui->dirty( m_model, "confirm_reset" );

			return false;
		}

		m_confirm_reset = false;
		set_open( -1 );
		const bool done = m_sources.m_viewsnaps->reset_to_base( );
		refresh( );

		return done;
	}

	bool ViewsnapsPanel::add( ) {
		std::vector< snap_route_t > routes = set( );
		if( !m_in_map )
			return refuse( "Load a map to make a route for it." );

		if( m_previewing || routes.size( ) >= max_player_routes )
			return refuse( "This map has as many routes as the client keeps: delete one first." );

		// a new route without snaps, open at the end of the list.
		snap_route_t route;
		route.m_name = free_route_name( routes );
		route.m_places.m_maps.push_back( m_sources.m_viewsnaps->here( ).m_map );
		routes.push_back( std::move( route ) );

		const auto last = static_cast< std::int32_t >( routes.size( ) - 1 );
		if( !save( std::move( routes ) ) )
			return false;

		set_open( last );
		refresh( );

		return true;
	}

	// -- the open route --

	const snap_route_t* ViewsnapsPanel::editable_route( std::size_t step ) const {
		const snap_route_t* open = open_route_of( );
		return open && !m_previewing && step < open->m_steps.size( ) ? open : nullptr;
	}

	// the open route as edited, in its place in the set.
	bool ViewsnapsPanel::edit( const snap_route_t& route ) {
		std::vector< snap_route_t > routes                   = set( );
		routes[ static_cast< std::size_t >( m_open_index ) ] = route;

		return save( std::move( routes ) );
	}

	bool ViewsnapsPanel::rename( const char* name ) {
		const snap_route_t* open = open_route_of( );
		if( !open || m_previewing )
			return false;

		// the name, without the spaces after it.
		snap_route_t route = *open;
		route.m_name       = name ? name : "";
		route.m_name.erase( route.m_name.find_last_not_of( ' ' ) + 1 );

		if( route.m_name.empty( ) )
			return refuse( "A route needs a name." );

		// the map's pick goes by a name: the new one may not be another picked route's, wherever that one is for.
		Viewsnaps&                snaps       = *m_sources.m_viewsnaps;
		const snap_route_t* const picked      = snaps.picked_route( );
		const std::string         pick        = picked ? pick_key( *picked ) : std::string{ };
		const bool                gets_picked = pick_matches( route, pick ) && !pick_matches( *open, pick );

		if( gets_picked || route_name_taken( set( ), static_cast< std::size_t >( m_open_index ), route.m_name ) )
			return refuse( "Another route has that name." );

		// the map's route stays the map's route.
		const bool ours = picked == open;
		if( !edit( route ) )
			return false;

		if( ours )
			snaps.pick_map( m_shown_map, route );

		return true;
	}

	bool ViewsnapsPanel::field( std::size_t step, field_t which, const char* text ) {
		const snap_route_t* open = editable_route( step );
		if( !open )
			return false;

		snap_route_t route = *open;
		snap_step_t& each  = route.m_steps[ step ];

		if( which == field_t::hint ) {
			each.m_hint = text ? text : "";
			return edit( route );
		}

		// the other fields are angles.
		double value{ };
		if( !text || !parse_decimal( typed_number( text ), value ) || !std::isfinite( value ) )
			return refuse( "An angle is a number of degrees, like 89 or -12.5." );

		switch( which ) {
		case field_t::from_pitch:
			each.m_from_pitch = clamp_pitch( static_cast< float >( value ) );
			break;
		case field_t::from_yaw:
			each.m_from_yaw = wrap_yaw( value );
			break;
		case field_t::to_pitch:
			each.m_to_pitch = clamp_pitch( static_cast< float >( value ) );
			break;
		default:
			each.m_to_yaw = wrap_yaw( value );
			break;
		}

		return edit( route );
	}

	bool ViewsnapsPanel::set_kind( std::size_t step, snap_kind_t kind ) {
		const snap_route_t* open = editable_route( step );
		if( !open || !kind_pickable( kind ) )
			return false;

		// srconfigs' turn and set sensitivity steps keep their values: they stay as they are.
		snap_route_t route = *open;
		snap_kind_t& now   = route.m_steps[ step ].m_kind;
		if( !kind_pickable( now ) )
			return false;

		if( now == kind )
			return true;

		now = kind;
		return edit( route );
	}

	bool ViewsnapsPanel::set_lock( std::size_t step, axis_lock_t lock ) {
		const snap_route_t* open = editable_route( step );
		if( !open || !kind_locks( open->m_steps[ step ].m_kind ) )
			return false;

		if( open->m_steps[ step ].m_lock == lock )
			return true;

		snap_route_t route           = *open;
		route.m_steps[ step ].m_lock = lock;

		return edit( route );
	}

	bool ViewsnapsPanel::move_up( std::size_t step ) {
		return move_step( step, -1 );
	}

	bool ViewsnapsPanel::move_down( std::size_t step ) {
		return move_step( step, 1 );
	}

	bool ViewsnapsPanel::move_step( std::size_t step, int places ) {
		const snap_route_t* open = editable_route( step );
		if( !open )
			return false;

		// past either end there is no place: before the first the number wraps to a huge one.
		const std::size_t to = step + static_cast< std::size_t >( places );
		if( to >= open->m_steps.size( ) )
			return false;

		snap_route_t route = *open;
		std::swap( route.m_steps[ step ], route.m_steps[ to ] );

		return edit( route );
	}

	bool ViewsnapsPanel::remove_step( std::size_t step ) {
		const snap_route_t* open = editable_route( step );
		if( !open )
			return false;

		snap_route_t route = *open;
		route.m_steps.erase( route.m_steps.begin( ) + static_cast< std::ptrdiff_t >( step ) );

		return edit( route );
	}

	bool ViewsnapsPanel::record( ) {
		m_note[ 0 ] = '\0';

		// the step goes to the route Record picks, which refresh then opens.
		const bool done = m_sources.m_viewsnaps->record( );
		refresh( );

		return done;
	}

	bool ViewsnapsPanel::try_snap( std::size_t step ) {
		const snap_route_t* open = open_route_of( );
		if( !open || step >= open->m_steps.size( ) || !m_sources.m_viewsnaps->try_step( *open, step ) ) {
			refresh( );
			return false;
		}

		close( );
		return true;
	}

	// -- the Share panel --

	void ViewsnapsPanel::share_name( std::string& name ) {
		name = settings::map_label( m_sources.m_viewsnaps->here( ).m_map ) + " viewsnaps";
	}

	bool ViewsnapsPanel::share_export( const std::string&, std::string& payload, std::string& error ) {
		const std::vector< snap_route_t > routes = set( );
		if( routes.empty( ) ) {
			error = m_in_map ? "This map has no routes to share yet." : "Load a map to share its routes.";
			return false;
		}

		payload = route_file_text( routes, { } );
		return true;
	}

	bool ViewsnapsPanel::share_preview( const std::string& payload, std::string&, std::string& summary,
	                                    std::string& error ) {
		const std::string map = m_sources.m_viewsnaps->here( ).m_map;
		if( map.empty( ) ) {
			error = "Load the map these routes are for to import them.";
			return false;
		}

		std::vector< snap_route_t > routes;

		if( !parse_route_file( payload, routes ) || routes.empty( ) ) {
			error = "These viewsnap routes can't be read.";
			return false;
		}

		// are they all for this map?
		const std::string label = settings::map_label( map );
		std::size_t       snaps{ };

		for( const snap_route_t& route : routes ) {
			if( !equal_without_case( file_map( route ), map.c_str( ) ) ) {
				error = "These routes are for " + settings::map_label( file_map( route ) ) + ", not " + label +
				        ". Load that map to import them.";

				return false;
			}

			snaps += route.m_steps.size( );
		}

		// what they are, and what they replace: their file as it is now.
		m_sources.m_viewsnaps->read_again( );
		m_preview_said = import_says( );

		const std::size_t count = routes.size( );

		summary = std::to_string( count ) + ( count == 1 ? " route, " : " routes, " ) + snaps_text( snaps ) + " for " +
		          label + ". " + m_preview_said;

		// show them in the list until the player keeps or drops them.
		m_preview    = std::move( routes );
		m_previewing = true;
		set_open( -1 );
		refresh( );

		return true;
	}

	const char* ViewsnapsPanel::import_says( ) const {
		const Viewsnaps& snaps = *m_sources.m_viewsnaps;
		if( snaps.origin( ) == Viewsnaps::set_origin_t::unread )
			return "Import replaces your file for this map, which can't be read.";

		if( snaps.origin( ) == Viewsnaps::set_origin_t::user && !snaps.map_set( ).empty( ) )
			return "Import replaces your own routes for this map.";

		return "Import saves them as your own routes for this map.";
	}

	bool ViewsnapsPanel::share_keep( const std::string&, std::string& error ) {
		// it may do only what the player read.
		Viewsnaps& snaps       = *m_sources.m_viewsnaps;
		const bool as_said     = m_preview_said == import_says( );
		const bool over_unread = snaps.origin( ) == Viewsnaps::set_origin_t::unread;

		// nothing is kept: the routes go, so a second press doesn't either.
		if( !as_said || !snaps.save_set( m_preview, over_unread ) ) {
			m_share.open( share::panel_mode_t::importing );
			error = "These routes weren't imported. Load them again.";

			return false;
		}

		share_drop( );
		return true;
	}

	void ViewsnapsPanel::share_drop( ) {
		m_preview.clear( );
		m_previewing = false;
		refresh( );
	}
}
