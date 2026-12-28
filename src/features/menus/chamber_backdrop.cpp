#include "chamber_backdrop.h"

#include "board_maps.h"
#include "game_pictures.h"
#include "render/ui_images.h"
#include "text.h"
#include "ui_bind.h"

#include <cstdio>
#include <cstring>
#include <utility>

namespace p2sr {
	bool chamber_picture( const char* map, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return false;

		buffer[ 0 ] = '\0';

		// every official chamber has a picture, named by its board id.
		const char* id = map && map[ 0 ] ? boards::board_map_id( map ) : nullptr;
		if( !id )
			return false;

		// a cut path would load nothing.
		const int written = std::snprintf( buffer, size, "/p2sr/theme/chambers/%s.jpg", id );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return false;
		}

		return true;
	}

	bool ChamberBackdrop::bind( Ui& ui, ui_model_t model ) {
		layer_t&       first  = m_layers[ 0 ];
		layer_t&       second = m_layers[ 1 ];
		model_binder_t bind{ ui, model };

		bind.value( "backdrop_a", first.m_decorator );
		bind.value( "backdrop_b", second.m_decorator );
		bind.value( "backdrop_front", m_front );
		bind.value( "backdrop_motion_a", first.m_motion );
		bind.value( "backdrop_motion_b", second.m_motion );
		bind.value( "backdrop_pictured", m_pictured );

		return bind.m_bound;
	}

	bool ChamberBackdrop::apply( const char* picture, bool force ) {
		if( !picture )
			picture = "";

		if( !force && std::strcmp( picture, m_shown ) == 0 )
			return false;

		// the back layer takes the picture while it is hidden, then fades in
		// over the front one; the old front keeps drifting as it fades out.
		layer_t& layer = m_layers[ m_front == 0 ? 1 : 0 ];

		// a picture made at run time is its own source.
		if( run_time_source( picture ) )
			copy_text( layer.m_picture, picture );
		else if( !chamber_picture( picture, layer.m_picture, sizeof( layer.m_picture ) ) && picture[ 0 ] )
			chamber_picture( plain_chamber, layer.m_picture, sizeof( layer.m_picture ) );

		m_pictured = layer.m_picture[ 0 ] != '\0';
		if( m_pictured )
			std::snprintf( layer.m_decorator, sizeof( layer.m_decorator ), "image( %s cover center center )", layer.m_picture );
		else
			copy_text( layer.m_decorator, "none" );

		// a new value restarts the layer's drift animation from its start.
		if( m_cycling )
			layer.m_motion = layer.m_motion == 1 ? 2 : 1;
		else
			layer.m_motion = 0;

		// bring it to the front.
		m_front = m_front == 0 ? 1 : 0;
		copy_text( m_shown, picture );

		return true;
	}

	bool ChamberBackdrop::show( const char* picture ) {
		m_has_pending = false;
		return apply( picture, false );
	}

	bool ChamberBackdrop::select( const char* picture ) {
		if( !picture )
			picture = "";

		if( std::strcmp( picture, m_has_pending ? m_pending : m_shown ) == 0 )
			return false;

		// the first change after a quiet moment shows at once, the next ones wait (tick).
		const bool settled = m_quiet >= settle_seconds;
		m_quiet            = 0.0f;

		if( settled )
			return show( picture );

		copy_text( m_pending, picture );
		m_has_pending = true;

		return false;
	}

	bool ChamberBackdrop::clear( ) {
		for( layer_t& layer : m_layers ) {
			layer.m_picture[ 0 ] = '\0';
			layer.m_motion       = 0;
			copy_text( layer.m_decorator, "none" );
		}

		m_shown[ 0 ]  = '\0';
		m_pictured    = false;
		m_has_pending = false;
		m_cycling     = false;

		return true;
	}

	bool ChamberBackdrop::holds( const char* source ) const noexcept {
		if( !source[ 0 ] )
			return false;

		if( m_has_pending && std::strcmp( source, m_pending ) == 0 )
			return true;

		return std::strcmp( source, m_layers[ 0 ].m_picture ) == 0 || std::strcmp( source, m_layers[ 1 ].m_picture ) == 0;
	}

	const char* ChamberBackdrop::next_slide( ) {
		const char* picture = m_pictures ? m_pictures->next( ) : "";
		if( picture[ 0 ] )
			return picture;

		const std::uint8_t chamber = m_order[ m_next % m_order.size( ) ];
		++m_next;

		return cm_maps[ chamber ].m_file;
	}

	// a Fisher-Yates shuffle on xorshift32: no repeats until every chamber has shown.
	void ChamberBackdrop::shuffle( std::uint32_t seed ) noexcept {
		for( std::size_t index = 0; index < m_order.size( ); ++index )
			m_order[ index ] = static_cast< std::uint8_t >( index );

		// xorshift never leaves zero.
		constexpr std::uint32_t seed_for_zero{ 0x9E3779B9 };

		std::uint32_t state = seed ? seed : seed_for_zero;

		for( std::size_t index = m_order.size( ) - 1; index > 0; --index ) {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			std::swap( m_order[ index ], m_order[ state % ( index + 1 ) ] );
		}
	}

	// a map's chamber moves to the front of the order.
	void ChamberBackdrop::lead_with( const char* map ) noexcept {
		for( std::uint8_t& chamber : m_order ) {
			if( std::strcmp( cm_maps[ chamber ].m_file, map ) == 0 ) {
				std::swap( m_order[ 0 ], chamber );
				return;
			}
		}
	}

	bool ChamberBackdrop::start_slideshow( const char* first, std::uint32_t seed, bool cycle,
	                                       GamePictures* pictures ) {
		m_pictures = pictures;
		shuffle( seed );

		// the last chamber played leads, when it has a picture.
		char picture[ 48 ];

		if( chamber_picture( first, picture, sizeof( picture ) ) )
			lead_with( first );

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

		// the list stopped: its picture shows.
		if( m_has_pending && m_quiet >= settle_seconds ) {
			m_has_pending = false;
			changed       = apply( m_pending, false );
		}

		// time for the next slide?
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
