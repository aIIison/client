#include "feature_rows.h"
#include "game_options/cvar_rows.h"
#include "settings_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// a row's other values in certain places, and what stands in for a plain row's own.
namespace p2sr::settings {
	namespace {
		// rows that say how much is kept on disk: a stand-in value, lower than the player's, would delete
		// demos or maps.
		bool keeps_files( const char* setting ) noexcept {
			return std::strcmp( setting, "demos_keep" ) == 0 ||
			       std::strcmp( setting, "leaderboard_demo_cache_mb" ) == 0 ||
			       std::strcmp( setting, "workshop_maps_gb" ) == 0;
		}
	}

	// -- reading them --

	// what the config has saved for a row by place.
	void FeatureSettings::read_places( setting_id_t setting ) {
		const setting_info_t* info = m_config->info( setting );
		if( !info )
			return;

		// a row that can't have them drops any an older file kept.
		const feature_t which = feature_of( setting );
		if( which != feature_t::count && !conditional_row( which ) ) {
			m_config->set_variants( setting, nullptr, 0 );
			return;
		}

		// the places it has values for; a text or a choice has none.
		const bool                 by_place = info->m_type != setting_type_t::text && info->m_type != setting_type_t::choice;
		std::vector< exception_t > exceptions;
		setting_variant_t          variant{ };

		for( std::size_t index = 0; by_place && m_config->variant( setting, index, variant ); ++index ) {
			exception_t exception{ parse_place( variant.m_place ), variant.m_value };
			if( !exception.m_place.empty( ) && exceptions.size( ) < max_exceptions )
				exceptions.push_back( std::move( exception ) );
		}

		if( !exceptions.empty( ) || find_places( m_places, info->m_name ) )
			m_places = with_places( m_places, info->m_name, exceptions );
	}

	// each row there is now leaves the old texts; a mod's that isn't loaded waits.
	void FeatureSettings::migrate_places( ) {
		const bool moved = migrate_old_places( );
		migrate_old_conditions( moved );
	}

	// true when the text changed.
	bool FeatureSettings::migrate_old_places( ) {
		if( m_old_places == invalid_setting || !m_config->text( m_old_places )[ 0 ] )
			return false;

		// a row that has exceptions already keeps them.
		std::vector< row_places_t > left;
		for( const row_places_t& row : parse_places( m_config->text( m_old_places ) ) ) {
			const setting_id_t setting = m_config->find( row.m_setting.c_str( ) );
			if( setting == invalid_setting )
				left.push_back( row );
			else if( places( setting ).empty( ) )
				set_places( setting, row.m_exceptions );
		}

		return m_config->set_text( m_old_places, places_text( left ).c_str( ) );
	}

	void FeatureSettings::migrate_old_conditions( bool changed ) {
		if( m_old_conditions == invalid_setting )
			return;

		std::string left = m_config->text( m_old_conditions );
		for( setting_id_t setting = 0; !left.empty( ) && setting < m_config->count( ); ++setting ) {
			const setting_info_t* info      = m_config->info( setting );
			const condition_t     condition = info ? find_condition( left.c_str( ), info->m_name ) : only_in::anywhere;
			if( condition == only_in::anywhere || !placeable( setting ) )
				continue;

			add_only_in( setting, condition );
			left    = with_condition( left.c_str( ), info->m_name, only_in::anywhere );
			changed = true;
		}

		if( changed )
			m_config->set_text( m_old_conditions, left.c_str( ) );
	}

	// -- the rows that aren't a feature's --

	bool FeatureSettings::plain_row( setting_id_t setting ) const {
		const setting_info_t* info = m_config->info( setting );
		if( !info )
			return false;

		// a switch over several rows, or a feature's own row?
		if( setting == m_performance || group_index( setting ) != max_groups )
			return false;

		if( feature_of( setting ) != feature_t::count )
			return false;

		// a row the player can reach, whose value deletes nothing.
		const bool reached = SettingsModel::listed( *info ) || held_row( info->m_name ) || kept_option( info->m_name );
		if( !reached || keeps_files( info->m_name ) )
			return false;

		return info->m_type == setting_type_t::toggle || info->m_type == setting_type_t::integer ||
		       info->m_type == setting_type_t::decimal;
	}

	hold_t FeatureSettings::plain_hold( setting_id_t setting ) const noexcept {
		for( const plain_hold_t& held : m_plain_holds ) {
			if( held.m_setting == setting )
				return held.m_hold;
		}

		return hold_t::none;
	}

