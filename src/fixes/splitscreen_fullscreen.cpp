#include "splitscreen_fullscreen.h"

#include "console.h"
#include "fixes_signatures.h"

namespace p2sr {

	SplitscreenFullscreen* SplitscreenFullscreen::m_instance{ };

	void fullscreen_rects( int controlled, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height, splitscreen_rect_t ( &rects )[ 2 ] ) noexcept {
		const int shown          = controlled == 1 ? 1 : 0;
		const int hidden         = 1 - shown;
		rects[ shown ].m_x       = x;
		rects[ shown ].m_y       = y;
		rects[ shown ].m_width   = width;
		rects[ shown ].m_height  = height;
		rects[ hidden ].m_x      = x + width;
		rects[ hidden ].m_y      = y + height;
		rects[ hidden ].m_width  = 1;
		rects[ hidden ].m_height = 1;
	}

	SplitscreenFullscreen::~SplitscreenFullscreen( ) {
		remove( );
	}

	bool SplitscreenFullscreen::install( const portal2_modules_t& modules, const ConsoleCommandRegistry& commands ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || installed( ) || !modules.m_client || !game || !game->splitscreen_layout || !game->split_view_player )
			return false;

		// the layout stores the whole screen's rect first, right after the
		// two slots' viewports (docs/re/splitscreen.md).
		const Address layout     = modules.m_client.find( game->splitscreen_layout );
		const Address full_rect  = layout ? layout.operand( game->xref_splitscreen_full_rect ) : Address{ };
		const Address rects      = full_rect ? full_rect.sub( 2 * sizeof( splitscreen_rect_t ) ) : Address{ };
		const Address view       = modules.m_client.find( game->split_view_player );
		const Address local_mask = view ? view.operand( game->xref_split_view_local_mask ) : Address{ };
		if( !modules.m_client.contains( rects, 2 * sizeof( splitscreen_rect_t ) + 4 * sizeof( std::int32_t ) ) ||
		    !modules.m_client.contains( local_mask, sizeof( std::uint32_t ) ) )
			return false;

		m_rects           = rects.as< splitscreen_rect_t* >( );
		m_local_slot_mask = local_mask.as< const std::uint32_t* >( );
		m_force_user      = commands.find_variable( "in_forceuser" );
		m_reported        = -1;
		m_instance        = this;
		if( !m_layout.install( layout.as< void* >( ), game->splitscreen_layout_prologue, reinterpret_cast< void* >( &Layout ) ) ) {
			remove( );
			return false;
		}
		m_original = reinterpret_cast< layout_fn_t >( m_layout.trampoline( ) );
		return true;
	}

	void SplitscreenFullscreen::remove( ) {
		m_layout.remove( );
		m_original        = nullptr;
		m_rects           = nullptr;
		m_local_slot_mask = nullptr;
		m_force_user      = nullptr;
		if( m_instance == this )
			m_instance = nullptr;
	}

	void* P2SR_CDECL SplitscreenFullscreen::Layout( int count, int x, int y, int width, int height ) {
		SplitscreenFullscreen* self = m_instance;
		if( !self || !self->m_original )
			return nullptr;

		void* const result = self->m_original( count, x, y, width, height );
		// two local players: split-screen coop. a remote partner's view
		// (online coop) is a slot that isn't local.
		if( !self->enabled( ) || count != 2 || ( *self->m_local_slot_mask & 3u ) != 3u ) {
			self->m_reported = -1;
			return result;
		}

		const int controlled              = self->m_force_user && self->m_force_user->value_integer( ) == 1 ? 1 : 0;
		splitscreen_rect_t( &rects )[ 2 ] = *reinterpret_cast< splitscreen_rect_t( * )[ 2 ] >( self->m_rects );
		fullscreen_rects( controlled, x, y, width, height, rects );
		// one line when the shown robot changes; the game tests read it.
		if( self->m_reported != controlled ) {
			self->m_reported = controlled;
			console_print( "[p2sr] ss_fullscreen_active: robot %d fills the screen\n", controlled + 1 );
		}
		return result;
	}

}
