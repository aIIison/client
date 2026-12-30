#pragma once

#include "x11_types_linux.h"

#include <string>
#include <vector>

// the X server that the film and the game show their windows on (XWayland on a Wayland desktop). Xlib is loaded at
// runtime: without it there is no film.
namespace p2sr::splash {
	using os::x_attributes_t;
	using os::xid_t;

	// a place on the screen, in pixels.
	struct place_t {
		int m_x{ };
		int m_y{ };
		int m_width{ };
		int m_height{ };

		bool empty( ) const noexcept {
			return m_width <= 0 || m_height <= 0;
		}

		bool operator==( const place_t& other ) const noexcept {
			return m_x == other.m_x && m_y == other.m_y && m_width == other.m_width && m_height == other.m_height;
		}

		bool meets( const place_t& other ) const noexcept {
			return m_x < other.m_x + other.m_width && other.m_x < m_x + m_width && m_y < other.m_y + other.m_height &&
			       other.m_y < m_y + m_height;
		}
	};

	// XVisualInfo.
	struct x_visual_t {
		void*         m_visual;
		unsigned long m_id;
		int           m_screen;
		int           m_depth;
		int           m_class;
		unsigned long m_red;
		unsigned long m_green;
		unsigned long m_blue;
		int           m_colours;
		int           m_bits;
	};

	// XWindowAttributes.
	struct x_window_t {
		int           m_x;
		int           m_y;
		int           m_width;
		int           m_height;
		int           m_border;
		int           m_depth;
		void*         m_visual;
		xid_t         m_root;
		int           m_class;
		int           m_bit_gravity;
		int           m_window_gravity;
		int           m_backing_store;
		unsigned long m_backing_planes;
		unsigned long m_backing_pixel;
		int           m_save_under;
		xid_t         m_colormap;
		int           m_colormap_installed;
		int           m_map_state;  // window_viewable when it is on screen
		long          m_all_events;
		long          m_own_events;
		long          m_do_not_propagate;
		int           m_override_redirect;
		void*         m_screen;
	};

	inline constexpr int window_viewable{ 2 };

	// XWindowChanges.
	struct x_changes_t {
		int   m_x;
		int   m_y;
		int   m_width;
		int   m_height;
		int   m_border;
		xid_t m_sibling;
		int   m_stack_mode;
	};

	// XEvent. a key, a button and a move are alike up to what m_input has.
	union x_event_t {
		int m_type;

		struct {
			int           m_type;
			unsigned long m_serial;
			int           m_sent;
			void*         m_display;
			xid_t         m_window;
			xid_t         m_root;
			xid_t         m_child;
			unsigned long m_time;
			int           m_x;  // in the window
			int           m_y;
			int           m_root_x;
			int           m_root_y;
			unsigned int  m_state;
			unsigned int  m_button;  // or the key
		} m_input;

		long m_room[ 24 ];
	};

	// what the film uses of Xlib.
	struct x11_t {
		// the display and its screen.
		void* ( *m_open_display )( const char* name );
		int ( *m_screen )( void* display );
		xid_t ( *m_root )( void* display );
		int ( *m_width )( void* display, int screen );
		int ( *m_height )( void* display, int screen );
		int ( *m_match_visual )( void* display, int screen, int depth, int visual_class, x_visual_t* visual );
		int ( *m_extension )( void* display, const char* name, int* opcode, int* event, int* error );
		void* ( *m_set_error_handler )( int ( *handler )( void* display, void* event ) );

		// atoms and what hangs on a window by them.
		xid_t ( *m_atom )( void* display, const char* name, int only_if_exists );
		char* ( *m_atom_name )( void* display, xid_t atom );
		xid_t* ( *m_properties )( void* display, xid_t window, int* count );
		int ( *m_property )( void* display, xid_t window, xid_t property, long offset, long length, int remove, xid_t type, xid_t* actual_type, int* format, unsigned long* count, unsigned long* left, unsigned char** data );
		int ( *m_change_property )( void* display, xid_t window, xid_t property, xid_t type, int format, int mode, const unsigned char* data, int count );
		xid_t ( *m_selection_owner )( void* display, xid_t selection );
		int ( *m_free )( void* data );

		// windows.
		xid_t ( *m_create_colormap )( void* display, xid_t window, void* visual, int allocate );
		xid_t ( *m_create_window )( void* display, xid_t parent, int x, int y, unsigned int width, unsigned int height, unsigned int border, int depth, unsigned int type, void* visual, unsigned long mask, x_attributes_t* attributes );
		int ( *m_store_name )( void* display, xid_t window, const char* name );
		int ( *m_map_raised )( void* display, xid_t window );
		int ( *m_unmap )( void* display, xid_t window );
		int ( *m_raise )( void* display, xid_t window );
		int ( *m_configure )( void* display, xid_t window, unsigned int mask, x_changes_t* changes );
		int ( *m_move_resize )( void* display, xid_t window, int x, int y, unsigned int width, unsigned int height );
		int ( *m_window )( void* display, xid_t window, x_window_t* attributes );
		int ( *m_tree )( void* display, xid_t window, xid_t* root, xid_t* parent, xid_t** children, unsigned int* count );
		int ( *m_translate )( void* display, xid_t from, xid_t to, int x, int y, int* to_x, int* to_y, xid_t* child );

		// the mouse and the keyboard.
		int ( *m_select_input )( void* display, xid_t window, long events );
		int ( *m_pending )( void* display );
		int ( *m_next_event )( void* display, x_event_t* event );
		unsigned long ( *m_key )( x_event_t* event, int column );
		int ( *m_set_focus )( void* display, xid_t window, int revert_to, unsigned long time );
		xid_t ( *m_font_cursor )( void* display, unsigned int shape );
		int ( *m_define_cursor )( void* display, xid_t window, xid_t cursor );

		// sends what is written so far, and waits until the server has done it. discard: the events that came, too.
		int ( *m_sync )( void* display, int discard );
	};

	class Display {
	public:
		// says why the film can't be shown on it, or nothing.
		std::string open( );

		const x11_t& x11( ) const noexcept {
			return m_x11;
		}

		void* handle( ) const noexcept {
			return m_display;
		}

		int screen( ) const noexcept {
			return m_screen;
		}

		xid_t root( ) const noexcept {
			return m_root;
		}

		// whether a window can be see-through.
		bool composited( ) const;

		xid_t atom( const char* name ) const;

		// a window's property that is a list of numbers, atoms or windows; empty when it has none.
		std::vector< xid_t > property( xid_t window, xid_t name ) const;

		// the windows right below a window, the lowest first.
		std::vector< xid_t > children( xid_t window ) const;

		// the root's child that a window is in: itself, or its frame. 0 when it is gone.
		xid_t outermost( xid_t window ) const;

		// false when it is gone.
		bool describe( xid_t window, x_window_t& description ) const;

		// the monitors, the first one first.
		std::vector< place_t > monitors( ) const;

	private:
		bool load( );
		bool gamescope( ) const;

		x11_t m_x11{ };
		void* m_display{ };
		int   m_screen{ };
		xid_t m_root{ };
	};
}