	bool FeatureSettings::gameplay_row( const char* setting ) noexcept {
		if( !setting )
			return false;

		return std::strcmp( setting, game_options::CvarRows::slow_walk_setting ) == 0 ||
		       std::strcmp( setting, game_options::CvarRows::slow_speed_setting ) == 0;
	}

	// where a row's exceptions look: a held section's and, in a run, a gameplay row's stay where they
	// were.
	const here_t& FeatureSettings::here_of( const char* setting ) const noexcept {
		if( m_section_held && m_locked_section ) {
			const setting_info_t* info = m_config->info( m_config->find( setting ) );
			if( info && info->m_section && std::strcmp( info->m_section, m_locked_section ) == 0 )
				return m_section_here;
		}

		return gameplay_row( setting ) ? m_gameplay_here : m_here;
	}

	const exception_t* FeatureSettings::holding_of( const char* setting ) const {
		const row_places_t* row = find_places( m_places, setting );
		return row ? holding( row->m_exceptions, here_of( setting ) ) : nullptr;
	}

	// its hold, its exception or the session's value stands in for the saved one, in that order.
	void FeatureSettings::apply_plain( setting_id_t setting ) {
		if( !plain_row( setting ) )
			return;

		const setting_info_t& info = *m_config->info( setting );
		const hold_t          hold = plain_hold( setting );
		if( hold != hold_t::none )
			m_config->set_override( setting, hold == hold_t::on ? 1.0 : 0.0 );
		else if( const exception_t* place = holding_of( info.m_name ) )
			m_config->set_override( setting, place->m_value );
		else if( !m_session || !m_session->restore( setting ) )
			m_config->clear_override( setting );
	}

	void FeatureSettings::apply_plain_rows( ) {
		for( std::size_t index = 0; index < m_config->count( ); ++index )
			apply_plain( static_cast< setting_id_t >( index ) );
	}

	void FeatureSettings::rows_added( ) {
		if( m_session )
			m_session->start( );
		if( !m_installed )
			return;

		// their saved values by place, then an older file's.
		for( setting_id_t setting = 0; setting < m_config->count( ); ++setting )
			read_places( setting );

		apply_plain_rows( );
		migrate_places( );
	}

	// -- moving between places --

	std::vector< FeatureSettings::place_change_t > FeatureSettings::places_now( ) const {
		// the rows with exceptions only; m_places doesn't change while the caller moves the place, so the
		// pointers stay valid.
		std::vector< place_change_t > places;
		for( const row_places_t& row : m_places ) {
			const setting_id_t setting = m_config->find( row.m_setting.c_str( ) );
			if( placeable( setting ) )
				places.push_back( { setting, holding_here( setting ) } );
		}

		return places;
	}

	// keeps the rows whose exception isn't the one places_now saw.
	void FeatureSettings::changed_places( std::vector< place_change_t >& changes ) const {
		const auto still = [ this ]( place_change_t& change ) { return !place_moved( change ); };
		changes.erase( std::remove_if( changes.begin( ), changes.end( ), still ), changes.end( ) );
	}

	// whether another exception holds for the row now, which the change then names.
	bool FeatureSettings::place_moved( place_change_t& change ) const {
		const exception_t* before = change.m_place;
		change.m_place            = holding_here( change.m_setting );

		return change.m_place != before;
	}

	// every row's value where the player is now.
	void FeatureSettings::reapply_rows( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( m_ids[ index ] != invalid_setting )
				reapply( index );
		}

