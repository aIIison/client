#include "splitscreen_fullscreen.h"

#include "bridge/command_watch.h"
#include "client/split_screen.h"
#include "console.h"
#include "engine/engine_client.h"
#include "fixes.h"
#include "report.h"

#include <cstdio>
#include <string>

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

	SplitscreenFullscreen::SplitscreenFullscreen( )
	    : Feature{ "ss_fullscreen_active",
	               "in split-screen coop (Solo Co-op), show only the robot you control, on the whole screen; the Switch "
	               "robot key switches the view with the controls" } {
		row( "Fullgame", "Only your robot's view", "The robot you control fills the screen." );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	SplitscreenFullscreen::~SplitscreenFullscreen( ) {
		remove( );
	}

	void SplitscreenFullscreen::install( ) {
		if( hook( ) )
			listen< &SplitscreenFullscreen::on_frame >( );
		else
			fail( "the client's split-screen layout wasn't found on this build; split screen shows both robots" );
	}

	bool SplitscreenFullscreen::hook( ) {
		Fixes&        fixes  = get< Fixes >( );
		const Module& client = fixes.modules( ).m_client;

		// the two slots' viewports are right before the whole screen's rect (docs/re/splitscreen.md).
		const auto    layout     = &sdk::ComputeSplitscreenRendererViewports;
		const auto    view       = &sdk::GetSplitScreenViewPlayer;
		const Address rects      = layout.mark( 1 ).lead( ).sub( 2 * sizeof( splitscreen_rect_t ) );
		const Address local_mask = view.mark( 1 ).lead( );

		if( !client.contains( rects, 2 * sizeof( splitscreen_rect_t ) + 4 * sizeof( std::int32_t ) ) ||
		    !client.contains( local_mask, sizeof( std::uint32_t ) ) )
			return false;

		// everything is there: keep it, and start afresh.
		m_rects           = rects.as< splitscreen_rect_t* >( );
		m_local_slot_mask = local_mask.as< const std::uint32_t* >( );
		m_engine_client   = fixes.interfaces( ).engine_client( );
		m_force_user      = fixes.commands( ).find_variable( "in_forceuser" );
		m_pipsplit        = fixes.commands( ).find_variable( "ss_pipsplit" );
		m_local_split     = false;
		m_hold            = { };
		m_reported        = -1;
		m_instance        = this;

		// the hook reads all of that, so it goes in last.
		return m_ComputeSplitscreenRendererViewports.install< &ComputeSplitscreenRendererViewports >( layout );
	}

	void SplitscreenFullscreen::remove( ) {
		// the player's ss_pipsplit comes back now.
		const std::int32_t value = pipsplit_step( false, 0, m_hold );
		if( value >= 0 )
			CommandWatch::run_now( m_engine_client, ( "ss_pipsplit " + std::to_string( value ) ).c_str( ) );

		m_ComputeSplitscreenRendererViewports.remove( );
		m_rects           = nullptr;
		m_local_slot_mask = nullptr;
		m_force_user      = nullptr;
		m_pipsplit        = nullptr;
		m_engine_client   = nullptr;
		m_local_split     = false;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void SplitscreenFullscreen::report( Report& report ) const {
		const char* const word = m_local_split ? "fullscreen" : "inactive";

		report.state( "ss_fullscreen_active", on( ) ? word : state_word( ) );
		report.value( "slot", m_force_user && m_force_user->GetInt( ) == 1 ? 1 : 0 );
	}

	void* SplitscreenFullscreen::ComputeSplitscreenRendererViewports( int count, int x, int y, int width, int height ) {
		void* const result = m_ComputeSplitscreenRendererViewports.original( count, x, y, width, height );

		SplitscreenFullscreen* const self = m_instance;
		if( !self )
			return result;

		// split-screen coop has two local players. in online coop the partner's view is a slot that isn't
		// local.
		self->m_local_split = count == 2 && ( *self->m_local_slot_mask & 3u ) == 3u;
		if( !self->on( ) || !self->m_local_split ) {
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

	void SplitscreenFullscreen::set_enabled( bool ) {
		if( m_engine_client )
			CommandWatch::run_now( m_engine_client, relayout_command );
	}

	void SplitscreenFullscreen::on_frame( const frame_event_t& ) {
		if( !m_pipsplit || !m_engine_client )
			return;

		if( !on( ) && !m_hold.m_holding )
			return;

		const std::int32_t value = pipsplit_step( on( ) && m_local_split, m_pipsplit->GetInt( ), m_hold );
		if( value < 0 )
			return;

		// the layout reads ss_pipsplit only when it runs, so lay the slots out again while they are on
		// screen.
		char command[ 128 ]{ };
		std::snprintf( command, sizeof( command ), "ss_pipsplit %d; %s", static_cast< int >( value ),
		               m_local_split ? relayout_command : "" );
		CommandWatch::run_now( m_engine_client, command );
		console_detail( "[p2sr] ss_fullscreen_active: ss_pipsplit %d\n", static_cast< int >( value ) );
	}

	void SplitscreenFullscreen::lay_out( ) const {
		if( m_local_split && m_engine_client )
			CommandWatch::run_now( m_engine_client, relayout_command );
	}

}
