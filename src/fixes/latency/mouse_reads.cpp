#include "mouse_reads.h"

#include "fixes.h"
#include "game_display.h"
#include "report.h"

#include <cstdio>

namespace p2sr {

	MouseReads::MouseReads( ) : SelfAdding{ "mouse_reads", stage_t::first_frame } {
		needs< Fixes >( );
	}

	// without the reads its two users say so: raw_mouse_thread, and the viewsnaps when there is no divider.
	void MouseReads::install( ) {
		const portal2_modules_t& modules    = get< Fixes >( ).modules( );
		const Portal2Interfaces& interfaces = get< Fixes >( ).interfaces( );

		// on Linux the game's read of the mouse comes first: the divider works there without the thread's part.
		m_mouse.install_mouse_delta( modules, interfaces.engine_client( ) );
		m_mouse.install( modules, interfaces.cvar( ) );

		listen< &MouseReads::on_map_loaded >( );
		listen< &MouseReads::on_level_start >( );
	}

	void MouseReads::remove( ) {
		m_mouse.remove( );
	}

	void MouseReads::on_map_loaded( const map_loaded_event_t& ) {
		m_mouse.map_loaded( );
	}

	void MouseReads::on_level_start( const level_start_event_t& ) {
		m_mouse.level_started( get< GameDisplay >( ).render( ) );
	}

	std::string MouseReads::status( ) const {
		if( !m_mouse.divider_installed( ) )
			return "count divider: unavailable, the game's mouse read isn't hooked on this build";

		// "set at read": the game's reads of the mouse before the divider was set.
		const CountDivider& divider = m_mouse.count_divider( );
		const auto          set_at  = static_cast< unsigned long long >( m_mouse.divider_read( ) );
		const auto          reads   = static_cast< unsigned long long >( m_mouse.reads( ) );
		char                line[ 256 ];

		// at 1 and 1 it divides nothing.
		if( divider.divider_x( ) == 1 && divider.divider_y( ) == 1 ) {
			std::snprintf( line, sizeof( line ), "count divider: 1 (off), set at read %llu of %llu", set_at, reads );
			return line;
		}

		// the snap that is armed.
		std::snprintf( line, sizeof( line ),
		               "count divider: %u %u, carry %lld %lld, set at read %llu of %llu, map loaded at read %llu",
		               static_cast< unsigned >( divider.divider_x( ) ),
		               static_cast< unsigned >( divider.divider_y( ) ), static_cast< long long >( divider.carry_x( ) ),
		               static_cast< long long >( divider.carry_y( ) ), set_at, reads,
		               static_cast< unsigned long long >( m_mouse.map_read( ) ) );

		return line;
	}

	// -- raw_mouse_thread --

	RawMouseThread::RawMouseThread( )
	    : Feature{ "raw_mouse_thread",
	               "read the mouse on a thread of its own, so a 4000 or 8000 Hz mouse no longer costs frame rate; the "
	               "game gets the same mouse movement on the same frames, and menus, clicks and the wheel work as "
	               "before (with m_rawinput 1)" } {
		row( "Input", "Mouse on its own thread", "A 4000 or 8000 Hz mouse no longer costs frames." );
		performance( );
		goes_in( stage_t::first_frame );
		needs< MouseReads >( );
	}

	void RawMouseThread::install( ) {
		if( !get< MouseReads >( ).mouse( ).installed( ) )
			fail( "the game's mouse code wasn't found on this build; the game reads the mouse itself" );
	}

	void RawMouseThread::set_enabled( bool on ) {
		get< MouseReads >( ).mouse( ).set_enabled( on );
	}

	std::string RawMouseThread::detail( ) const {
		// is it off, and why?
		const RawMouse&           mouse  = get< MouseReads >( ).mouse( );
		const os::RawInputThread& thread = mouse.thread( );
		if( !mouse.running( ) && thread.problem( ) )
			return std::string{ "off: " } + thread.problem( );

		char shared[ 96 ]{ };
		thread.describe( shared, sizeof( shared ) );

		return std::to_string( thread.reports( ) ) + " reports in " + std::to_string( thread.batches( ) ) +
		       " batches, " + std::to_string( mouse.reads( ) ) + " reads, " + shared;
	}

	void RawMouseThread::report( Report& report ) const {
		const char* const word = get< MouseReads >( ).mouse( ).running( ) ? "running" : "not_running";

		report.state( "raw_mouse_thread", on( ) ? word : state_word( ) );
	}

}
