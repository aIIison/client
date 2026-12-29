#include "hud_readout_element.h"

#include "report.h"

namespace p2sr::hud {
	namespace {
		constexpr option_t decimals_option{ "decimals",
		                                    "Decimals (run max 2)",
		                                    option_type_t::number,
		                                    2,
		                                    0,
		                                    static_cast< std::int32_t >( max_readout_decimals ),
		                                    1,
		                                    nullptr,
		                                    0,
		                                    nullptr,
		                                    nullptr };
	}

	void ReadoutElement::axes( const option_t& first, const option_t& second, const option_t& third ) {
		std::size_t axis = 0;

		for( const option_t* const shows : { &first, &second, &third } ) {
			option( *shows, m_shows[ axis ] );
			number( shows->m_id, m_axes[ axis ].m_text );
			++axis;
		}

		option( decimals_option, m_decimals );
	}

	void ReadoutElement::look( ) {
		option( title_option );
		option( labels_option );
		option( layout_option );
	}

	void ReadoutElement::update( const hud_frame_t& frame ) {
		const run_mode_t  mode     = frame.m_practice ? run_mode_t::practice : run_mode_t::run;
		const std::size_t decimals = shown_decimals( static_cast< std::size_t >( m_decimals ), mode );

		// with other places even the same value has another text.
		const bool again = fresh( ) || decimals != m_shown_decimals;
		m_shown_decimals = decimals;

		vector_t    value{ };
		const bool  known = frame.m_player.m_known && read( frame.m_player, value );
		const float values[]{ value.m_x, value.m_y, value.m_z };

		for( std::size_t axis = 0; axis < m_axes.size( ); ++axis ) {
			if( m_shows[ axis ] )
				read_axis( m_axes[ axis ], values[ axis ], known, decimals, again );
		}
	}

	void ReadoutElement::report( Report& report ) const {
		HudElementBase::report( report );

		// a run shows fewer places than the option asks for.
		report.value( "decimals_shown", static_cast< int >( m_shown_decimals ) );
	}
}
