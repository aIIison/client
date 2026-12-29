#include "hud_options.h"

#include "elements/number_steps.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::hud {
	namespace {
		// in option_size, option_opacity, option_background's order. the size
		// takes any whole percent, so the editor's resize handle can snap;
		// its - and + still go by tens (option_steps).
		constexpr option_t common[]{
		    { "size", "Size", option_type_t::number, 100, 50, 200, 1, nullptr, 0, "%", nullptr },
		    { "opacity", "Opacity", option_type_t::number, 100, 20, 100, 10, nullptr, 0, "%", nullptr },
		    { "background", "Background", option_type_t::toggle, 1, 0, 1, 1, nullptr, 0, nullptr, nullptr },
		};
		static_assert( sizeof( common ) / sizeof( common[ 0 ] ) == common_option_count, "one row per common option" );

		// an option's id: up to 24 bytes, so a saved word stays short.
		constexpr std::size_t max_option_id{ 24 };

		// a choice with 1 to max_option_choices choices; true for any other option.
		bool valid_choices( const option_t& option ) noexcept {
			if( option.m_type != option_type_t::choice )
				return true;

			return option.m_choices && option.m_choice_count > 0 && option.m_choice_count <= max_option_choices;
		}

		// one of the element's own that goes under the common options.
		bool says_look( const option_t& option ) noexcept {
			return option.m_group && std::strcmp( option.m_group, look_group ) == 0;
		}

		// an "id=value" word into the values; one the table doesn't have or take is skipped.
		void read_word( const option_table_t& table, const std::string& word, option_values_t& values ) {
			const std::size_t equals = word.find( '=' );
			if( equals == std::string::npos )
				return;

			const std::size_t index = table.find( word.substr( 0, equals ).c_str( ) );
			if( index >= table.count( ) || index >= max_options )
				return;

			// a choice by its id, anything else a whole number.
			const option_t&   option = *table.at( index );
			const std::string value  = word.substr( equals + 1 );
			std::int32_t      parsed{ -1 };

			if( option.m_type == option_type_t::choice )
				parsed = find_choice( option, value );
			else if( !parse_whole( value.c_str( ), parsed ) || value.find( '.' ) != std::string::npos )
				parsed = -1;

			if( valid_value( option, parsed ) )
				values[ index ] = parsed;
		}
	}

	const option_t* common_options( ) noexcept {
		return common;
	}

	const option_t* option_table_t::at( std::size_t index ) const noexcept {
		if( index < common_option_count )
			return &common[ index ];

		index -= common_option_count;
		return m_options && index < m_count ? &m_options[ index ] : nullptr;
	}

	std::size_t option_table_t::find( const char* id ) const noexcept {
		for( std::size_t index = 0; id && index < count( ); ++index ) {
			const option_t* option = at( index );
			if( option && std::strcmp( option->m_id, id ) == 0 )
				return index;
		}

		return count( );
	}

	bool valid_value( const option_t& option, std::int32_t value ) noexcept {
		switch( option.m_type ) {
		case option_type_t::toggle:
			return value == 0 || value == 1;
		case option_type_t::choice:
			return value >= 0 && static_cast< std::size_t >( value ) < option.m_choice_count;
		case option_type_t::number: {
			const bool in_range = value >= option.m_minimum && value <= option.m_maximum;
			return option.m_step > 0 && in_range && ( value - option.m_minimum ) % option.m_step == 0;
		}
		}

		return false;
	}

	std::int32_t find_choice( const option_t& option, const std::string& id ) noexcept {
		for( std::size_t choice = 0; choice < option.m_choice_count; ++choice ) {
			if( id == option.m_choices[ choice ].m_id )
				return static_cast< std::int32_t >( choice );
		}

		return -1;
	}

	bool valid_options( const option_t* options, std::size_t count ) noexcept {
		if( count > max_element_options || ( !options && count ) )
			return false;

		const option_table_t table{ options, count };

		for( std::size_t index = 0; index < count; ++index ) {
			const option_t& option = options[ index ];
			if( !valid_identifier( option.m_id, 1, max_option_id ) || !option.m_label || !option.m_label[ 0 ] )
				return false;

			// the first option with this id has to be this one.
			if( table.find( option.m_id ) != common_option_count + index )
				return false;

			if( !valid_choices( option ) )
				return false;

			// its range and its default.
			if( option.m_type == option_type_t::number && option.m_minimum > option.m_maximum )
				return false;

			if( !valid_value( option, option.m_default ) )
				return false;

			// a heading that fits its row.
			if( option.m_group && ( !option.m_group[ 0 ] || std::strlen( option.m_group ) > max_group_heading ) )
				return false;
		}

		return true;
	}

	std::size_t option_in_row( const option_table_t& table, std::size_t row ) noexcept {
		if( row < common_option_count )
			return row;

		std::size_t next{ common_option_count };

		for( const bool look : { true, false } ) {
			for( std::size_t index = common_option_count; index < table.count( ); ++index ) {
				if( says_look( *table.at( index ) ) == look && next++ == row )
					return index;
			}
		}

		return table.count( );
	}

	const char* row_heading( const option_table_t& table, std::size_t row ) noexcept {
		const option_t* const option = table.at( option_in_row( table, row ) );
		if( !option )
			return "";

		if( row == 0 )
			return look_group;

		if( row < common_option_count || says_look( *option ) )
			return "";

		if( option->m_group )
			return option->m_group;

		// the first of the rest, when it starts no group of its own.
		const std::size_t before = option_in_row( table, row - 1 );
		return before < common_option_count || says_look( *table.at( before ) ) ? "Content" : "";
	}

	option_values_t default_values( const option_table_t& table ) noexcept {
		option_values_t values{ };

		for( std::size_t index = 0; index < table.count( ) && index < max_options; ++index )
			values[ index ] = table.at( index )->m_default;

		return values;
	}

	std::int32_t nearest_value( const option_t& option, double value ) noexcept {
		// how far into the range it is.
		const auto   minimum = static_cast< double >( option.m_minimum );
		const auto   maximum = static_cast< double >( option.m_maximum );
		const double offset  = std::clamp( value, minimum, maximum ) - minimum;

		// the closest step, and no step past the last one in the range.
		const auto         steps = static_cast< std::int32_t >( std::lround( offset / option.m_step ) );
		const std::int32_t last  = ( option.m_maximum - option.m_minimum ) / option.m_step;

		return option.m_minimum + std::min( steps, last ) * option.m_step;
	}

	bool parse_number( const option_t& option, const char* text, std::int32_t& value ) noexcept {
		// cut the unit off.
		std::string number = trim( text ? text : "" );
		number.erase( std::min( number.find_first_not_of( "+-.0123456789" ), number.size( ) ) );

		// the closest value the option takes.
		double typed{ };
		if( option.m_type != option_type_t::number || !parse_decimal( number.c_str( ), typed ) )
			return false;

		value = nearest_value( option, typed );
		return true;
	}

	std::int32_t step_value( const option_t& option, std::int32_t value, double steps ) noexcept {
		if( steps == 0.0 )
			return value;

		std::int32_t next = value;

		switch( option.m_type ) {
		case option_type_t::toggle:
			next = value ? 0 : 1;
			break;
		case option_type_t::choice:
			next = value + ( steps < 0.0 ? -1 : 1 );
			break;
		case option_type_t::number: {
			// the size by tens (Alt a whole percent); any other number
			// automatically (number_steps.h), never finer than its own step.
			const step_policy_t policy  = &option == &common[ option_size ] ? fixed_steps( 10.0 ) : step_policy_t{ };
			const double        stepped = step_number( value, steps, policy, option.m_minimum, option.m_maximum,
			                                           option.m_step );

			return nearest_value( option, stepped );
		}
		}

		return valid_value( option, next ) ? next : value;
	}

	std::string format_options( const option_table_t& table, const option_values_t& values ) {
		std::string text;

		for( std::size_t index = 0; index < table.count( ) && index < max_options; ++index ) {
			const option_t& option = *table.at( index );
			if( values[ index ] == option.m_default || !valid_value( option, values[ index ] ) )
				continue;

			// a choice by its id, anything else as the number it is.
			text += std::string{ " " } + option.m_id + "=";

			if( option.m_type == option_type_t::choice )
				text += option.m_choices[ values[ index ] ].m_id;
			else
				text += std::to_string( values[ index ] );
		}

		return text;
	}

	option_values_t parse_options( const option_table_t& table, const char* text ) {
		option_values_t values = default_values( table );

		if( !text )
			return values;

		// words split at spaces, each "id=value".
		std::string word;

		for( const char* character = text;; ++character ) {
			if( *character && *character != ' ' ) {
				word += *character;
				continue;
			}

			read_word( table, word, values );
			word.clear( );

			if( !*character )
				break;
		}

		return values;
	}

	std::string format_setting( const placement_t& placement, const option_table_t& table,
	                            const option_values_t& values ) {
		return format_placement( placement ) + format_options( table, values );
	}

	bool parse_setting( const char* text, const option_table_t& table, placement_t& placement,
	                    option_values_t& values ) {
		if( !text )
			return false;

		// the placement is the first four words.
		const char* end = text;
		for( std::size_t words = 0; *end && words < 4; ++words ) {
			while( *end == ' ' )
				++end;
			while( *end && *end != ' ' )
				++end;
		}

		// both are left alone when the placement can't be read.
		placement_t parsed = placement;
		if( !parse_placement( std::string{ text, static_cast< std::size_t >( end - text ) }.c_str( ), parsed ) )
			return false;

		placement = parsed;
		values    = parse_options( table, end );

		return true;
	}

	void format_value( const option_t& option, std::int32_t value, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		switch( option.m_type ) {
		case option_type_t::toggle:
			copy_text( buffer, size, value ? "On" : "Off" );

			return;
		case option_type_t::choice:
			copy_text( buffer, size, valid_value( option, value ) ? option.m_choices[ value ].m_label : "" );

			return;
		case option_type_t::number: {
			// a percent sign hugs its number; any other unit is spaced (docs/style.md, UI).
			const char* unit  = option.m_unit ? option.m_unit : "";
			const bool  close = !unit[ 0 ] || std::strcmp( unit, "%" ) == 0;
			std::snprintf( buffer, size, "%d%s%s", static_cast< int >( value ), close ? "" : " ", unit );

			return;
		}
		}
	}

	float scale_of( const option_values_t& values ) noexcept {
		return static_cast< float >( values[ option_size ] ) / 100.0f;
	}

	float opacity_of( const option_values_t& values ) noexcept {
		return static_cast< float >( values[ option_opacity ] ) / 100.0f;
	}

	bool panel_of( const option_values_t& values ) noexcept {
		return values[ option_background ] != 0;
	}
}
