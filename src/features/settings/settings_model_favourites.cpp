// the favourites: the rows a player put on Settings' first page.
#include "settings_model.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace p2sr::settings {
	namespace {
		// the favourites have no Advanced row to fold a row under.
		shown_as_t unfolded( shown_as_t shown ) noexcept {
			if( shown == shown_as_t::advanced )
				return shown_as_t::plain;

			return shown == shown_as_t::advanced_slider ? shown_as_t::slider : shown;
		}
	}

	// -- which rows --

	std::string SettingsModel::row_name( setting_id_t row ) const {
		if( game_row( row ) )
			return m_game_rows ? m_game_rows->name_of( option_of( row ) ) : "";

		const setting_info_t* info = m_config.info( row );
		return info ? info->m_name : "";
	}

	bool SettingsModel::can_be_favourite( setting_id_t row ) const {
		return m_favourites != invalid_setting && ( game_row( row ) || client_row_shown( row ) );
	}

	// each name has a comma after it: "fov,sensitivity,".
	std::size_t SettingsModel::favourite_place( setting_id_t row ) const {
		if( !can_be_favourite( row ) )
			return std::string::npos;

		const std::string names = std::string{ "," } + m_config.text( m_favourites );
		return names.find( "," + row_name( row ) + "," );
	}

	bool SettingsModel::favourite( setting_id_t row ) const {
		return favourite_place( row ) != std::string::npos;
	}

	void SettingsModel::turn_favourite( setting_id_t row ) {
		if( !can_be_favourite( row ) )
			return;

		const std::string name  = row_name( row );
		const std::size_t place = favourite_place( row );
		std::string       names = m_config.text( m_favourites );

		if( place == std::string::npos )
			names += name + ",";
		else
			names.erase( place, name.size( ) + 1 );

		m_config.set_text( m_favourites, names.c_str( ) );
		rebuild( );
	}

	// -- their page --

	// every page's favourites in the order they were added, none of them under Advanced.
	std::vector< SettingsModel::listed_row_t > SettingsModel::favourite_rows( ) const {
		std::vector< listed_row_t > rows;
		if( m_favourites == invalid_setting || !m_config.text( m_favourites )[ 0 ] )
			return rows;

		for( std::size_t layout = 0; layout < layout_page_count; ++layout ) {
			if( layout_pages[ layout ].m_hidden )
				continue;

			for( const section_key_t& key : sections_on( layout ) ) {
				for( listed_row_t row : rows_in( key ) ) {
					if( !favourite( row.m_id ) )
						continue;

					row.m_shown_as = unfolded( row.m_shown_as );
					rows.push_back( row );
				}
			}
		}

		const auto added_before = [ this ]( const listed_row_t& left, const listed_row_t& right ) {
			return favourite_place( left.m_id ) < favourite_place( right.m_id );
		};
		std::sort( rows.begin( ), rows.end( ), added_before );

		return rows;
	}
}
