#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <type_traits>

namespace p2sr::sdk {

	// the public SDK's fieldtype_t values a variant_t can carry (datamap.h).
	enum class fieldtype_t : std::int32_t {
		void_type      = 0,
		float_type     = 1,
		string_type    = 2,
		vector_type    = 3,
		integer_type   = 5,
		boolean_type   = 6,
		short_type     = 7,
		character_type = 8,
		color32_type   = 9,
		embedded_type  = 10,
		ehandle_type   = 13,
		position_type  = 15,
		time_type      = 16,
		tick_type      = 17,
	};

	// variant_t, the value an entity input carries: a 12-byte union, an entity handle and the field type (the public
	// SDK's variant_t.h). its own copy constructor decides how it is passed: MSVC puts it among the arguments, GCC
	// passes a hidden pointer to a copy the caller made.
	struct variant_t {
		union {
			bool         bVal;
			const char*  iszVal;
			std::int32_t iVal;
			float        flVal;
			float        vecVal[ 3 ]{ };
			std::uint8_t rgbaVal[ 4 ];
		};

		std::uint32_t eVal{ };
		fieldtype_t   fieldType{ };

		variant_t( ) = default;

		variant_t( const variant_t& other ) noexcept : eVal( other.eVal ), fieldType( other.fieldType ) {
			std::copy( std::begin( other.vecVal ), std::end( other.vecVal ), std::begin( vecVal ) );
		}

		variant_t& operator=( const variant_t& ) = delete;
	};

	static_assert( sizeof( variant_t ) == 20, "variant_t ABI changed" );
	static_assert( !std::is_trivially_copy_constructible_v< variant_t >, "variant_t is passed as the game passes it" );

}
