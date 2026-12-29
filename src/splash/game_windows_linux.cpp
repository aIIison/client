#include "game_windows_linux.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

namespace p2sr::splash {
	namespace {
		constexpr const char* game_program{ "portal2_linux" };

		// between two windows the desktop has none in front for a moment.
		constexpr int looks_until_away{ 3 };

		// _NET_WM_DESKTOP's number for a window that is on every workspace.
		constexpr xid_t every_workspace{ 0xffffffff };

		// XConfigureWindow's CWSibling and CWStackMode, and its Above and Below.
		constexpr unsigned int stacking_mask{ 1 << 5 | 1 << 6 };
		constexpr int          stack_above{ 0 };
		constexpr int          stack_below{ 1 };

		struct process_t {
			std::string m_name;
			pid_t       m_parent{ };
		};

		// from "<pid> (<name>) <state> <parent> ...", where the name can have blanks and brackets.
		process_t read_process( pid_t process ) {
			std::ifstream stat( "/proc/" + std::to_string( process ) + "/stat" );
			std::string   line;
			std::getline( stat, line );

			const std::size_t start = line.find( '(' );
			const std::size_t end   = line.rfind( ')' );
			if( start == std::string::npos || end == std::string::npos || end + 4 > line.size( ) )
				return { };

			return { line.substr( start + 1, end - start - 1 ),
			         static_cast< pid_t >( std::strtol( line.c_str( ) + end + 4, nullptr, 10 ) ) };
		}
	}

	GameWindows::GameWindows( const Display& display ) : m_display( display ) {
	}

	void GameWindows::watch( pid_t launch ) {
		m_launch = launch;
		m_looked = false;
		m_known.clear( );
		m_game            = 0;
		m_asking          = false;
		m_looks_to_settle = looks_until_away;

		// here, as the constructor's display isn't open yet.
		m_client_list     = m_display.atom( "_NET_CLIENT_LIST" );
		m_stacking_list   = m_display.atom( "_NET_CLIENT_LIST_STACKING" );
		m_active_window   = m_display.atom( "_NET_ACTIVE_WINDOW" );
		m_process_id      = m_display.atom( "_NET_WM_PID" );
		m_window_type     = m_display.atom( "_NET_WM_WINDOW_TYPE" );
		m_dialog_type     = m_display.atom( "_NET_WM_WINDOW_TYPE_DIALOG" );
		m_dock_type       = m_display.atom( "_NET_WM_WINDOW_TYPE_DOCK" );
		m_state           = m_display.atom( "_NET_WM_STATE" );
		m_hidden          = m_display.atom( "_NET_WM_STATE_HIDDEN" );
		m_workspace       = m_display.atom( "_NET_WM_DESKTOP" );
		m_shown_workspace = m_display.atom( "_NET_CURRENT_DESKTOP" );
	}

	// -- which ones are there --

	void GameWindows::look( ) {
		const std::vector< xid_t > windows = listed( );

		// forget the ones that are gone.
		const auto gone = [ &windows ]( const window_t& window ) {
			return std::find( windows.begin( ), windows.end( ), window.m_window ) == windows.end( );
		};
		m_known.erase( std::remove_if( m_known.begin( ), m_known.end( ), gone ), m_known.end( ) );

		// a window that is being made doesn't say yet what it is.
		for( const xid_t window : windows ) {
			if( !known( window ) && on_screen( window ) )
				m_known.push_back( { window, kind_of( window ) } );
		}

		m_looked = true;

		m_game   = 0;
		m_asking = false;
		for( const window_t& window : m_known ) {
			if( window.m_kind == kind_t::game )
				m_game = window.m_window;
			else if( window.m_kind == kind_t::asking )
				m_asking = true;
		}
	}

	// the windows of programs. without a window manager that lists them, every one below the root.
	std::vector< xid_t > GameWindows::listed( ) const {
		const std::vector< xid_t > windows = m_display.property( m_display.root( ), m_client_list );
		return windows.empty( ) ? m_display.children( m_display.root( ) ) : windows;
	}

	bool GameWindows::on_screen( xid_t window ) const {
		x_window_t description{ };
		return m_display.describe( window, description ) && description.m_map_state == window_viewable;
	}

	bool GameWindows::known( xid_t window ) const {
		return std::any_of( m_known.begin( ), m_known.end( ),
		                    [ window ]( const window_t& other ) { return other.m_window == window; } );
	}

	GameWindows::kind_t GameWindows::kind_of( xid_t window ) const {
		const std::vector< xid_t > process = m_display.property( window, m_process_id );
		const bool                 dialog  = of_type( window, m_dialog_type );

		// SDL's message boxes, which the game shows its errors in, don't say whose they are. one that was there before
		// the game is another program's.
		if( process.empty( ) )
			return dialog && m_looked ? kind_t::asking : kind_t::other;

		const pid_t owner = static_cast< pid_t >( process[ 0 ] );
		if( !in_launch( owner ) )
			return kind_t::other;

		// a helper only shows a window when it has something to say.
		return dialog || read_process( owner ).m_name != game_program ? kind_t::asking : kind_t::game;
	}

