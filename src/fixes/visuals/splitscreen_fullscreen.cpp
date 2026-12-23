#include "splitscreen_fullscreen.h"

#include "console.h"
#include "fixes_signatures.h"
#include "sdk.h"

#include <cstdio>

namespace p2sr {

	SplitscreenFullscreen* SplitscreenFullscreen::m_instance{ };

	void fullscreen_rects( int controlled, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
	                       splitscreen_rect_t ( &rects )[ 2 ] ) noexcept {
		const int shown  = controlled == 1 ? 1 : 0;
		const int hidden = 1 - shown;

		// all of it for the one, and next to nothing, past the corner, for the other.
		rects[ shown ].m_x      = x;
		rects[ shown ].m_y      = y;
		rects[ shown ].m_width  = width;
		rects[ shown ].m_height = height;

		rects[ hidden ].m_x      = x + width;
		rects[ hidden ].m_y      = y + height;
		rects[ hidden ].m_width  = 1;
		rects[ hidden ].m_height = 1;
	}

	std::int32_t pipsplit_step( bool wanted, std::int32_t current, pipsplit_hold_t& hold ) noexcept {
		if( wanted ) {
			if( current == pipsplit_held )
				return -1;

			// keep the player's own value once. a change while it is held is set back.
			if( !hold.m_holding ) {
				hold.m_holding = true;
				hold.m_saved   = current;
			}

			return pipsplit_held;
		}

		if( !hold.m_holding )
			return -1;

		// give the player's value back.
		hold.m_holding = false;
		return hold.m_saved;
	}

	SplitscreenFullscreen::~SplitscreenFullscreen( ) {
		remove( );
	}

	bool SplitscreenFullscreen::install( const portal2_modules_t& modules, const ConsoleCommandRegistry& commands ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_client || !game )
			return false;

		if( !game->splitscreen_layout || !game->split_view_player )
			return false;

		// the layout stores the whole screen's rect first, and the two slots' viewports are right before
		// that one (docs/re/splitscreen.md).
		const Address layout     = modules.m_client.find( game->splitscreen_layout );
		const Address full_rect  = layout ? layout.operand( game->xref_splitscreen_full_rect ) : Address{ };
		const Address rects      = full_rect ? full_rect.sub( 2 * sizeof( splitscreen_rect_t ) ) : Address{ };
		const Address view       = modules.m_client.find( game->split_view_player );
		const Address local_mask = view ? view.operand( game->xref_split_view_local_mask ) : Address{ };

		if( !modules.m_client.contains( rects, 2 * sizeof( splitscreen_rect_t ) + 4 * sizeof( std::int32_t ) ) ||
		    !modules.m_client.contains( local_mask, sizeof( std::uint32_t ) ) )
			return false;

		// everything is there: keep it, and start afresh.
		m_rects           = rects.as< splitscreen_rect_t* >( );
		m_local_slot_mask = local_mask.as< const std::uint32_t* >( );
		m_force_user      = commands.find_variable( "in_forceuser" );
		m_pipsplit        = commands.find_variable( "ss_pipsplit" );
		m_local_split     = false;
		m_hold            = { };
		m_reported        = -1;
		m_instance        = this;

		// the detour reads all of that, so it goes in last.
		if( !m_layout.install( layout.as< void* >( ), game->splitscreen_layout_prologue,
		                       reinterpret_cast< void* >( &Layout ) ) ) {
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
		m_pipsplit        = nullptr;
		m_local_split     = false;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void* P2SR_CDECL SplitscreenFullscreen::Layout( int count, int x, int y, int width, int height ) {
		SplitscreenFullscreen* self = m_instance;
		if( !self || !self->m_original )
			return nullptr;

		void* const result = self->m_original( count, x, y, width, height );

		// split-screen coop has two local players. in online coop the partner's view is a slot that isn't
		// local.
		self->m_local_split = count == 2 && ( *self->m_local_slot_mask & 3u ) == 3u;
		if( !self->enabled( ) || !self->m_local_split ) {
			self->m_reported = -1;
			return result;
		}

		// the robot with the keyboard and mouse gets the whole screen.
		const int controlled              = self->m_force_user && self->m_force_user->GetInt( ) == 1 ? 1 : 0;
		splitscreen_rect_t( &rects )[ 2 ] = *reinterpret_cast< splitscreen_rect_t( * )[ 2 ] >( self->m_rects );
		fullscreen_rects( controlled, x, y, width, height, rects );

		// one line when the shown robot changes, which the game tests read.
		if( self->m_reported != controlled ) {
			self->m_reported = controlled;
			console_detail( "[p2sr] ss_fullscreen_active: robot %d fills the screen\n", controlled + 1 );
		}

		return result;
	}

	void SplitscreenFullscreen::frame( sdk::IVEngineClient* engine_client ) {
		if( !m_pipsplit || !engine_client )
			return;

		if( !enabled( ) && !m_hold.m_holding )
			return;

		const std::int32_t value = pipsplit_step( enabled( ) && m_local_split, m_pipsplit->GetInt( ), m_hold );
		if( value < 0 )
			return;

		// the layout reads ss_pipsplit only when it runs, so lay the slots out again while they are on
		// screen.
		char command[ 128 ]{ };
		std::snprintf( command, sizeof( command ), "ss_pipsplit %d; %s", static_cast< int >( value ),
		               m_local_split ? relayout_command : "" );
		engine_client->ExecuteClientCmd( command );
		console_detail( "[p2sr] ss_fullscreen_active: ss_pipsplit %d\n", static_cast< int >( value ) );
	}

	void SplitscreenFullscreen::lay_out( sdk::IVEngineClient* engine_client ) const {
		if( m_local_split && engine_client )
			engine_client->ExecuteClientCmd( relayout_command );
	}

	void SplitscreenFullscreen::release( sdk::IVEngineClient* engine_client ) {
		const std::int32_t value = pipsplit_step( false, 0, m_hold );
		if( value < 0 || !engine_client )
			return;

		char command[ 32 ]{ };
		std::snprintf( command, sizeof( command ), "ss_pipsplit %d", static_cast< int >( value ) );
		engine_client->ExecuteClientCmd( command );
	}

}
