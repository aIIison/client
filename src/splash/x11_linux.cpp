#include "x11_linux.h"

#include "library_functions_linux.h"
#include "user_data.h"

#include <dlfcn.h>

#include <cstring>

namespace p2sr::splash {
	namespace {
		using os::find_function;

		// a visual whose pixels can be seen through.
		constexpr int see_through_depth{ 32 };
		constexpr int true_colour{ 4 };

		// XRRMonitorInfo.
		struct x_monitor_t {
			xid_t  m_name;
			int    m_primary;
			int    m_automatic;
			int    m_output_count;
			int    m_x;
			int    m_y;
			int    m_width;
			int    m_height;
			int    m_width_mm;
			int    m_height_mm;
			xid_t* m_outputs;
		};

		// other programs' windows can go at any time. Xlib would end this one for asking about one that has.
		int ignore_error( void*, void* ) {
			return 0;
		}
	}

	std::string Display::open( ) {
		if( !load( ) )
			return "Xlib isn't there";

		m_x11.m_set_error_handler( &ignore_error );
		m_display = m_x11.m_open_display( nullptr );
		if( !m_display )
			return "no X server answers";

		m_screen = m_x11.m_screen( m_display );
		m_root   = m_x11.m_root( m_display );

		if( gamescope( ) )
			return "gamescope runs the game";

		if( !composited( ) )
			return "the desktop has no compositor";

		x_visual_t visual{ };
		if( !m_x11.m_match_visual( m_display, m_screen, see_through_depth, true_colour, &visual ) )
			return "the screen has no see-through windows";

		return { };
	}

	bool Display::load( ) {
		void* const library = dlopen( "libX11.so.6", RTLD_NOW );

		return find_function( library, "XOpenDisplay", m_x11.m_open_display ) &&
		       find_function( library, "XDefaultScreen", m_x11.m_screen ) &&
		       find_function( library, "XDefaultRootWindow", m_x11.m_root ) &&
		       find_function( library, "XDisplayWidth", m_x11.m_width ) &&
		       find_function( library, "XDisplayHeight", m_x11.m_height ) &&
		       find_function( library, "XMatchVisualInfo", m_x11.m_match_visual ) &&
		       find_function( library, "XQueryExtension", m_x11.m_extension ) &&
		       find_function( library, "XSetErrorHandler", m_x11.m_set_error_handler ) &&
		       find_function( library, "XInternAtom", m_x11.m_atom ) &&
		       find_function( library, "XGetAtomName", m_x11.m_atom_name ) &&
		       find_function( library, "XListProperties", m_x11.m_properties ) &&
		       find_function( library, "XGetWindowProperty", m_x11.m_property ) &&
		       find_function( library, "XChangeProperty", m_x11.m_change_property ) &&
		       find_function( library, "XGetSelectionOwner", m_x11.m_selection_owner ) &&
		       find_function( library, "XFree", m_x11.m_free ) &&
		       find_function( library, "XCreateColormap", m_x11.m_create_colormap ) &&
		       find_function( library, "XCreateWindow", m_x11.m_create_window ) &&
		       find_function( library, "XStoreName", m_x11.m_store_name ) &&
		       find_function( library, "XMapRaised", m_x11.m_map_raised ) &&
		       find_function( library, "XUnmapWindow", m_x11.m_unmap ) &&
		       find_function( library, "XRaiseWindow", m_x11.m_raise ) &&
		       find_function( library, "XConfigureWindow", m_x11.m_configure ) &&
		       find_function( library, "XMoveResizeWindow", m_x11.m_move_resize ) &&
		       find_function( library, "XGetWindowAttributes", m_x11.m_window ) &&
		       find_function( library, "XQueryTree", m_x11.m_tree ) &&
		       find_function( library, "XTranslateCoordinates", m_x11.m_translate ) &&
		       find_function( library, "XSelectInput", m_x11.m_select_input ) &&
		       find_function( library, "XPending", m_x11.m_pending ) &&
		       find_function( library, "XNextEvent", m_x11.m_next_event ) &&
		       find_function( library, "XLookupKeysym", m_x11.m_key ) &&
		       find_function( library, "XSetInputFocus", m_x11.m_set_focus ) &&
		       find_function( library, "XCreateFontCursor", m_x11.m_font_cursor ) &&
		       find_function( library, "XDefineCursor", m_x11.m_define_cursor ) &&
		       find_function( library, "XSync", m_x11.m_sync );
	}

