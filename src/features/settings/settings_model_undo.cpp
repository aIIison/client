#include "settings_model.h"

#include "text.h"

#include <string>
#include <utility>
#include <vector>

// Restore defaults on a page of the settings list, and taking it back.
namespace p2sr::settings {
	bool SettingsModel::read_text( setting_id_t row, std::string& text ) const {
		if( game_row( row ) )
			return m_game_rows && m_game_rows->row_text( option_of( row ), text );

		setting_type_t kind{ };
		if( !type( row, kind ) || kind == setting_type_t::key )
			return false;

		const bool words = kind == setting_type_t::text || kind == setting_type_t::choice;
		text             = words ? m_config.text( row ) : format_decimal( static_cast< float >( stored( row ) ) );

		return true;
	}

	bool SettingsModel::write_text( setting_id_t row, const std::string& text ) {
		setting_type_t kind{ };
		if( !type( row, kind ) )
			return false;

		// a client's switch takes no text.
		if( !game_row( row ) && kind == setting_type_t::toggle )
			return put( row, text == "0" ? 0.0 : 1.0 );

		return set_value( row, text.c_str( ) );
	}

	bool SettingsModel::restore_defaults( ) {
		// what each row that will change is now.
		std::vector< undo_t > changes;
		for( std::size_t index = 0; index < m_count; ++index ) {
			const row_t& row = m_rows[ index ];
			undo_t       change{ static_cast< setting_id_t >( row.m_id ), { }, {} };

			if( row.is( row_kind_t::setting ) && row.m_changed && read_text( change.m_id, change.m_before ) )
				changes.push_back( std::move( change ) );
		}

		if( changes.empty( ) )
			return false;

		// their defaults.
		for( undo_t& change : changes ) {
			reset( change.m_id );
			read_text( change.m_id, change.m_after );
		}

		m_undo = std::move( changes );
		++m_undo_serial;

		return true;
	}

	bool SettingsModel::undo( ) {
		if( m_undo.empty( ) )
			return false;

		const std::vector< undo_t > changes = std::move( m_undo );
		m_undo.clear( );
		if( m_game_rows )
			m_game_rows->refresh( );

		// each back, unless something else changed it since.
		for( const undo_t& change : changes ) {
			std::string now;
			if( read_text( change.m_id, now ) && now == change.m_after )
				write_text( change.m_id, change.m_before );
		}

		return true;
	}
}
