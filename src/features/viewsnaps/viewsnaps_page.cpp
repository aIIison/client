#include "viewsnaps_page.h"

#include "screen_input.h"
#include "settings/row_places.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

namespace p2sr::viewsnaps {
	namespace {
		constexpr std::int32_t this_map{ 0 };
		constexpr std::int32_t other_maps{ 1 };
		constexpr const char*  degree{ "\xC2\xB0" };
		constexpr const char*  dot{ " \xC2\xB7 " };

		const ui_field_t route_fields[]{
		    { "index", ui_value_t::integer, offsetof( route_row_t, m_index ), 0 },
		    { "builtin", ui_value_t::toggle, offsetof( route_row_t, m_builtin ), 0 },
		    { "here", ui_value_t::toggle, offsetof( route_row_t, m_here ), 0 },
		    { "open", ui_value_t::toggle, offsetof( route_row_t, m_open ), 0 },
		    { "name", ui_value_t::text, offsetof( route_row_t, m_name ), sizeof( route_row_t::m_name ) },
		    { "where", ui_value_t::text, offsetof( route_row_t, m_where ), sizeof( route_row_t::m_where ) },
		    { "summary", ui_value_t::text, offsetof( route_row_t, m_summary ), sizeof( route_row_t::m_summary ) },
		};

		const ui_field_t step_fields[]{
		    { "index", ui_value_t::integer, offsetof( step_row_t, m_index ), 0 },
		    { "kind", ui_value_t::integer, offsetof( step_row_t, m_kind ), 0 },
		    { "angles", ui_value_t::toggle, offsetof( step_row_t, m_angles ), 0 },
		    { "first", ui_value_t::toggle, offsetof( step_row_t, m_first ), 0 },
		    { "last", ui_value_t::toggle, offsetof( step_row_t, m_last ), 0 },
		    { "label", ui_value_t::text, offsetof( step_row_t, m_label ), sizeof( step_row_t::m_label ) },
		    { "kind_label", ui_value_t::text, offsetof( step_row_t, m_kind_label ), sizeof( step_row_t::m_kind_label ) },
		    { "move", ui_value_t::text, offsetof( step_row_t, m_move ), sizeof( step_row_t::m_move ) },
		    { "detail", ui_value_t::text, offsetof( step_row_t, m_detail ), sizeof( step_row_t::m_detail ) },
		    { "hint", ui_value_t::text, offsetof( step_row_t, m_hint ), sizeof( step_row_t::m_hint ) },
		    { "from_pitch", ui_value_t::text, offsetof( step_row_t, m_from_pitch ), sizeof( step_row_t::m_from_pitch ) },
		    { "from_yaw", ui_value_t::text, offsetof( step_row_t, m_from_yaw ), sizeof( step_row_t::m_from_yaw ) },
		    { "to_pitch", ui_value_t::text, offsetof( step_row_t, m_to_pitch ), sizeof( step_row_t::m_to_pitch ) },
		    { "to_yaw", ui_value_t::text, offsetof( step_row_t, m_to_yaw ), sizeof( step_row_t::m_to_yaw ) },
		    { "divider", ui_value_t::text, offsetof( step_row_t, m_divider ), sizeof( step_row_t::m_divider ) },
		    { "hint_text", ui_value_t::text, offsetof( step_row_t, m_hint_text ), sizeof( step_row_t::m_hint_text ) },
		};

		bool row_event( const char* const* arguments, std::size_t count, std::size_t& index, std::size_t at = 0 ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value, at ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}

		ViewsnapsPage& page_of( void* context ) noexcept {
			return *static_cast< ViewsnapsPage* >( context );
		}

		std::string angle( float value ) {
			return format_decimal( value ) + degree;
		}

		// a choice's label as its row names it ("Hard"); the value itself for one it doesn't.
		std::string variant_label( const snap_route_t& route ) {
			const setting_info_t* infos = rows( );
			for( std::size_t row = 0; row < row_count; ++row ) {
				if( !equal_without_case( infos[ row ].m_name, route.m_choice.c_str( ) ) )
					continue;
				for( std::size_t choice = 0; choice < infos[ row ].m_choice_count; ++choice ) {
					if( equal_without_case( infos[ row ].m_choices[ choice ].m_id, route.m_variant.c_str( ) ) )
						return infos[ row ].m_choices[ choice ].m_label;
				}
			}

			return route.m_variant;
		}

