#include "chamber_backdrop.h"

#include "board_maps.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr {
	bool chamber_picture( const char* map, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return false;

		buffer[ 0 ] = '\0';

		// every official chamber has a picture, named by its board id.
		const char* id = map && map[ 0 ] ? boards::board_map_id( map ) : nullptr;
		if( !id )
			return false;

		const int written = std::snprintf( buffer, size, "/p2sr/theme/chambers/%s.jpg", id );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return false;
		}

		return true;
	}

	bool ChamberBackdrop::bind( Ui& ui, ui_model_t model ) {
		layer_t& first  = m_layers[ 0 ];
		layer_t& second = m_layers[ 1 ];

		return ui.bind_text( model, "backdrop_a", first.m_decorator, sizeof( first.m_decorator ) ) &&
		       ui.bind_text( model, "backdrop_b", second.m_decorator, sizeof( second.m_decorator ) ) &&
		       ui.bind_integer( model, "backdrop_front", &m_front ) &&
		       ui.bind_text( model, "backdrop_name_a", first.m_name, sizeof( first.m_name ) ) &&
		       ui.bind_text( model, "backdrop_name_b", second.m_name, sizeof( second.m_name ) ) &&
		       ui.bind_integer( model, "backdrop_motion_a", &first.m_motion ) &&
		       ui.bind_integer( model, "backdrop_motion_b", &second.m_motion ) &&
		       ui.bind_toggle( model, "backdrop_pictured", &m_pictured );
	}

	bool ChamberBackdrop::apply( const char* map, bool force ) {
		if( !map )
			map = "";

		if( !force && std::strcmp( map, m_map ) == 0 )
			return false;

		// the back layer takes the picture while it is hidden, then fades in
		// over the front one; the old front keeps drifting as it fades out.
		layer_t& layer = m_layers[ m_front == 0 ? 1 : 0 ];
		char     picture[ 48 ];

		m_pictured = chamber_picture( map, picture, sizeof( picture ) );
		if( m_pictured )
			std::snprintf( layer.m_decorator, sizeof( layer.m_decorator ), "image( %s cover center center )", picture );
		else
			copy_text( layer.m_decorator, "none" );

		const cm_map_t* chamber = find_cm_map( map );
		copy_text( layer.m_name, chamber ? chamber->m_name : "" );

		// a new value restarts the layer's drift animation from its start.
		if( m_cycling )
			layer.m_motion = layer.m_motion == 1 ? 2 : 1;
		else
			layer.m_motion = 0;

		m_front = m_front == 0 ? 1 : 0;
		copy_text( m_map, map );

		return true;
	}

	bool ChamberBackdrop::show( const char* map ) {
		m_has_pending = false;
		return apply( map, false );
	}

	bool ChamberBackdrop::select( const char* map ) {
		if( !map )
			map = "";

		if( std::strcmp( map, m_has_pending ? m_pending : m_map ) == 0 )
			return false;

		const bool settled = m_quiet >= settle_seconds;
		m_quiet            = 0.0f;

		if( settled )
			return show( map );

		copy_text( m_pending, map );
		m_has_pending = true;

		return false;
	}

	const char* ChamberBackdrop::next_slide( ) noexcept {
		const std::uint8_t chamber = m_order[ m_next % m_order.size( ) ];
		++m_next;

		return cm_maps[ chamber ].m_file;
	}

	bool ChamberBackdrop::start_slideshow( const char* first, std::uint32_t seed, bool cycle ) {
		// a Fisher-Yates shuffle on xorshift32: no repeats until every
		// chamber has shown.
		for( std::size_t index = 0; index < m_order.size( ); ++index )
			m_order[ index ] = static_cast< std::uint8_t >( index );

		std::uint32_t state = seed ? seed : 0x9E3779B9u;

		for( std::size_t index = m_order.size( ) - 1; index > 0; --index ) {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			const std::size_t  other = state % ( index + 1 );
			const std::uint8_t swap  = m_order[ index ];
			m_order[ index ]         = m_order[ other ];
			m_order[ other ]         = swap;
		}

		// the Continue card's chamber leads, when it has a picture.
		char picture[ 48 ];

		if( chamber_picture( first, picture, sizeof( picture ) ) ) {
			for( std::size_t index = 0; index < m_order.size( ); ++index ) {
				if( std::strcmp( cm_maps[ m_order[ index ] ].m_file, first ) == 0 ) {
					const std::uint8_t swap = m_order[ 0 ];
					m_order[ 0 ]            = m_order[ index ];
					m_order[ index ]        = swap;
					break;
				}
			}
		}

		m_cycling     = cycle;
		m_has_pending = false;
		m_next        = 0;
		m_slide       = 0.0f;

		// forced: coming back to the menu restarts the drift even when the
		// same chamber leads.
		return apply( next_slide( ), true );
	}

	bool ChamberBackdrop::stop( ) {
		m_cycling              = false;
		m_has_pending          = false;
		m_layers[ 0 ].m_motion = 0;
		m_layers[ 1 ].m_motion = 0;

		return true;
	}

	bool ChamberBackdrop::tick( float seconds ) {
		bool changed{ };
		m_quiet += seconds;

		if( m_has_pending && m_quiet >= settle_seconds ) {
			m_has_pending = false;
			changed       = apply( m_pending, false );
		}

		if( m_cycling ) {
			m_slide += seconds;

			if( m_slide >= slide_seconds ) {
				m_slide = 0.0f;
				changed = apply( next_slide( ), false ) || changed;
			}
		}

		return changed;
	}
}
