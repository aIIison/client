#include "demo_send_props.h"

#include <cmath>

// one networked value, read as its send prop says it was packed.
namespace p2sr::demos {
	namespace {
		// the step between two props that ends an update.
		constexpr std::uint32_t last_step{ 0xFFF };

		float read_float_prop( message_bits_t& bits, const send_prop_t& prop ) noexcept {
			const std::uint32_t flags = prop.m_flags;

			// is it packed in a way of its own?
			if( flags & sdk::SPROP_COORD )
				return bits.read_coord( );

			if( flags & ( sdk::SPROP_COORD_MP | sdk::SPROP_COORD_MP_LOWPRECISION | sdk::SPROP_COORD_MP_INTEGRAL ) )
				return bits.read_coord_mp( ( flags & sdk::SPROP_COORD_MP_INTEGRAL ) != 0,
				                           ( flags & sdk::SPROP_COORD_MP_LOWPRECISION ) != 0 );

			if( flags & sdk::SPROP_NOSCALE )
				return bits.read_float( );

			if( flags & sdk::SPROP_NORMAL )
				return bits.read_normal( );

			if( cell_coded( prop ) )
				return bits.read_cell( prop.m_bits, ( flags & sdk::SPROP_CELL_COORD_INTEGRAL ) != 0,
				                       ( flags & sdk::SPROP_CELL_COORD_LOWPRECISION ) != 0 );

			// else it is a step between its lowest and highest value.
			const std::uint32_t value = bits.read( prop.m_bits );
			const double        steps = std::ldexp( 1.0, static_cast< int >( prop.m_bits ) ) - 1.0;

			return prop.m_low +
			       static_cast< float >( ( prop.m_high - prop.m_low ) * ( steps > 0.0 ? value / steps : 0.0 ) );
		}

		void read_vector_prop( message_bits_t& bits, const send_prop_t& prop, vector_t& value ) noexcept {
			value.m_x = read_float_prop( bits, prop );
			value.m_y = read_float_prop( bits, prop );

			// a unit vector only sends z's sign.
			if( prop.m_flags & sdk::SPROP_NORMAL )
				value.m_z = bits.read_normal_z( value.m_x, value.m_y );
			else
				value.m_z = read_float_prop( bits, prop );
		}

		// a string's length, then its letters: cut to fit, but all of them read.
		void read_string_prop( message_bits_t& bits, prop_value_t& value ) noexcept {
			const std::uint32_t length = bits.read( sdk::DT_MAX_STRING_BITS );
			std::uint32_t       kept{ };

			for( std::uint32_t at = 0; at < length; ++at ) {
				const auto letter = static_cast< char >( bits.read( 8 ) );

				if( kept + 1 < sizeof( value.m_text ) )
					value.m_text[ kept++ ] = letter;
			}

			value.m_text[ kept ] = '\0';
		}

		// an array's values, which nobody needs: read only to get past them.
		bool read_array_prop( message_bits_t& bits, const send_prop_t& prop ) noexcept {
			if( !prop.m_element )
				return false;

			const std::uint32_t count = bits.read( floor_log2( prop.m_elements ) + 1 );
			prop_value_t        element{ };

			for( std::uint32_t index = 0; index < count && !bits.over( ); ++index ) {
				if( !read_prop( bits, *prop.m_element, element ) )
					return false;
			}

			return true;
		}

		// a whole number of up to 64 bits: its low 32 come first.
		std::int64_t read_long_prop( message_bits_t& bits, const send_prop_t& prop ) noexcept {
			const std::uint32_t low  = bits.read( prop.m_bits < 32 ? prop.m_bits : 32 );
			const std::uint32_t high = prop.m_bits > 32 ? bits.read( prop.m_bits - 32 ) : 0u;

			return static_cast< std::int64_t >( static_cast< std::uint64_t >( high ) << 32 | low );
		}

		// a step of 5 bits and 0, 2, 4 or 7 more: the two bits above the five say which.
		std::uint32_t read_long_step( message_bits_t& bits ) noexcept {
			const std::uint32_t step = bits.read( 7 );

			switch( step & 96u ) {
			case 32:
				return ( step & ~96u ) | bits.read( 2 ) << 5;

			case 64:
				return ( step & ~96u ) | bits.read( 4 ) << 5;

			case 96:
				return ( step & ~96u ) | bits.read( 7 ) << 5;

			default:
				return step;
			}
		}
	}

	bool read_prop( message_bits_t& bits, const send_prop_t& prop, prop_value_t& value ) noexcept {
		switch( prop.m_type ) {
		case sdk::DPT_Int:
			if( prop.m_flags & sdk::SPROP_UNSIGNED )
				value.m_integer = bits.read( prop.m_bits );
			else
				value.m_integer = bits.read_signed( prop.m_bits );

			return true;

		case sdk::DPT_Float:
			value.m_float = read_float_prop( bits, prop );
			return true;

		case sdk::DPT_Vector:
			read_vector_prop( bits, prop, value.m_vector );
			return true;

		case sdk::DPT_VectorXY:
			value.m_vector.m_x = read_float_prop( bits, prop );
			value.m_vector.m_y = read_float_prop( bits, prop );
			return true;

		case sdk::DPT_String:
			read_string_prop( bits, value );
			return true;

		case sdk::DPT_Array:
			return read_array_prop( bits, prop );

		case sdk::DPT_Int64:
			value.m_integer = read_long_prop( bits, prop );
			return true;

		default:
			return false;
		}
	}

	std::int32_t read_field( message_bits_t& bits, std::int32_t last, bool new_way ) noexcept {
		// is it the very next one?
		if( new_way && bits.bit( ) )
			return last + 1;

		// else how many it passes over, in 3 bits or more.
		const bool          short_step = new_way && bits.bit( );
		const std::uint32_t step       = short_step ? bits.read( 3 ) : read_long_step( bits );

		if( step == last_step )
			return -1;

		return last + 1 + static_cast< std::int32_t >( step );
	}

	bool cell_coded( const send_prop_t& prop ) noexcept {
		return ( prop.m_flags &
		         ( sdk::SPROP_CELL_COORD | sdk::SPROP_CELL_COORD_LOWPRECISION | sdk::SPROP_CELL_COORD_INTEGRAL ) ) != 0;
	}

	std::int32_t handle_index( const prop_value_t& value ) noexcept {
		if( static_cast< std::uint64_t >( value.m_integer ) == sdk::INVALID_NETWORKED_EHANDLE_VALUE )
			return -1;

		return static_cast< std::int32_t >( value.m_integer & ( sdk::MAX_EDICTS - 1 ) );
	}
}
