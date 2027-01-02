#include "feature_settings.h"

#include "callback.h"
#include "client.h"
#include "find_or_add.h"
#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "performance_switch.h"
#include "row_groups.h"
#include "settings_layout.h"
#include "settings_model.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// the features' rows in the settings: adding them, their values, and the switches over several of
// them.
namespace p2sr::settings {
	namespace {
		// what the config keeps a pointer to for as long as it lives, so it is static: the setting names
		// ("feature_<row>") and the descriptions (the row's own, or its help as a sentence).
		char g_setting_names[ max_features ][ 48 ]{ };
		char g_descriptions[ max_features ][ 256 ]{ };

		void fill_texts( std::size_t index, const char* description ) noexcept {
			const feature_info_t& row = feature_rows( )[ index ];
			std::snprintf( g_setting_names[ index ], sizeof( g_setting_names[ index ] ), "feature_%s", row.m_name );

			char( &text )[ 256 ] = g_descriptions[ index ];
			if( description ) {
				copy_text( text, description );
				return;
			}

			// the help as a sentence.
			std::snprintf( text, sizeof( text ), "%s.", row.m_help );
			text[ 0 ] = uppercase( text[ 0 ] );
		}
	}

	int effective_value( feature_t which, int value, const exception_t* place, hold_t hold ) noexcept {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count( ) )
			return value;

		// a hold comes first, then the exception that holds, then the row's own value.
		const feature_info_t& row = feature_rows( )[ index ];
		if( hold == hold_t::on )
			return row.m_maximum;

		if( hold == hold_t::off )
			return 0;

		if( place )
			return static_cast< int >( std::lround( place->m_value ) );