		apply_plain_rows( );
	}

	std::vector< FeatureSettings::place_change_t > FeatureSettings::set_context( condition_t possible, const char* map,
	                                                                             bool gameplay_free ) {
		std::vector< place_change_t > changes;
		if( !m_installed )
			return changes;

		// did the place change, for all rows or for the gameplay ones?
		const here_t now{ possible, map ? map : "" };
		const auto   same = [ &now ]( const here_t& here ) {
            return here.m_possible == now.m_possible && here.m_map == now.m_map;
		};

		const bool gameplay = gameplay_free && !same( m_gameplay_here );
		if( same( m_here ) && !gameplay )
			return changes;

		changes = places_now( );
		m_here  = now;
		if( gameplay )
			m_gameplay_here = m_here;

		reapply_rows( );
		changed_places( changes );

		return changes;
	}

	void FeatureSettings::hold_section_places( ) {
		if( !m_installed || !m_locked_section || m_section_held )
			return;

		m_section_here = m_here;
		m_section_held = true;
	}

	std::vector< FeatureSettings::place_change_t > FeatureSettings::release_section_places( ) {
		std::vector< place_change_t > changes;
		if( !m_section_held )
			return changes;

		changes        = places_now( );
		m_section_held = false;
		reapply_rows( );
		changed_places( changes );

		return changes;
	}

	// -- a row's exceptions --

	bool FeatureSettings::placeable( setting_id_t setting ) const {
		if( !m_installed || setting == invalid_setting )
			return false;

		const feature_t which = feature_of( setting );
		return which != feature_t::count ? conditional_row( which ) : plain_row( setting );
	}

	std::vector< exception_t > FeatureSettings::places( setting_id_t setting ) const {
		const setting_info_t* info = placeable( setting ) ? m_config->info( setting ) : nullptr;
		const row_places_t*   row  = info ? find_places( m_places, info->m_name ) : nullptr;

		return row ? row->m_exceptions : std::vector< exception_t >{ };
	}

	// each value as the row keeps it: in its range, whole for a whole number, 0 or 1 for a switch.
	std::vector< exception_t > FeatureSettings::kept_values( const setting_info_t&             info,
	                                                         const std::vector< exception_t >& exceptions ) {
		std::vector< exception_t > kept;
		for( exception_t exception : exceptions ) {
			if( exception.m_place.empty( ) )
				continue;

			if( info.m_type == setting_type_t::toggle )
				exception.m_value = exception.m_value != 0.0 ? 1.0 : 0.0;
			else
				exception.m_value = std::clamp( exception.m_value, info.m_minimum, info.m_maximum );

			if( info.m_type == setting_type_t::integer )
				exception.m_value = std::round( exception.m_value );

			kept.push_back( std::move( exception ) );
		}

		return kept;
	}

	bool FeatureSettings::set_places( setting_id_t setting, const std::vector< exception_t >& exceptions ) {
		if( !placeable( setting ) || section_lock( setting ) || exceptions.size( ) > max_exceptions )
			return false;

		// as the setting's values by place.
		const setting_info_t&            info = *m_config->info( setting );
		const std::vector< exception_t > kept = kept_values( info, exceptions );
		std::vector< std::string >       texts;
		std::vector< setting_variant_t > variants;

		for( const exception_t& exception : kept )
			texts.push_back( place_text( exception.m_place ) );

		for( std::size_t index = 0; index < kept.size( ); ++index )
			variants.push_back( { texts[ index ].c_str( ), kept[ index ].m_value, nullptr } );

		// the list is in place before the config tells its listeners (the place editor reads it back); the
		// own listener stays out.
		m_places          = with_places( m_places, info.m_name, kept );
		m_writing         = true;
		const bool stored = m_config->set_variants( setting, variants.data( ), variants.size( ) );
		m_writing         = false;

		if( !stored ) {
			read_places( setting );
			return false;
		}

		// what changed goes to the client.

		const feature_t which = feature_of( setting );
		if( which != feature_t::count )
			reapply( static_cast< std::size_t >( which ) );
		else
			apply_plain( setting );

		return true;
	}

	bool FeatureSettings::add_only_in( setting_id_t setting, condition_t condition ) {
		if( !placeable( setting ) )
			return false;

		// a value that is already the row's off adds nothing: the row is off everywhere either way.
		const setting_info_t& info = *m_config->info( setting );
		const double          now  = m_config->saved( setting );
		const double          off  = info.m_type == setting_type_t::toggle ? 0.0 : info.m_default;
		condition &= only_in::every;

		if( condition == only_in::anywhere || now == off )
			return true;

		// the value holds there, and the row is off elsewhere.
		std::vector< exception_t > exceptions = places( setting );
		if( exceptions.size( ) >= max_exceptions )
			return false;

		exceptions.push_back( { { condition, {} }, now } );

		return set_off( setting ) && set_places( setting, exceptions );
	}

	// a row's own value to its off.
	bool FeatureSettings::set_off( setting_id_t setting ) {
		const setting_info_t& info = *m_config->info( setting );
		if( info.m_type == setting_type_t::toggle )
			return m_config->set_toggle( setting, false );

		if( info.m_type == setting_type_t::integer )
			return m_config->set_integer( setting, static_cast< std::int32_t >( std::lround( info.m_default ) ) );

		return m_config->set_decimal( setting, static_cast< float >( info.m_default ) );
	}

	const exception_t* FeatureSettings::holding_here( setting_id_t setting ) const {
		const setting_info_t* info = placeable( setting ) ? m_config->info( setting ) : nullptr;
		return info ? holding_of( info->m_name ) : nullptr;
	}
}
