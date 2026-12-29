#include "hud_elements.h"

#include <cmath>
#include <iterator>

// the HUD's speed element: the player's speed, its horizontal and vertical parts, and the meter.
namespace p2sr::hud {
	namespace {
		constexpr option_t speed_table[]{
		    on( "meter", "Meter" ),
		    on( "horizontal", "Horizontal speed" ),
		    on( "vertical", "Vertical speed" ),
		    { "meter_full", "Meter full at", option_type_t::number, static_cast< std::int32_t >( meter_speed ), 100,
		      2000, 50, nullptr, 0, "u/s", nullptr },
		};

		// the value's index of the option the HUD itself reads.
		constexpr std::size_t speed_meter_full{ common_option_count + 3 };

		// the numbers' widths, in m_speed_fits' order.
		constexpr const char* speed_width_ids[]{ "speed", "horizontal", "vertical" };

		// the characters a whole number shows: its digits and a sign.
		std::size_t digit_count( std::int32_t value ) noexcept {
			std::size_t   count    = value < 0 ? 2 : 1;
			std::uint32_t quotient = value < 0 ? 0u - static_cast< std::uint32_t >( value )
			                                   : static_cast< std::uint32_t >( value );
			while( quotient >= 10 ) {
				quotient /= 10;
				++count;
			}

			return count;
		}
	}

	const option_table_t speed_options{ speed_table, std::size( speed_table ) };

	std::int32_t meter_fill( double speed, float full ) noexcept {
		const double part = full > 0.0f ? speed / full * 100.0 : 100.0;
		return static_cast< std::int32_t >( part > 100.0 ? 100 : std::lround( part ) );
	}

	void speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical,
	                   std::int32_t& fill, float full ) noexcept {
		const double flat = std::sqrt( static_cast< double >( velocity.m_x ) * velocity.m_x +
		                               static_cast< double >( velocity.m_y ) * velocity.m_y );
		const double all  = std::sqrt( flat * flat + static_cast< double >( velocity.m_z ) * velocity.m_z );
		total             = static_cast< std::int32_t >( std::lround( all ) );
		horizontal        = static_cast< std::int32_t >( std::lround( flat ) );
		vertical          = static_cast< std::int32_t >( std::lround( velocity.m_z ) );
		fill              = meter_fill( all, full );
	}

	void Hud::bind_speed( model_binder_t& bind ) {
		bind.value( "speed", m_speed );
		bind.value( "horizontal", m_horizontal );
		bind.value( "vertical", m_vertical );
		bind.value( "fill", m_fill );
	}

	void Hud::bind_speed_widths( model_binder_t& bind ) {
		m_speed_fits = { };
		ui_field_t widths[ std::size( speed_width_ids ) ]{ };

		for( std::size_t value = 0; value < std::size( widths ); ++value )
			widths[ value ] = { speed_width_ids[ value ], ui_value_t::integer,
			                    value * sizeof( fit_t ) + offsetof( fit_t, m_width ), 0 };

		bind.list( "speed_widths", widths, &m_speed_fits, m_view_rows );
	}

	void Hud::speed_options_changed( const option_values_t& before, const option_values_t& view ) {
		if( before[ speed_meter_full ] == view[ speed_meter_full ] )
			return;

		m_fill = meter_fill( m_speed, static_cast< float >( view[ speed_meter_full ] ) );
		push( "fill" );
	}

	// worked out every frame (p2sr_hud reads it), pushed only
	// while its element shows, and all of it on the frame it comes on:
	// a push to a hidden document makes it lay out again.
	void Hud::update_speed( const vector_t& velocity, bool known_changed ) {
		// what the speed is now.
		std::int32_t total{ }, horizontal{ }, vertical{ }, fill{ };
		speed_values( velocity, total, horizontal, vertical, fill,
		              static_cast< float >( m_views[ speed_element ][ speed_meter_full ] ) );

		// is it on, and did it only just come on?
		const bool speed_shown = element_shown( speed_element );
		const bool speed_all   = speed_shown && ( !m_speed_live || m_first );
		m_speed_live           = speed_shown;

		const std::int32_t    values[]{ total, horizontal, vertical, fill };
		std::int32_t* const   shown[]{ &m_speed, &m_horizontal, &m_vertical, &m_fill };
		constexpr const char* names[]{ "speed", "horizontal", "vertical", "fill" };

		for( std::size_t value = 0; value < 4; ++value ) {
			const bool moved = *shown[ value ] != values[ value ];
			*shown[ value ]  = values[ value ];

			if( speed_shown && ( moved || speed_all ) )
				push( names[ value ] );

			// the numbers have widths, the meter's fill has none.
			const bool reads_anew = moved || speed_all || known_changed;
			if( value >= m_speed_fits.size( ) || !reads_anew )
				continue;

			const std::size_t length = m_reading_known ? digit_count( values[ value ] ) : 1;
			if( fit_length( m_speed_fits[ value ], length, m_clock, speed_all ) && speed_shown )
				push( "speed_widths" );

			m_widths_moved = true;
		}
	}
}