	bool GameWindows::of_type( xid_t window, xid_t type ) const {
		const std::vector< xid_t > types = m_display.property( window, m_window_type );
		return std::find( types.begin( ), types.end( ), type ) != types.end( );
	}

	bool GameWindows::in_launch( pid_t process ) const {
		while( process > 1 && process != m_launch )
			process = read_process( process ).m_parent;

		return process == m_launch;
	}

	// -- where the game is --

	place_t GameWindows::place( ) const {
		x_window_t description{ };
		if( !m_display.describe( m_game, description ) || description.m_map_state != window_viewable )
			return { };

		place_t place{ 0, 0, description.m_width, description.m_height };
		xid_t   child{ };
		m_display.x11( ).m_translate( m_display.handle( ), m_game, m_display.root( ), 0, 0, &place.m_x, &place.m_y,
		                              &child );

		return place;
	}

	// 0 when nothing is, or a window that isn't an X11 one.
	xid_t GameWindows::front( ) const {
		const std::vector< xid_t > active = m_display.property( m_display.root( ), m_active_window );
		return active.empty( ) ? 0 : active[ 0 ];
	}

	bool GameWindows::in_front( ) {
		const xid_t now  = front( );
		const bool  game = m_game && now == m_game;

		// a window that closed makes way for the next one: Steam's own as the game starts, or a restart's old game. not
		// once the player has gone away, and the game's own may only be minimised.
		const bool own    = m_front && m_front == m_game;
		const bool closed = m_front && !own && !on_screen( m_front );
		if( closed && m_looks_away < looks_until_away ) {
			m_front           = 0;
			m_looks_to_settle = looks_until_away;
		}

		// that can take a moment, or never happen: then nothing in front is where the player was.
		const bool settles = m_looks_to_settle > 0;
		if( settles )
			--m_looks_to_settle;

		if( game || ( settles && !m_front ) )
			m_front = now;

		m_looks_away = now == m_front ? 0 : m_looks_away + 1;
		return m_looks_away < looks_until_away;
	}

	void GameWindows::put_on_top( xid_t film ) const {
		m_display.x11( ).m_raise( m_display.handle( ), film );
	}

	void GameWindows::put_above_game( xid_t film ) const {
		x_changes_t changes{ };
		changes.m_sibling    = m_display.outermost( m_game ? m_game : front( ) );
		changes.m_stack_mode = m_game ? stack_above : stack_below;

		if( changes.m_sibling && changes.m_sibling != film )
			m_display.x11( ).m_configure( m_display.handle( ), film, stacking_mask, &changes );
	}

	// minimised, or on another workspace. mutter keeps such a window mapped.
	bool GameWindows::put_away( ) const {
		if( !m_game )
			return false;

		const std::vector< xid_t > state = m_display.property( m_game, m_state );
		if( std::find( state.begin( ), state.end( ), m_hidden ) != state.end( ) )
			return true;

		const std::vector< xid_t > own   = m_display.property( m_game, m_workspace );
		const std::vector< xid_t > shown = m_display.property( m_display.root( ), m_shown_workspace );

		return !own.empty( ) && !shown.empty( ) && own[ 0 ] != every_workspace && own[ 0 ] != shown[ 0 ];
	}

	bool GameWindows::in_the_way( const place_t& film ) const {
		if( put_away( ) )
			return true;

		// a Wayland window can't be seen from here. then nothing is in front, or a helper of the desktop's own, which it
		// doesn't list.
		const std::vector< xid_t > windows = m_display.property( m_display.root( ), m_stacking_list );
		const xid_t                now     = front( );
		const auto                 first   = std::find( windows.begin( ), windows.end( ), now );
		if( first == windows.end( ) )
			return true;

		// the lowest one is listed first. without a game yet, the one in front is all there is to hide.
		const auto game  = std::find( windows.begin( ), windows.end( ), m_game );
		const auto above = game == windows.end( ) ? first : game + 1;

		// a task bar is above the game's window all the time: nobody went to it, unless it is in front itself.
		for( auto window = above; window != windows.end( ); ++window ) {
			const bool passed_over = *window != now && of_type( *window, m_dock_type );
			if( !passed_over && meets( *window, film ) )
				return true;
		}

		return false;
	}

	// with its frame.
	bool GameWindows::meets( xid_t window, const place_t& film ) const {
		x_window_t frame{ };
		if( !m_display.describe( m_display.outermost( window ), frame ) || frame.m_map_state != window_viewable )
			return false;

		return place_t{ frame.m_x, frame.m_y, frame.m_width, frame.m_height }.meets( film );
	}
}
