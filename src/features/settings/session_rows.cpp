#include "session_rows.h"

#include <algorithm>
#include <cstring>
#include <utility>

// the Session settings panel's rows: finding them, and the values they have this session.
namespace p2sr::settings {
	// -- finding the rows --

	bool route_row( const char* name ) noexcept {
		return name && std::strncmp( name, route_rows_name, std::strlen( route_rows_name ) ) == 0;
	}

	bool hidden_row( const char* name ) noexcept {
		if( !name )
			return false;

		return std::strcmp( name, "viewsnap_crazy_box" ) == 0 || std::strcmp( name, "viewsnap_secret_panel" ) == 0 ||
		       route_row( name );
	}

	const session_row_t* find_session_row( const char* name ) noexcept {
		for( const session_row_t& row : session_rows ) {
			if( name && std::strcmp( row.m_name, name ) == 0 )
				return &row;
		}

		// a map's route row stands on the table's one entry.
		return route_row( name ) ? find_session_row( route_rows_name ) : nullptr;
	}

	bool panel_only( const char* name ) noexcept {
		const session_row_t* row = find_session_row( name );
		return row && !row->m_shared;
	}

	const session_section_t* find_session_section( const char* name ) noexcept {
		for( const session_section_t& section : session_sections ) {
			if( name && std::strcmp( section.m_name, name ) == 0 )
				return &section;
		}

		return nullptr;
	}

	namespace {
		// what a stand-in can hold: on/off and numbers.
		bool holds_stand_in( const setting_info_t& info ) noexcept {
			return info.m_type == setting_type_t::toggle || info.m_type == setting_type_t::integer ||
			       info.m_type == setting_type_t::decimal;
		}

		bool in_range( const setting_info_t& info, double value ) noexcept {
			if( info.m_type == setting_type_t::toggle )
				return value == 0.0 || value == 1.0;

			return value >= info.m_minimum && value <= info.m_maximum;
		}
	}

	// -- this session's values --

	SessionRows::entry_t* SessionRows::find( setting_id_t setting ) noexcept {
		for( entry_t& entry : m_values ) {
			if( entry.m_setting == setting )
				return &entry;
		}

		return nullptr;
	}

	const SessionRows::entry_t* SessionRows::find( setting_id_t setting ) const noexcept {
		return const_cast< SessionRows* >( this )->find( setting );
	}

	bool SessionRows::session( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		const session_row_t*  row  = info ? find_session_row( info->m_name ) : nullptr;

		return row && !row->m_kept && holds_stand_in( *info );
	}

	bool SessionRows::kept( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		const session_row_t*  row  = info ? find_session_row( info->m_name ) : nullptr;

		return row && row->m_kept;
	}

	double SessionRows::value( setting_id_t setting ) const noexcept {
		const entry_t* entry = find( setting );
		return entry ? entry->m_value : m_config.saved( setting );
	}

	// the stand-in to the config, through whoever also stands in for rows.
	void SessionRows::apply( setting_id_t setting ) {
		if( m_arbiter )
			m_arbiter( m_arbiter_context, setting );
		else
			restore( setting );
	}

	bool SessionRows::set( setting_id_t setting, double value ) {
		const setting_info_t* info = m_config.info( setting );
		if( !session( setting ) || !in_range( *info, value ) )
			return false;

		if( entry_t* entry = find( setting ) )
			entry->m_value = value;
		else
			m_values.push_back( { setting, value } );

		apply( setting );
		return true;
	}

	bool SessionRows::reset( setting_id_t setting ) {
		const auto same = [ setting ]( const entry_t& entry ) { return entry.m_setting == setting; };
		const auto at   = std::find_if( m_values.begin( ), m_values.end( ), same );
		if( at == m_values.end( ) )
			return false;

		m_values.erase( at );
		apply( setting );

		return true;
	}

	bool SessionRows::restore( setting_id_t setting ) {
		const entry_t* entry = find( setting );
		if( !entry ) {
			m_config.clear_override( setting );
			return false;
		}

		m_config.set_override( setting, entry->m_value );
		return true;
	}

	void SessionRows::start( ) {
		for( const session_row_t& row : session_rows ) {
			if( row.m_kept )
				continue;

			// one that has a saved value drops it.
			const setting_id_t setting = m_config.find( row.m_name );
			if( setting == invalid_setting || !session( setting ) )
				continue;
			if( m_config.saved( setting ) != m_config.info( setting )->m_default )
				m_config.reset( setting );
		}
	}

	void SessionRows::coop( bool in_session ) {
		if( in_session == std::exchange( m_coop, in_session ) )
			return;

		for( const session_row_t& row : session_rows ) {
			if( !row.m_kept && std::strcmp( row.m_section, "Coop" ) == 0 )
				reset( m_config.find( row.m_name ) );
		}
	}
}
