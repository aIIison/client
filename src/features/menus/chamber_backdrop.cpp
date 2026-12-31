#include "chamber_backdrop.h"

#include "board_maps.h"
#include "game_pictures.h"
#include "render/ui_images.h"
#include "text.h"
#include "ui_backend.h"
#include "ui_bind.h"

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

		// a cut path would load nothing.
		const int written = std::snprintf( buffer, size, "/p2sr/theme/chambers/%s.jpg", id );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return false;
		}

		return true;
	}

	ChamberBackdrop* ChamberBackdrop::m_first{ };

	ChamberBackdrop::ChamberBackdrop( ) noexcept : m_next{ m_first } {
		m_first = this;
	}

	ChamberBackdrop::~ChamberBackdrop( ) {
		ChamberBackdrop** link = &m_first;
		while( *link != this )
			link = &( *link )->m_next;

		*link = m_next;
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

	namespace {
		// the game's own stands in for a map without a picture, and for none.
		const char* one_that_shows( const char* picture ) noexcept {
			char chamber[ 48 ];

			const bool own = picture && ( run_time_source( picture ) || chamber_picture( picture, chamber, sizeof( chamber ) ) );
			return own ? picture : game_picture( );
		}

		// a chamber's picture takes 8 MB while it is loaded, so none stays after it showed. one made at run time is its
		// owner's to remove.
		void free_chamber( const char* picture ) {
			if( picture[ 0 ] && !run_time_source( picture ) )
				release_ui_texture( picture );
		}
	}

	void ChamberBackdrop::fill( layer_t& layer, const char* picture ) {
		char before[ sizeof( layer.m_picture ) ];
		copy_text( before, layer.m_picture );

		// a picture made at run time is its own source.
		if( run_time_source( picture ) )
			copy_text( layer.m_picture, picture );
		else
			chamber_picture( picture, layer.m_picture, sizeof( layer.m_picture ) );

		if( !holds( before ) )
			free_chamber( before );

		m_pictured = layer.m_picture[ 0 ] != '\0';
		if( m_pictured )
			std::snprintf( layer.m_decorator, sizeof( layer.m_decorator ), "image( %s cover center center )", layer.m_picture );
		else
			copy_text( layer.m_decorator, "none" );

		copy_text( m_shown, picture );
	}

	bool ChamberBackdrop::apply( const char* picture, bool force ) {
		if( !force && std::strcmp( picture, m_shown ) == 0 )
			return false;

		// the back layer takes the picture while it is hidden, then fades in
		// over the front one; the old front keeps drifting as it fades out.
		layer_t& layer = m_layers[ m_front == 0 ? 1 : 0 ];
		fill( layer, picture );

		// a new value restarts the layer's drift animation from its start.
		if( m_pictures )
			layer.m_motion = layer.m_motion == 1 ? 2 : 1;
		else
			layer.m_motion = 0;

		// bring it to the front.
		m_front = m_front == 0 ? 1 : 0;
		return true;
	}

	bool ChamberBackdrop::show( const char* picture ) {
		m_has_pending = false;
		return apply( one_that_shows( picture ), false );
	}

	bool ChamberBackdrop::place( const char* picture ) {
		m_has_pending = false;
		picture       = one_that_shows( picture );

		if( std::strcmp( picture, m_shown ) == 0 )
			return false;

		fill( m_layers[ m_front ], picture );
		return true;
	}

	bool ChamberBackdrop::select( const char* picture ) {
		picture = one_that_shows( picture );

		if( std::strcmp( picture, m_has_pending ? m_pending : m_shown ) == 0 )
			return false;

		// the first change after a quiet moment shows at once, the next ones wait (tick).
		m_at_once = m_quiet >= settle_seconds;
		m_quiet   = 0.0f;

		copy_text( m_pending, picture );
		m_has_pending = true;

		return show_pending( );
	}

	bool ChamberBackdrop::show_pending( ) {
		const bool due = m_at_once || m_quiet >= settle_seconds;
		if( !m_has_pending || !due || !loaded( m_pending ) )
			return false;

		m_has_pending = false;
		return apply( m_pending, false );
	}

	bool ChamberBackdrop::loaded( const char* picture ) const {
		char file[ 48 ];
		if( run_time_source( picture ) || !chamber_picture( picture, file, sizeof( file ) ) )
			return true;

		return holds( file ) || UiBackend::instance( ).picture_ready( file );
	}

	bool ChamberBackdrop::clear( ) {
		for( layer_t& layer : m_layers ) {
			free_chamber( layer.m_picture );
			layer.m_picture[ 0 ] = '\0';
			layer.m_motion       = 0;
			copy_text( layer.m_decorator, "none" );
		}

		m_shown[ 0 ]  = '\0';
		m_pictured    = false;
		m_has_pending = false;
		m_pictures    = nullptr;

		return true;
	}

	bool ChamberBackdrop::holds( const char* source ) const noexcept {
		if( !source[ 0 ] )
			return false;

		if( m_has_pending && std::strcmp( source, m_pending ) == 0 )
			return true;

		return std::strcmp( source, m_layers[ 0 ].m_picture ) == 0 || std::strcmp( source, m_layers[ 1 ].m_picture ) == 0;
	}

	bool ChamberBackdrop::held_by_any( const char* source ) noexcept {
		for( const ChamberBackdrop* backdrop = m_first; backdrop; backdrop = backdrop->m_next ) {
			if( backdrop->holds( source ) )
				return true;
		}

		return false;
	}

	bool ChamberBackdrop::start_slideshow( GamePictures& pictures ) {
		m_pictures    = &pictures;
		m_has_pending = false;
		m_slide       = 0.0f;

		// forced: coming back to the menu restarts the drift even with the same picture.
		pictures.next( );
		return apply( game_picture( ), true );
	}

	bool ChamberBackdrop::stop( ) {
		m_pictures             = nullptr;
		m_has_pending          = false;
		m_layers[ 0 ].m_motion = 0;
		m_layers[ 1 ].m_motion = 0;

		return true;
	}

	bool ChamberBackdrop::tick( float seconds ) {
		m_quiet += seconds;
		bool changed = show_pending( );

		if( !m_pictures )
			return changed;

		// time for the next slide? the first one may still have been on its way.
		m_slide += seconds;

		if( m_slide >= slide_seconds || !m_shown[ 0 ] || !m_pictures->fits( ) ) {
			m_slide = 0.0f;
			m_pictures->next( );
			changed = apply( game_picture( ), false ) || changed;
		}

		return changed;
	}
}