		return value;
	}

	FeatureSettings::FeatureSettings( ) : SelfAdding{ "feature_settings", stage_t::start } {
	}

	// -- which rows there are --

	bool FeatureSettings::listed( feature_t which ) noexcept {
		return feature_info( which ).m_label != nullptr;
	}

	bool FeatureSettings::grouped( const char* setting ) noexcept {
		constexpr const char prefix[]{ "feature_" };
		if( !setting || std::strncmp( setting, prefix, sizeof( prefix ) - 1 ) != 0 )
			return false;

		const feature_t which = row_named( setting + sizeof( prefix ) - 1 );
		return which != no_feature && group_of( which ) != max_groups;
	}

	bool FeatureSettings::held_row( const char* setting ) noexcept {
		return setting && std::strcmp( setting, game_options::CvarRows::slow_walk_setting ) == 0;
	}

	bool FeatureSettings::kept_option( const char* setting ) noexcept {
		if( !setting )
			return false;

		for( const game_options::kept_option_t& option : game_options::kept_options ) {
			if( std::strcmp( setting, option.m_option->m_setting ) == 0 )
				return true;
		}

		return false;
	}

	std::size_t FeatureSettings::group_index( setting_id_t setting ) const noexcept {
		if( setting == invalid_setting )
			return max_groups;

		for( std::size_t slot = 0; slot < std::size( group_rows ); ++slot ) {
			if( m_groups[ slot ] == setting )
				return slot;
		}

		return max_groups;
	}

	// -- installing --

	// before anything reads the rows' values.
	void FeatureSettings::install( ) {
		// the Session settings panel's rows keep their values there. Settings' list holds on to it.
		if( !m_session )
			m_session.emplace( config( ) );

		m_session->set_arbiter( member_callback< &FeatureSettings::apply_session >, this );

		// starts over: nothing of an earlier install counts.
		config( ).set_file_order( &file_place, nullptr );
		m_ids.fill( invalid_setting );
		m_holds.fill( hold_t::none );
		m_plain_holds.clear( );
		m_performance = invalid_setting;
		m_groups.fill( invalid_setting );
		m_places.clear( );
		m_old_places     = invalid_setting;
		m_old_conditions = invalid_setting;

		// a row for every feature a player switches.
		bool added{ true };
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto which = static_cast< feature_t >( index );

			if( !listed( which ) )
				continue;

			added = add_leading_rows( which ) && added;
			added = add_feature_row( which ) && added;
		}

		// the other rows' exceptions, then an older file's left to move.
		for( setting_id_t setting = 0; setting < config( ).count( ); ++setting )
			read_places( setting );

		// always registered: what a mod that isn't loaded had there waits, across starts, until the mod is
		// back. empty, they're in no file.
		m_old_places     = add_old_values( places_setting, "By place" );
		m_old_conditions = add_old_values( conditions_setting, "Only in" );

		added       = config( ).add_listener( member_callback< &FeatureSettings::on_change >, this ) && added;
		m_installed = true;

		// the switches over several rows say what those have.
		follow_performance( );
		follow_groups( );

		migrate_places( );

		client( ).require( added, "feature settings: the config refused a feature row's setting" );
		listen< &FeatureSettings::on_frame >( );
	}

	// the switches over several rows that come before one of them. false when the config refused one.
	bool FeatureSettings::add_leading_rows( feature_t which ) {
		bool added{ true };

		// the switch for every performance row leads their section.
		const bool first = m_performance == invalid_setting;
		if( performance_row( which ) && first ) {
			m_performance = add_switch_row( performance_setting, "Frame rate & latency", "All performance fixes",
			                                "Turns them all off, or back on, to compare, with the two in Video, Frame rate & latency. "
			                                "They are safe in runs." );
			added         = m_performance != invalid_setting;
		}

		// a group's row leads its members, in their section.
		const std::size_t slot = group_of( which );
		if( slot != max_groups && m_groups[ slot ] == invalid_setting ) {
			const group_row_t& group = group_rows[ slot ];
			m_groups[ slot ]         = add_switch_row( group.m_setting, feature_info( which ).m_section, group.m_label, group.m_description );
			added                    = added && m_groups[ slot ] != invalid_setting;
		}

		return added;
	}

	// a feature's own row, with its saved value to the client. false when the config refused it.
	bool FeatureSettings::add_feature_row( feature_t which ) {
		const auto            index  = static_cast< std::size_t >( which );
		const feature_info_t& row    = feature_info( which );
		const bool            toggle = row.m_maximum <= 1;
		fill_texts( index, row.m_description );

		setting_info_t info{ };
		info.m_name        = g_setting_names[ index ];
		info.m_owner       = "client";
		info.m_section     = row.m_section;
		info.m_label       = row.m_label;
		info.m_description = g_descriptions[ index ];
		info.m_type        = toggle ? setting_type_t::toggle : setting_type_t::integer;
		info.m_default     = row.m_default;
		info.m_minimum     = row.m_minimum;
		info.m_maximum     = toggle ? 0.0 : row.m_maximum;

		// a client started again finds its settings still there.
		m_ids[ index ] = find_or_add( config( ), info );
		if( m_ids[ index ] == invalid_setting )
			return false;

		read_places( m_ids[ index ] );

		// a session row starts at its default, whatever an older file saved.
		m_session->start( );

		apply( index, true );
		return true;
	}

	// a switch over several rows: on by default.
	setting_id_t FeatureSettings::add_switch_row( const char* name, const char* section, const char* label,
	                                              const char* description ) {
		setting_info_t info{ };
		info.m_name        = name;
		info.m_owner       = "client";
		info.m_section     = section;
		info.m_label       = label;
		info.m_description = description;
		info.m_type        = setting_type_t::toggle;
		info.m_default     = 1.0;

		return find_or_add( config( ), info );
	}

	// an older file's text setting.
	setting_id_t FeatureSettings::add_old_values( const char* name, const char* label ) {
		setting_info_t info{ };
		info.m_name        = name;
		info.m_owner       = "client";
		info.m_section     = "Settings";
		info.m_label       = label;
		info.m_description = "Moved into each row's values by place.";
		info.m_type        = setting_type_t::text;
		info.m_store       = setting_store_t::state;

		return find_or_add( config( ), info );
	}

	void FeatureSettings::remove( ) {
		if( !m_installed )
			return;

		config( ).remove_listener( member_callback< &FeatureSettings::on_change >, this );
		config( ).set_file_order( nullptr, nullptr );
		m_session->set_arbiter( nullptr, nullptr );

		m_installed = false;
	}

	// -- while the client runs --

	// the Coop rows go back to their defaults when a coop session starts or ends. on a split-screen restart the role
	// briefly goes away, but both players are still connected.
	void FeatureSettings::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		m_session->coop( state.m_coop_role != coop_role_t::none || state.m_splitscreen );
	}

	// a session row's value changed: a plain row's stand-in is worked out with its hold and its
	// exceptions, a feature's row is read as it is.
	void FeatureSettings::apply_session( setting_id_t setting ) {
		if( m_installed && plain_row( setting ) )
			apply_plain( setting );
		else
			m_session->restore( setting );
	}

	void FeatureSettings::report( Report& report ) const {
		m_ready_binds.report( game( ), report );
	}

	// -- values --

	feature_t FeatureSettings::feature_of( setting_id_t setting ) const noexcept {
		if( setting == invalid_setting )
			return no_feature;

		const auto found = std::find( m_ids.begin( ), m_ids.end( ), setting );
		return found == m_ids.end( ) ? no_feature : static_cast< feature_t >( found - m_ids.begin( ) );
	}

	int FeatureSettings::value( std::size_t index ) const noexcept {
		if( feature_rows( )[ index ].m_maximum <= 1 )
			return config( ).toggle( m_ids[ index ] ) ? 1 : 0;

		return config( ).integer( m_ids[ index ] );
	}

	int FeatureSettings::effective( std::size_t index ) const noexcept {
		const auto         which = static_cast< feature_t >( index );
		const exception_t* place = holding_of( g_setting_names[ index ] );

		return effective_value( which, value( index ), place, m_holds[ index ] );
	}

	// the effective value to the client, whether or not the row is available, so it takes effect once it is. chosen: the
	// player's own value changed (or was loaded), not only where it counts.
	void FeatureSettings::apply( std::size_t index, bool chosen ) {
		m_applied[ index ]             = effective( index );
		client( ).features( )[ index ] = m_applied[ index ];

		// a performance row set by hand ends what switching them all off remembered.
		if( chosen && performance_row( static_cast< feature_t >( index ) ) )
			get< PerformanceSwitch >( ).forget( );

		// the start applies them all at its end, and the shutdown none any more.
		if( client( ).started( ) )
			client( ).apply_enabled_state( );
	}

	void FeatureSettings::reapply( std::size_t index ) {
		if( m_ids[ index ] != invalid_setting && effective( index ) != m_applied[ index ] )
			apply( index, false );
	}

	// what a row's value is where the player is.
	double FeatureSettings::acting( setting_id_t setting ) const {
		const setting_info_t* info = m_installed ? config( ).info( setting ) : nullptr;
		if( !info )
			return 0.0;

		const feature_t which = feature_of( setting );
		if( which != no_feature )
			return effective( static_cast< std::size_t >( which ) );

		switch( info->m_type ) {
		case setting_type_t::toggle:
			return config( ).toggle( setting ) ? 1.0 : 0.0;

		case setting_type_t::integer:
			return config( ).integer( setting );

		case setting_type_t::decimal:
			return config( ).decimal( setting );

		default:
			return 0.0;
		}
	}

	// -- hold binds --

	bool FeatureSettings::hold( setting_id_t setting, hold_t hold ) {
		if( !( offers( setting ) & row_offer::hold_binds ) || section_lock( setting ) )
			return false;

		const feature_t which = feature_of( setting );
		if( which == no_feature ) {
			const auto same = [ setting ]( const plain_hold_t& held ) { return held.m_setting == setting; };
			const auto rest = std::remove_if( m_plain_holds.begin( ), m_plain_holds.end( ), same );
			m_plain_holds.erase( rest, m_plain_holds.end( ) );

			if( hold != hold_t::none )
				m_plain_holds.push_back( { setting, hold } );

			apply_plain( setting );
			return true;
		}

		const auto index = static_cast< std::size_t >( which );
		m_holds[ index ] = hold;
		reapply( index );

		return true;
	}

	void FeatureSettings::release_holds( ) {
		// the features' rows, then the others.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			if( m_holds[ index ] == hold_t::none )
				continue;

			m_holds[ index ] = hold_t::none;
			reapply( index );
		}

		if( !m_plain_holds.empty( ) ) {
			m_plain_holds.clear( );
			apply_plain_rows( );
		}
	}

	// -- the switches over several rows --

	bool FeatureSettings::follow_performance( ) {
		if( m_performance == invalid_setting )
			return false;

		// on while any performance row is.
		bool on{ };
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto which = static_cast< feature_t >( index );
			on               = on || ( performance_row( which ) && switched_on( which ) );
		}

		return write_switch( m_performance, on );
	}

	bool FeatureSettings::follow_groups( ) {
		bool written{ };
		for( std::size_t slot = 0; slot < std::size( group_rows ); ++slot ) {
			if( m_groups[ slot ] == invalid_setting )
				continue;

			bool on{ };
			for( const feature_t member : members_of( slot ) )
				on = on || switched_on( member );

			written = write_switch( m_groups[ slot ], on ) || written;
		}

		return written;
	}

	// whether a row has a setting that is above its off.
	bool FeatureSettings::switched_on( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return m_ids[ index ] != invalid_setting && value( index ) > feature_info( which ).m_minimum;
	}

	// a switch follows its rows; the own listener stays out. true when it changed.
	bool FeatureSettings::write_switch( setting_id_t setting, bool on ) {
		if( config( ).toggle( setting ) == on )
			return false;

		m_writing          = true;
		const bool written = config( ).set_toggle( setting, on );
		m_writing          = false;

		return written;
	}

	// -- edits --

	bool FeatureSettings::set( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );
		if( !m_installed || index >= feature_count( ) || m_ids[ index ] == invalid_setting )
			return false;

		// off is the row's minimum.
		m_writing         = true;
		const bool stored = store( index, std::max( value, feature_info( which ).m_minimum ) );
		m_writing         = false;
		follow_performance( );
		follow_groups( );

		// the client took the value as it is; where the row's exception or a hold says otherwise, it gets
		// the effective one.
		m_applied[ index ] = value;
		reapply( index );

		return stored;
	}

	// a session row is this session's, never saved (session_rows.h).
	bool FeatureSettings::store( std::size_t index, int value ) {
		const setting_id_t setting = m_ids[ index ];
		if( m_session->session( setting ) )
			return m_session->set( setting, value );

		if( feature_rows( )[ index ].m_maximum <= 1 )
			return config( ).set_toggle( setting, value != 0 );

		return config( ).set_integer( setting, value );
	}

	// the player's edit, or the file's.
	void FeatureSettings::on_change( setting_id_t setting ) {
		if( m_writing )
			return;

		// the switch for all of them does what p2sr_performance does: each row comes back through set( ).
		// when nothing could change, the switch goes back to what the rows say.
		if( setting == m_performance ) {
			PerformanceSwitch& performance = get< PerformanceSwitch >( );

			if( performance.works( ) )
				performance.set( config( ).toggle( setting ) );

			follow_performance( );
			return;
		}

		if( const std::size_t slot = group_index( setting ); slot != max_groups ) {
			switch_group( slot );
			return;
		}

		// a feature's own row; the switches over it follow.
		const feature_t which = feature_of( setting );
		if( which == no_feature )
			return;

		apply( static_cast< std::size_t >( which ), true );
		if( performance_row( which ) )
			follow_performance( );

		follow_groups( );
	}

	// a group's row switches every member, as the player's edit of each would.
	void FeatureSettings::switch_group( std::size_t slot ) {
		const bool on = config( ).toggle( m_groups[ slot ] );
		for( const feature_t member : members_of( slot ) ) {
			const auto index = static_cast< std::size_t >( member );
			if( m_ids[ index ] == invalid_setting )
				continue;

			m_writing = true;
			config( ).set_toggle( m_ids[ index ], on );
			m_writing = false;
			apply( index, true );
		}

		follow_performance( );
		follow_groups( );
	}
}
