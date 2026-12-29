#include "point_list.h"

#include "display_format.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace p2sr::takeover {
	PointList::PointList( ) : m_labels( max_points ), m_choices( choice_count ) {
		m_choices[ 0 ] = { own_point_id, own_point_name };
	}

	void PointList::set( std::vector< run_point_t > points ) {
		m_points = std::move( points );
		std::fill( m_choices.begin( ) + 1, m_choices.end( ), setting_choice_t{ } );

		for( std::size_t index = 0; index < m_points.size( ); ++index ) {
			char* text = m_labels[ index ].m_text;
			char  time[ 16 ];

			display::format_time( m_points[ index ].m_ticks, time, sizeof( time ) );
			std::snprintf( text, label_size, "%s %s", time, m_points[ index ].m_name );

			m_choices[ index + 1 ] = { text, text };
		}
	}

	const run_point_t* PointList::find( const char* id ) const noexcept {
		for( std::size_t index = 0; index < m_points.size( ); ++index ) {
			if( std::strcmp( m_choices[ index + 1 ].m_id, id ) == 0 )
				return &m_points[ index ];
		}

		return nullptr;
	}
}