	// without a compositor what is see-through would be black. a compositor owns this selection, mutter's and KWin's on
	// Wayland too, and a Wayland desktop always is one.
	bool Display::composited( ) const {
		const std::string selection = "_NET_WM_CM_S" + std::to_string( m_screen );
		if( m_x11.m_selection_owner( m_display, atom( selection.c_str( ) ) ) != 0 )
			return true;

		int opcode{ };
		int event{ };
		int error{ };
		return m_x11.m_extension( m_display, "XWAYLAND", &opcode, &event, &error ) != 0;
	}

	// it shows one window at a time, and nobody has seen the film in it yet.
	bool Display::gamescope( ) const {
		if( !os::environment_variable( "GAMESCOPE_WAYLAND_DISPLAY" ).empty( ) )
			return true;

		// what it writes on its own X server.
		constexpr char mark[]{ "GAMESCOPE" };

		int          count{ };
		xid_t* const properties = m_x11.m_properties( m_display, m_root, &count );
		bool         found{ };

		for( int index = 0; index < count && !found; ++index ) {
			char* const name = m_x11.m_atom_name( m_display, properties[ index ] );
			if( !name )
				continue;

			found = std::strncmp( name, mark, sizeof( mark ) - 1 ) == 0;
			m_x11.m_free( name );
		}

		if( properties )
			m_x11.m_free( properties );

		return found;
	}

	// -- what others have on it --

	xid_t Display::atom( const char* name ) const {
		return m_x11.m_atom( m_display, name, 0 );
	}

	std::vector< xid_t > Display::property( xid_t window, xid_t name ) const {
		constexpr long most{ 1024 };

		xid_t          type{ };
		int            format{ };
		unsigned long  count{ };
		unsigned long  left{ };
		unsigned char* data{ };
		m_x11.m_property( m_display, window, name, 0, most, 0, 0, &type, &format, &count, &left, &data );

		std::vector< xid_t > values;
		if( !data )
			return values;

		// Xlib gives 32-bit numbers as longs.
		if( format == 32 ) {
			const auto* const first = reinterpret_cast< const xid_t* >( data );
			values.assign( first, first + count );
		}

		m_x11.m_free( data );
		return values;
	}

	std::vector< xid_t > Display::children( xid_t window ) const {
		xid_t        root{ };
		xid_t        parent{ };
		xid_t*       found{ };
		unsigned int count{ };

		std::vector< xid_t > windows;
		if( !m_x11.m_tree( m_display, window, &root, &parent, &found, &count ) || !found )
			return windows;

		windows.assign( found, found + count );
		m_x11.m_free( found );

		return windows;
	}

	xid_t Display::outermost( xid_t window ) const {
		while( window ) {
			xid_t        root{ };
			xid_t        parent{ };
			xid_t*       below{ };
			unsigned int count{ };
			if( !m_x11.m_tree( m_display, window, &root, &parent, &below, &count ) )
				return 0;

			if( below )
				m_x11.m_free( below );

			if( parent == m_root )
				return window;

			window = parent;
		}

		return 0;
	}

	bool Display::describe( xid_t window, x_window_t& description ) const {
		return window && m_x11.m_window( m_display, window, &description ) != 0;
	}

	std::vector< place_t > Display::monitors( ) const {
		x_monitor_t* ( *get_monitors )( void* display, xid_t root, int active, int* count );
		void ( *free_monitors )( x_monitor_t* monitors );

		std::vector< place_t > places;
		void* const            library = dlopen( "libXrandr.so.2", RTLD_NOW );

		if( find_function( library, "XRRGetMonitors", get_monitors ) &&
		    find_function( library, "XRRFreeMonitors", free_monitors ) ) {
			int                count{ };
			x_monitor_t* const monitors = get_monitors( m_display, m_root, 1, &count );

			for( int index = 0; index < count; ++index ) {
				const x_monitor_t& monitor = monitors[ index ];
				const place_t      place{ monitor.m_x, monitor.m_y, monitor.m_width, monitor.m_height };
				places.insert( monitor.m_primary ? places.begin( ) : places.end( ), place );
			}

			if( monitors )
				free_monitors( monitors );
		}

		// all of them as one, without the library.
		if( places.empty( ) )
			places.push_back( { 0, 0, m_x11.m_width( m_display, m_screen ), m_x11.m_height( m_display, m_screen ) } );

		return places;
	}
}
