#include "row_places.h"

#include "game_maps.h"
#include "text.h"

#include <algorithm>
#include <cstring>

// a row's values by place: which one holds, and how they are written and read.
namespace p2sr::settings {
	namespace {
		constexpr const char* middle_dot{ " \xC2\xB7 " };  // U+00B7, between a place's parts

		// the text of one part of an entry, up to the first of stops.
		std::string part( const char*& at, const char* stops ) {
			const std::size_t length = std::strcspn( at, stops );
			std::string       text{ at, length };
			at += length;

			return text;
		}

		std::string number_text( double value ) {
			return format_decimal( static_cast< float >( value ) );
		}

		// "<bits>@<map>,<map>:<value>", and back.
		std::string exception_text( const exception_t& exception ) {
			const place_t& place = exception.m_place;
			std::string    text  = condition_words( place.m_where & only_in::every );
			for( std::size_t map = 0; map < place.m_maps.size( ); ++map )
				text += ( map ? "," : "@" ) + place.m_maps[ map ];

			return text + ":" + number_text( exception.m_value );
		}

		bool read_exception( const char*& at, exception_t& exception ) {
			place_t&          place = exception.m_place;
			const std::string words = part( at, "@:|;" );
			place.m_where           = parse_condition( words.c_str( ) );

			// its maps.
			while( *at == '@' || *at == ',' ) {
				++at;
				std::string map = part( at, ",:|;" );
				if( !map.empty( ) )
					place.m_maps.push_back( std::move( map ) );
			}

			// its value; without one, or a place, it says nothing.
			if( *at != ':' )
				return false;

			++at;
			return parse_decimal( part( at, "|;" ), exception.m_value ) && !place.empty( );
		}
	}

	bool place_holds( const place_t& place, const here_t& here ) noexcept {
		// at the menu the player is in no place yet.
		if( place.empty( ) || here.m_map.empty( ) || !condition_holds( place.m_where, here.m_possible ) )
			return false;

		if( place.m_maps.empty( ) )
			return true;

		const auto loaded = [ &here ]( const std::string& map ) {
			return equal_without_case( map, here.m_map.c_str( ) );
		};
		return std::any_of( place.m_maps.begin( ), place.m_maps.end( ), loaded );
	}

	const exception_t* holding( const std::vector< exception_t >& exceptions, const here_t& here ) noexcept {
		// those with maps first.
		for( const bool maps : { true, false } ) {
			for( const exception_t& exception : exceptions ) {
				if( exception.m_place.m_maps.empty( ) != maps && place_holds( exception.m_place, here ) )
					return &exception;
			}
		}

		return nullptr;
	}

	const row_places_t* find_places( const std::vector< row_places_t >& rows, const char* setting ) noexcept {
		for( const row_places_t& row : rows ) {
			if( setting && row.m_setting == setting )
				return &row;
		}

		return nullptr;
	}

	std::string place_text( const place_t& place ) {
		std::string text = condition_words( place.m_where & only_in::every );
		std::replace( text.begin( ), text.end( ), '+', ' ' );

		for( const std::string& map : place.m_maps )
			text += ( text.empty( ) ? "" : " " ) + map;

		return text;
	}

	place_t parse_place( const char* text ) {
		place_t place;
		for( const char* at = text; at && *at; ) {
			const std::string word = part( at, " " );
			at += std::strspn( at, " " );
			if( word.empty( ) )
				continue;

			const condition_t condition = parse_condition( word.c_str( ) );
			if( condition != only_in::anywhere )
				place.m_where |= condition;
			else
				place.m_maps.push_back( word );
		}

		return place;
	}

	std::string places_text( const std::vector< row_places_t >& rows ) {
		std::string text;
		for( const row_places_t& row : rows ) {
			if( row.m_setting.empty( ) || row.m_exceptions.empty( ) )
				continue;

			text += ( text.empty( ) ? "" : ";" ) + row.m_setting + "=";
			for( std::size_t index = 0; index < row.m_exceptions.size( ); ++index )
				text += ( index ? "|" : "" ) + exception_text( row.m_exceptions[ index ] );
		}

		return text;
	}

	std::vector< row_places_t > parse_places( const char* text ) {
		std::vector< row_places_t > rows;
		for( const char* at = text; at && *at; ) {
			row_places_t row;
			row.m_setting = part( at, "=;" );

			while( *at == '=' || *at == '|' ) {
				++at;
				exception_t exception;
				const bool  read = read_exception( at, exception );
				if( read && row.m_exceptions.size( ) < max_exceptions )
					row.m_exceptions.push_back( std::move( exception ) );

				part( at, "|;" );
			}

			// a row counts once, when anything was read for it.
			const bool named = !row.m_setting.empty( ) && !row.m_exceptions.empty( );
			if( named && !find_places( rows, row.m_setting.c_str( ) ) )
				rows.push_back( std::move( row ) );

			if( *at == ';' )
				++at;
		}

		return rows;
	}

	std::vector< row_places_t > with_places( const std::vector< row_places_t >& rows, const char* setting,
	                                         const std::vector< exception_t >& exceptions ) {
		std::vector< row_places_t > result;

		bool placed{ };

		// every other row as it was, this one with its new exceptions.
		for( const row_places_t& row : rows ) {
			if( setting && row.m_setting == setting ) {
				if( !exceptions.empty( ) )
					result.push_back( { row.m_setting, exceptions } );

				placed = true;
				continue;
			}

			result.push_back( row );
		}

		const bool named = setting && setting[ 0 ];

		if( named && !placed && !exceptions.empty( ) )
			result.push_back( { setting, exceptions } );

		return result;
	}

	std::string place_label( const place_t& place, bool short_form ) {
		// the bits as a row's "Only in" tag says them, " or " inside a group.
		char tag[ 128 ]{ };
		condition_tag( place.m_where, tag, sizeof( tag ) );

		std::string label = tag;

		// a short label says "CM".
		for( const char* long_form : { "Challenge mode", "challenge mode" } ) {
			const std::size_t at = label.find( long_form );
			if( short_form && at != std::string::npos )
				label.replace( at, std::strlen( long_form ), "CM" );
		}

		// the map's name, or how many maps.
		const std::size_t maps      = place.m_maps.size( );
		const char*       separator = label.empty( ) ? "" : middle_dot;
		if( maps == 1 )
			label += separator + map_label( place.m_maps.front( ) );
		else if( maps > 1 )
			label += separator + std::to_string( maps ) + " maps";

		return label;
	}

	std::string map_label( const std::string& file ) {
		const cm_map_t* maps = game_maps( );
		for( std::size_t index = 0; index < game_map_count; ++index ) {
			if( equal_without_case( file, maps[ index ].m_file ) )
				return maps[ index ].m_name;
		}

		return file;
	}
}