		// srconfigs' categories as the client names where the player is.
		const char* category_label( const std::string& category ) noexcept {
			constexpr const char* names[][ 2 ]{
			    { "sp_cm", "single player CM" },
			    { "coop_cm", "coop CM" },
			    { "solocoop", "Solo Co-op" },
			    { "amc", "coop" },
			    { "fullgame", "fullgame" },
			};
			for( const auto& name : names ) {
				if( category == name[ 0 ] )
					return name[ 1 ];
			}

			return category.c_str( );
		}

		// "Challenge mode · Column Blocker · Hard · Not in Solo Co-op".
		std::string where_of( const snap_route_t& route ) {
			std::string where = settings::place_label( route.m_places );
			if( !route.m_choice.empty( ) )
				where += dot + variant_label( route );
			if( !route.m_category.empty( ) )
				where += std::string{ dot } + ( route.m_not_category ? "Not in " : "Only in " ) + category_label( route.m_category );
			return where;
		}

		std::string snaps_text( std::size_t count ) {
			return count == 0 ? "No snaps yet" : std::to_string( count ) + ( count == 1 ? " snap" : " snaps" );
		}
	}

	ViewsnapsPage::~ViewsnapsPage( ) {
		remove( );
	}

	bool ViewsnapsPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_viewsnaps )
			return false;

		m_sources = sources;
		m_rows.assign( max_rows, route_row_t{ } );
		m_where.assign( max_rows, where_t{ } );
		m_steps.assign( max_steps, step_row_t{ } );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "routes", route_fields, std::size( route_fields ), m_rows.data( ), sizeof( route_row_t ), &m_count ) &&
		             ui.bind_list( m_model, "steps", step_fields, std::size( step_fields ), m_steps.data( ), sizeof( step_row_t ), &m_step_count ) &&
		             ui.bind_integer( m_model, "confirm", &m_confirm ) && ui.bind_integer( m_model, "here_count", &m_here_count ) &&
		             ui.bind_integer( m_model, "other_count", &m_other_count ) && ui.bind_toggle( m_model, "editable", &m_editable ) &&
		             ui.bind_toggle( m_model, "may_record", &m_may_record ) && ui.bind_toggle( m_model, "recording", &m_recording ) &&
		             ui.bind_toggle( m_model, "in_map", &m_in_map ) && ui.bind_text( m_model, "name", m_name, sizeof( m_name ) ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) && ui.bind_text( m_model, "map", m_map, sizeof( m_map ) ) &&
		             ui.bind_text( m_model, "record_note", m_record, sizeof( m_record ) ) && ui.bind_text( m_model, "note", m_note, sizeof( m_note ) );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "open", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t row{ };
			if( row_event( arguments, count, row ) )
				page_of( context ).open_route( row );
		} );
		event( "copy", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t row{ };
			if( row_event( arguments, count, row ) )
				page_of( context ).copy( row );
		} );
		event( "delete", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t row{ };
			if( row_event( arguments, count, row ) )
				page_of( context ).ask_delete( row );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).cancel_delete( );
		} );
		event( "add", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).add( );
		} );
		event( "rename", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).rename( text_argument( arguments, count ) );
		} );
		event( "field", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t  step{ };
			std::int32_t which{ };
			if( row_event( arguments, count, step ) && argument_number( arguments, count, which, 1 ) && which >= 0 && which <= static_cast< std::int32_t >( field_t::hint ) )
				page_of( context ).field( step, static_cast< field_t >( which ), text_argument( arguments, count, 2 ) );
		} );
		event( "kind", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t step{ };
			if( row_event( arguments, count, step ) )
				page_of( context ).cycle_kind( step );
		} );
		event( "up", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t step{ };
			if( row_event( arguments, count, step ) )
				page_of( context ).move_step( step, -1 );
		} );
		event( "down", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t step{ };
			if( row_event( arguments, count, step ) )
				page_of( context ).move_step( step, 1 );
		} );
		event( "remove", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t step{ };
			if( row_event( arguments, count, step ) )
				page_of( context ).remove_step( step );
		} );
		event( "record", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).record( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				page_of( context ).key( key );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).close( );
		} );
		// the routes and the map, as they are when the page shows.
		event( "opened", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).refresh( );
		} );

		// the page sits in Settings' navigation and search; the search finds
		// New route, Record snap from this view and each route by its name.
		if( settings::SettingsScreen* settings = sources.m_settings ) {
			bound = bound && settings->bind_navigation( m_model ) && settings->bind_search( m_model ) && settings->add_page( page_id, title, screen_id ) &&
			        settings->set_page_sections( page_id, section_count );

			settings::search_source_t search{ };
			search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
				const ViewsnapsPage& page = page_of( context );
				add( sink, { "New route", "Makes your own viewsnap route for the map loaded.", "This map", "viewsnap route", this_map, -1 } );
				add( sink, { "Record snap from this view", "In Practice mode, adds a snap to your route from two views: press once where it starts, once where it lands.", "This map",
				             "viewsnap record", this_map, -1 } );
				for( std::size_t index = 0; index < page.m_count; ++index )
					add( sink, { page.m_rows[ index ].m_name, page.m_rows[ index ].m_where, page.m_rows[ index ].m_here ? "This map" : "Every route", "viewsnap",
					             page.m_rows[ index ].m_here ? this_map : other_maps, static_cast< std::int32_t >( index ) } );
			};
			search.m_show = []( void* context, std::int32_t subsection, std::int32_t item ) {
				ViewsnapsPage&     page  = page_of( context );
				const std::int32_t index = page.page_index( );
				if( index < 0 || !page.m_sources.m_settings->show( index, subsection ) )
					return false;
				if( item >= 0 && !page.m_rows[ static_cast< std::size_t >( item ) ].m_open )
					page.open_route( static_cast< std::size_t >( item ) );
				return true;
			};
			search.m_context = this;
			bound            = bound && settings->add_search_source( page_id, search );
		}

		sources.m_viewsnaps->set_changed( []( void* context ) { page_of( context ).refresh( ); }, this );
		bound = bound && ui.add_screen( screen_id, document );
		refresh( );
		return bound;
	}

	void ViewsnapsPage::remove( ) {
		if( m_model != invalid_model ) {
			m_sources.m_viewsnaps->set_changed( nullptr, nullptr );
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model      = invalid_model;
		m_count      = 0;
		m_open_index = -1;
	}

	void ViewsnapsPage::refresh( ) {
		publish( );
	}

	const snap_route_t* ViewsnapsPage::open_route_of( ) const noexcept {
		if( m_open_index < 0 )
			return nullptr;

		const Viewsnaps&                   snaps  = *m_sources.m_viewsnaps;
		const std::vector< snap_route_t >& routes = m_open_builtin ? snaps.builtin_routes( ) : snaps.player_routes( );
		return static_cast< std::size_t >( m_open_index ) < routes.size( ) ? &routes[ static_cast< std::size_t >( m_open_index ) ] : nullptr;
	}

	void ViewsnapsPage::publish( ) {
		if( m_model == invalid_model )
			return;

		Viewsnaps&             snaps = *m_sources.m_viewsnaps;
		const settings::here_t here  = snaps.here( );
		const snap_route_t*    arms  = snaps.route( );
		// Record snap from this view added to another route of the player's: it opens.
		const std::int32_t editing = snaps.editing( );
		if( editing >= 0 && ( m_open_builtin || m_open_index != editing ) ) {
			m_open_builtin = false;
			m_open_index   = editing;
		}
		if( !open_route_of( ) )
			set_open( false, -1 );

		// the routes for here first, the player's before srconfigs', then the rest.
		m_count       = 0;
		m_here_count  = 0;
		m_other_count = 0;
		for( const bool want_here : { true, false } ) {
			for( const bool builtin : { false, true } ) {
				const std::vector< snap_route_t >& routes = builtin ? snaps.builtin_routes( ) : snaps.player_routes( );
				for( std::size_t index = 0; index < routes.size( ) && m_count < max_rows; ++index ) {
					const snap_route_t& route = routes[ index ];
					if( snaps.holds_here( route ) != want_here )
						continue;

					route_row_t& row = m_rows[ m_count ];
					row              = { };
					row.m_index      = static_cast< std::int32_t >( m_count );
					row.m_builtin    = builtin;
					row.m_here       = want_here;
					row.m_open       = m_open_index == static_cast< std::int32_t >( index ) && m_open_builtin == builtin;
					copy_text( row.m_name, route.m_name.empty( ) ? "Route" : route.m_name.c_str( ) );
					copy_text( row.m_where, where_of( route ) );
					std::string summary = snaps_text( route.m_steps.size( ) );
					if( &route == arms )
						summary += dot + std::string{ "Arms here" };
					summary += builtin ? dot + std::string{ "From srconfigs" } : dot + std::string{ "Yours" };
					copy_text( row.m_summary, summary );
					m_where[ m_count ] = { builtin, index };
					++( want_here ? m_here_count : m_other_count );
					++m_count;
				}
			}
		}
		if( m_confirm >= static_cast< std::int32_t >( m_count ) )
			m_confirm = -1;

		const std::size_t yours = snaps.player_routes( ).size( );
		std::snprintf( m_status, sizeof( m_status ), "%zu built in \xC2\xB7 %zu yours", snaps.builtin_routes( ).size( ), yours );
		m_in_map = !here.m_map.empty( );
		copy_text( m_map, m_in_map ? "No routes for " + settings::map_label( here.m_map ) + " yet. Press New route, or Record snap to start one."
		                           : std::string{ "Load a map to see its routes here." } );

		// what Record snap from this view does next.
		m_may_record = snaps.may_record( );
		m_recording  = snaps.recording( );
		if( !m_may_record )
			copy_text( m_record, "Record snap from this view works in Practice mode." );
		else if( !m_in_map )
			copy_text( m_record, "Load a map, then record a snap from where you stand." );
		else if( m_recording )
			copy_text( m_record, "Start kept at " + angle( snaps.recorded_from( ).m_pitch ) + ", " + angle( snaps.recorded_from( ).m_yaw ) +
			                         ". Turn to where the snap lands and press Record snap again." );
		else
			copy_text( m_record, "Look where the snap starts (straight up or down, or along a known yaw) and press Record snap, then again where it lands." );

		const snap_route_t* route = open_route_of( );
		m_editable                = route && !m_open_builtin;
		copy_text( m_name, route ? route->m_name : std::string{ } );
		if( route )
			publish_steps( *route, m_editable );
		else
			m_step_count = 0;
		m_sources.m_ui->dirty_all( m_model );
	}

	void ViewsnapsPage::publish_steps( const snap_route_t& route, bool editable ) {
		m_step_count = 0;
		for( std::size_t index = 0; index < route.m_steps.size( ) && index < m_steps.size( ); ++index ) {
			const snap_step_t& step = route.m_steps[ index ];
			step_row_t&        row  = m_steps[ index ];
			row                     = { };
			row.m_index             = static_cast< std::int32_t >( index );
			row.m_kind              = static_cast< std::int32_t >( step.m_kind );
			row.m_angles            = editable && step.m_kind != snap_kind_t::turn && step.m_kind != snap_kind_t::fixed;
			row.m_first             = index == 0;
			row.m_last              = index + 1 == route.m_steps.size( );
			copy_text( row.m_label, "Snap " + std::to_string( index + 1 ) );
			copy_text( row.m_kind_label, kind_label( step.m_kind ) );

			std::string move;
			switch( step.m_kind ) {
			case snap_kind_t::full:
				move = "From " + angle( step.m_from_pitch ) + ", " + angle( step.m_from_yaw ) + " to " + angle( step.m_to_pitch ) + ", " + angle( step.m_to_yaw );
				break;
			case snap_kind_t::pitch_only:
				move = "Pitch from " + angle( step.m_from_pitch ) + " to " + angle( step.m_to_pitch );
				break;
			case snap_kind_t::yaw_only:
				move = "Yaw from " + angle( step.m_from_yaw ) + " to " + angle( step.m_to_yaw );
				break;
			case snap_kind_t::turn:
				move = step.m_turn > 0.0f ? "Turns " + angle( step.m_turn ) + " of yaw per count, pitch held" : "Turns at your own yaw per count, pitch held";
				break;
			case snap_kind_t::fixed:
				move = "Sensitivity " + format_decimal( step.m_to_pitch ) + ", m_yaw " + format_decimal( step.m_to_yaw );
				break;
			}
			copy_text( row.m_move, move );

			std::string detail = step.m_divider ? "Count divider " + std::to_string( step.m_divider ) : std::string{ "The Count divider row's" };
			if( step.m_mini > 0.0f )
				detail += dot + std::string{ "at most " } + angle( step.m_mini ) + " of pitch per count";
			copy_text( row.m_detail, detail );
			copy_text( row.m_hint, player_hint( step.m_hint.empty( ) ? direction_hint( step ) : step.m_hint ) );

			copy_text( row.m_from_pitch, format_decimal( step.m_from_pitch ) );
			copy_text( row.m_from_yaw, format_decimal( step.m_from_yaw ) );
			copy_text( row.m_to_pitch, format_decimal( step.m_to_pitch ) );
			copy_text( row.m_to_yaw, format_decimal( step.m_to_yaw ) );
			copy_text( row.m_divider, step.m_divider ? std::to_string( step.m_divider ) : std::string{ } );
			copy_text( row.m_hint_text, step.m_hint );
			++m_step_count;
		}
	}

	bool ViewsnapsPage::open_route( std::size_t row ) {
		if( row >= m_count )
			return false;

		const where_t& where = m_where[ row ];
		set_open( where.m_builtin, m_rows[ row ].m_open ? -1 : static_cast< std::int32_t >( where.m_index ) );
		m_confirm   = -1;
		m_note[ 0 ] = '\0';
		publish( );
		return true;
	}

	bool ViewsnapsPage::copy( std::size_t row ) {
		if( row >= m_count || !m_where[ row ].m_builtin )
			return false;

		const std::int32_t index = m_sources.m_viewsnaps->copy_route( m_where[ row ].m_index );
		if( index < 0 ) {
			copy_text( m_note, "You have as many routes as the client keeps: delete one first." );
			publish( );
			return false;
		}
		set_open( false, index );
		m_note[ 0 ] = '\0';
		publish( );
		return true;
	}

	bool ViewsnapsPage::ask_delete( std::size_t row ) {
		if( row >= m_count || m_where[ row ].m_builtin )
			return false;

		if( m_confirm != static_cast< std::int32_t >( row ) ) {
			m_confirm = static_cast< std::int32_t >( row );
			m_sources.m_ui->dirty( m_model, "confirm" );
			return false;
		}
		m_confirm = -1;
		// the route's editor follows the deletion, as Record's route does (Viewsnaps::delete_route).
		if( !m_open_builtin && m_open_index == static_cast< std::int32_t >( m_where[ row ].m_index ) )
			m_open_index = -1;
		else if( !m_open_builtin && m_open_index > static_cast< std::int32_t >( m_where[ row ].m_index ) )
			--m_open_index;
		return m_sources.m_viewsnaps->delete_route( m_where[ row ].m_index );
	}

	void ViewsnapsPage::cancel_delete( ) {
		m_confirm = -1;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "confirm" );
	}

	bool ViewsnapsPage::add( ) {
		const std::int32_t index = m_sources.m_viewsnaps->new_route( );
		if( index < 0 ) {
			copy_text( m_note, m_in_map ? "You have as many routes as the client keeps: delete one first." : "Load a map to make a route for it." );
			publish( );
			return false;
		}
		set_open( false, index );
		m_note[ 0 ] = '\0';
		publish( );
		return true;
	}

	bool ViewsnapsPage::edit( const snap_route_t& route ) {
		if( !m_editable || m_open_index < 0 )
			return false;

		m_note[ 0 ]     = '\0';
		const bool done = m_sources.m_viewsnaps->set_route( static_cast< std::size_t >( m_open_index ), route );
		if( !done )
			publish( );
		return done;
	}

	bool ViewsnapsPage::rename( const char* name ) {
		const snap_route_t* open = open_route_of( );
		if( !open || !m_editable )
			return false;

		snap_route_t route = *open;
		route.m_name       = name ? name : "";
		while( !route.m_name.empty( ) && route.m_name.back( ) == ' ' )
			route.m_name.pop_back( );
		if( route.m_name.empty( ) ) {
			copy_text( m_note, "A route needs a name." );
			publish( );
			return false;
		}
		return edit( route );
	}

	bool ViewsnapsPage::field( std::size_t step, field_t which, const char* text ) {
		const snap_route_t* open = open_route_of( );
		if( !open || !m_editable || step >= open->m_steps.size( ) )
			return false;

		snap_route_t route = *open;
		snap_step_t& each  = route.m_steps[ step ];
		if( which == field_t::hint ) {
			each.m_hint = text ? text : "";
			return edit( route );
		}
		if( which == field_t::divider ) {
			std::int32_t divider{ };
			if( !text || !*text ) {
				each.m_divider = 0;
				return edit( route );
			}
			if( !parse_whole( text, divider ) || divider < 1 || static_cast< std::uint32_t >( divider ) > max_divider ) {
				copy_text( m_note, "The count divider is a whole number from 1 to " + std::to_string( max_divider ) + ", or empty for the Count divider row's." );
				publish( );
				return false;
			}
			each.m_divider = static_cast< std::uint32_t >( divider );
			return edit( route );
		}

		double value{ };
		if( !text || !parse_decimal( text, value ) || !std::isfinite( value ) ) {
			copy_text( m_note, "An angle is a number of degrees, like 89 or -12.5." );
			publish( );
			return false;
		}
		const bool  pitch                                                                               = which == field_t::from_pitch || which == field_t::to_pitch;
		const float angle_value                                                                         = pitch ? clamp_pitch( static_cast< float >( value ) ) : wrap_yaw( value );
		( which == field_t::from_pitch ? each.m_from_pitch : which == field_t::from_yaw ? each.m_from_yaw
		                                                 : which == field_t::to_pitch   ? each.m_to_pitch
		                                                                                : each.m_to_yaw ) = angle_value;
		return edit( route );
	}

	bool ViewsnapsPage::cycle_kind( std::size_t step ) {
		const snap_route_t* open = open_route_of( );
		if( !open || !m_editable || step >= open->m_steps.size( ) )
			return false;

		// full, pitch only and yaw only take turns; srconfigs' turn and set sensitivity steps stay as they are.
		snap_route_t route = *open;
		snap_kind_t& kind  = route.m_steps[ step ].m_kind;
		if( kind == snap_kind_t::turn || kind == snap_kind_t::fixed )
			return false;
		kind = kind == snap_kind_t::full ? snap_kind_t::pitch_only : kind == snap_kind_t::pitch_only ? snap_kind_t::yaw_only
		                                                                                             : snap_kind_t::full;
		return edit( route );
	}

	bool ViewsnapsPage::move_step( std::size_t step, int places ) {
		const snap_route_t* open = open_route_of( );
		if( !open || !m_editable || step >= open->m_steps.size( ) )
			return false;

		const std::size_t to = step + static_cast< std::size_t >( places );
		if( to >= open->m_steps.size( ) )
			return false;
		snap_route_t route = *open;
		std::swap( route.m_steps[ step ], route.m_steps[ to ] );
		return edit( route );
	}

	bool ViewsnapsPage::remove_step( std::size_t step ) {
		const snap_route_t* open = open_route_of( );
		if( !open || !m_editable || step >= open->m_steps.size( ) )
			return false;

		snap_route_t route = *open;
		route.m_steps.erase( route.m_steps.begin( ) + static_cast< std::ptrdiff_t >( step ) );
		return edit( route );
	}

	bool ViewsnapsPage::record( ) {
		m_note[ 0 ] = '\0';
		// the step goes to the route Record picks, which then opens (publish).
		const bool done = m_sources.m_viewsnaps->record( );
		publish( );
		return done;
	}

	void ViewsnapsPage::set_open( bool builtin, std::int32_t index ) {
		m_open_builtin = builtin;
		m_open_index   = index;
		m_sources.m_viewsnaps->set_editing( builtin ? -1 : index );
	}

	bool ViewsnapsPage::open( ) {
		if( m_model == invalid_model || !m_sources.m_settings )
			return false;

		const std::int32_t index = page_index( );
		return index >= 0 && m_sources.m_settings->show( index );
	}

	void ViewsnapsPage::close( ) {
		m_confirm = -1;
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}

	void ViewsnapsPage::key( std::int32_t key ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( key == ui_key::escape ) {
			if( settings && settings->search( ).searching( ) )
				settings->end_search( );
			else if( m_confirm >= 0 )
				cancel_delete( );
			else if( m_open_index >= 0 ) {
				set_open( false, -1 );
				publish( );
			} else
				close( );
			return;
		}
		if( key == ui_key::page_up || key == ui_key::page_down )
			turn( key == ui_key::page_up ? -1 : 1 );
	}

	std::int32_t ViewsnapsPage::page_index( ) const noexcept {
		const settings::SettingsScreen* settings = m_sources.m_settings;
		for( std::size_t index = 0; settings && index < settings->page_count( ); ++index ) {
			if( std::strcmp( settings->pages( )[ index ].m_id, page_id ) == 0 )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void ViewsnapsPage::turn( std::int32_t direction ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings )
			return;

		const std::int32_t next = settings->subsection( m_model ) + direction;
		if( next >= 0 && next < section_count ) {
			settings->set_subsection( m_model, next );
			return;
		}
		settings->turn_from( page_id, direction );
	}
}
