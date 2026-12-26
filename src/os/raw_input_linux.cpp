#include "raw_input.h"

#include "library_functions_linux.h"

#include <cerrno>
#include <cstdio>
#include <poll.h>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>

// the mouse on a thread of its own on Linux (docs/re/raw_mouse.md, "Linux: the thread"). it hears the mouse's raw
// motion over an X connection of its own, and while the game holds the mouse SDL's connection stops hearing it. the
// libraries are the ones the game's SDL has loaded.
namespace p2sr::os {
	namespace {
		// Xlib's and XInput 2's own layouts and values, as far as they are read here (X11/Xlib.h,
		// X11/extensions/XI2.h and XInput2.h). both are frozen ABIs.
		constexpr int all_devices{ 0 };         // XIAllDevices
		constexpr int all_master_devices{ 1 };  // XIAllMasterDevices
		constexpr int raw_motion{ 17 };         // XI_RawMotion
		constexpr int generic_event{ 35 };      // GenericEvent
		constexpr int valuator_class{ 2 };      // XIValuatorClass
		constexpr int mode_relative{ 0 };       // XIModeRelative

		struct x_generic_event_t {
			int           m_type;
			unsigned long m_serial;
			int           m_send_event;
			void*         m_display;
			int           m_extension;
			int           m_event_type;
			unsigned int  m_cookie;
			void*         m_data;
		};

		union x_event_t {
			int               m_type;
			x_generic_event_t m_generic;
			long              m_pad[ 24 ];
		};

		struct event_mask_t {
			int           m_device;
			int           m_size;
			std::uint8_t* m_bits;
		};

		struct raw_event_t {
			int           m_type;
			unsigned long m_serial;
			int           m_send_event;
			void*         m_display;
			int           m_extension;
			int           m_event_type;
			unsigned long m_time;
			int           m_device;
			int           m_source;  // the mouse itself; m_device is the pointer it moves
			int           m_detail;
			int           m_flags;
			int           m_mask_size;
			std::uint8_t* m_mask;
			double*       m_values;
			double*       m_raw_values;
		};

		struct valuator_t {
			int           m_type;
			int           m_source;
			int           m_number;
			unsigned long m_label;
			double        m_min;
			double        m_max;
			double        m_value;
			int           m_resolution;
			int           m_mode;
		};

		struct device_t {
			int          m_id;
			char*        m_name;
			int          m_use;
			int          m_attachment;
			int          m_enabled;
			int          m_class_count;
			valuator_t** m_classes;  // of other kinds too: m_type says
		};

		// SDL2's public, stable ABI (SDL_syswm.h).
		constexpr int           sdl_on_x11{ 2 };
		constexpr std::uint32_t sdl_video{ 0x20 };

		struct sdl_window_info_t {
			std::uint8_t m_version[ 3 ]{ 2, 0, 0 };
			int          m_system{ };
			void*        m_display{ };
			std::uint8_t m_rest[ 64 ]{ };
		};

		struct sdl_t {
			void* ( *m_keyboard_focus )( );
			int ( *m_relative_mode )( );
			int ( *m_show_cursor )( int show );
			int ( *m_window_info )( void* window, sdl_window_info_t* info );
			std::uint32_t ( *m_was_init )( std::uint32_t parts );
		};

		struct x11_t {
			void* ( *m_open )( const char* name );
			int ( *m_close )( void* display );
			char* ( *m_name )( void* display );
			int ( *m_file )( void* display );
			unsigned long ( *m_root )( void* display );
			int ( *m_find_extension )( void* display, const char* name, int* opcode, int* event, int* error );
			int ( *m_pending )( void* display );
			int ( *m_next_event )( void* display, x_event_t* event );
			int ( *m_event_data )( void* display, x_generic_event_t* event );
			void ( *m_free_event_data )( void* display, x_generic_event_t* event );
			int ( *m_flush )( void* display );
			int ( *m_free )( void* data );

			int ( *m_use_version )( void* display, int* major, int* minor );
			int ( *m_select )( void* display, unsigned long window, event_mask_t* masks, int count );
			event_mask_t* ( *m_selected )( void* display, unsigned long window, int* count );
			device_t* ( *m_device )( void* display, int id, int* count );
			void ( *m_free_device )( device_t* device );
		};

		bool load_sdl( sdl_t& sdl ) noexcept {
			void* const library = loaded_library( sdl_library );

			return find_function( library, "SDL_GetKeyboardFocus", sdl.m_keyboard_focus ) &&
			       find_function( library, "SDL_GetRelativeMouseMode", sdl.m_relative_mode ) &&
			       find_function( library, "SDL_ShowCursor", sdl.m_show_cursor ) &&
			       find_function( library, "SDL_GetWindowWMInfo", sdl.m_window_info ) &&
			       find_function( library, "SDL_WasInit", sdl.m_was_init );
		}

		bool load_xlib( x11_t& x11 ) noexcept {
			void* const library = loaded_library( "libX11.so.6" );

			return find_function( library, "XOpenDisplay", x11.m_open ) &&
			       find_function( library, "XCloseDisplay", x11.m_close ) &&
			       find_function( library, "XDisplayString", x11.m_name ) &&
			       find_function( library, "XConnectionNumber", x11.m_file ) &&
			       find_function( library, "XDefaultRootWindow", x11.m_root ) &&
			       find_function( library, "XQueryExtension", x11.m_find_extension ) &&
			       find_function( library, "XPending", x11.m_pending ) &&
			       find_function( library, "XNextEvent", x11.m_next_event ) &&
			       find_function( library, "XGetEventData", x11.m_event_data ) &&
			       find_function( library, "XFreeEventData", x11.m_free_event_data ) &&
			       find_function( library, "XFlush", x11.m_flush ) &&
			       find_function( library, "XFree", x11.m_free );
		}

		bool load_xinput( x11_t& x11 ) noexcept {
			void* const library = loaded_library( "libXi.so.6" );

			return find_function( library, "XIQueryVersion", x11.m_use_version ) &&
			       find_function( library, "XISelectEvents", x11.m_select ) &&
			       find_function( library, "XIGetSelectedEvents", x11.m_selected ) &&
			       find_function( library, "XIQueryDevice", x11.m_device ) &&
			       find_function( library, "XIFreeDeviceInfo", x11.m_free_device );
		}

		// the game's SDL, or null before it is loaded. game thread.
		const sdl_t* game_sdl( ) noexcept {
			static sdl_t sdl{ };
			static bool  found{ };

			if( !found )
				found = load_sdl( sdl );

			return found ? &sdl : nullptr;
		}

		bool hears_raw_motion( const event_mask_t& mask ) noexcept {
			return mask.m_size > raw_motion / 8 && ( mask.m_bits[ raw_motion / 8 ] & 1 << raw_motion % 8 ) != 0;
		}

		// how many of a device's first two axes say how far it moved.
		int relative_axes( const device_t& device ) noexcept {
			int axes = 0;

			for( int index = 0; index < device.m_class_count; ++index ) {
				const valuator_t& valuator = *device.m_classes[ index ];
				if( valuator.m_type == valuator_class && valuator.m_number < 2 && valuator.m_mode == mode_relative )
					++axes;
			}

			return axes;
		}
	}

	struct RawInputThread::impl_t {
		x11_t           m_x11{ };
		RawMouseDeltas* m_deltas{ };
		std::thread     m_thread;
		int             m_exit{ -1 };  // an event file: read what is left and end

		// SDL's connection, and what it asked the server for: the raw motion is among it. game thread.
		void*         m_sdl_display{ };
		event_mask_t* m_sdl_masks{ };
		int           m_sdl_mask_count{ };
		event_mask_t* m_sdl_mask{ };  // the one with the raw motion

		// this thread's own connection.
		void* m_display{ };
		int   m_extension{ };

		const char*                  m_problem{ };
		std::atomic_bool             m_heard{ };  // the mouse's reports do come here, and say how far it moved
		std::atomic_bool             m_holds{ };  // they count, and SDL doesn't hear them
		std::atomic< std::uint64_t > m_reports{ };
		std::atomic< std::uint64_t > m_batches{ };

		// the thread's own: the device the last report came from.
		int m_source{ -1 };

		~impl_t( ) {
			disconnect( );

			if( m_sdl_masks )
				m_x11.m_free( m_sdl_masks );

			if( m_exit >= 0 )
				close( m_exit );
		}

		bool fail( const char* problem ) noexcept {
			m_problem = problem;
			return false;
		}

		// what SDL asked its connection for, to take the raw motion out of it and to put it back.
		bool read_sdl_masks( void* window ) noexcept {
			const sdl_t* const sdl = game_sdl( );
			sdl_window_info_t  info;

			if( !sdl || !sdl->m_window_info( window, &info ) || info.m_system != sdl_on_x11 || !info.m_display )
				return fail( "the game's window isn't an X11 one" );

			if( !load_xlib( m_x11 ) || !load_xinput( m_x11 ) )
				return fail( "the X libraries aren't there" );

			m_sdl_display = info.m_display;
			m_sdl_masks   = m_x11.m_selected( m_sdl_display, m_x11.m_root( m_sdl_display ), &m_sdl_mask_count );

			for( int index = 0; m_sdl_masks && index < m_sdl_mask_count; ++index ) {
				if( hears_raw_motion( m_sdl_masks[ index ] ) )
					m_sdl_mask = &m_sdl_masks[ index ];
			}

			return m_sdl_mask ? true : fail( "SDL doesn't read the mouse's raw motion" );
		}

		// the thread's own connection to SDL's server, with the raw motion asked for.
		bool connect( ) noexcept {
			m_display = m_x11.m_open( m_x11.m_name( m_sdl_display ) );
			if( !m_display )
				return fail( "the X server refused a second connection" );

			int event{ };
			int error{ };
			if( !m_x11.m_find_extension( m_display, "XInputExtension", &m_extension, &event, &error ) )
				return fail( "the X server has no XInput" );

			// from 2.1 on the server sends raw motion to everyone who asks, also while SDL has grabbed the pointer.
			int major{ 2 };
			int minor{ 2 };
			m_x11.m_use_version( m_display, &major, &minor );
			if( major < 2 || ( major == 2 && minor < 1 ) )
				return fail( "the X server's XInput is older than 2.1" );

			std::uint8_t bits[ 4 ]{ };
			event_mask_t mask{ all_master_devices, sizeof( bits ), bits };
			bits[ raw_motion / 8 ] = 1 << raw_motion % 8;
			m_x11.m_select( m_display, m_x11.m_root( m_display ), &mask, 1 );
			m_x11.m_flush( m_display );

			return true;
		}

		// a connection nobody reads would have the server keep every report for it.
		void disconnect( ) noexcept {
			if( m_display )
				m_x11.m_close( m_display );

			m_display = nullptr;
		}

		// SDL's connection hears the raw motion or doesn't, and hears the rest as it did. game thread.
		void set_sdl_hears( bool hears ) noexcept {
			// a game that is closing may have closed SDL's connection.
			if( !game_sdl( )->m_was_init( sdl_video ) )
				return;

			std::uint8_t&      bits = m_sdl_mask->m_bits[ raw_motion / 8 ];
			const std::uint8_t bit  = 1 << raw_motion % 8;
			bits                    = static_cast< std::uint8_t >( hears ? bits | bit : bits & ~bit );

			m_x11.m_select( m_sdl_display, m_x11.m_root( m_sdl_display ), m_sdl_mask, 1 );
			m_x11.m_flush( m_sdl_display );
		}

		// takes the mouse from SDL, or gives it back. the one that stops comes first: a report on its way is
		// rather missed than counted twice.
		void hold( bool holds ) noexcept {
			if( holds ) {
				set_sdl_hears( false );
				m_holds.store( true, std::memory_order_release );

				return;
			}

			m_holds.store( false, std::memory_order_release );
			set_sdl_hears( true );
		}

		// whether a device says how far it moved. one that says where it is (a tablet, some virtual machines' mice)
		// stays with SDL. all devices are asked for: the server answers a question about one that is just gone with
		// an error, which ends the game.
		bool relative( int id ) noexcept {
			int             count{ };
			device_t* const devices = m_x11.m_device( m_display, all_devices, &count );
			int             axes    = 0;

			for( int device = 0; devices && device < count; ++device ) {
				if( devices[ device ].m_id == id )
					axes = relative_axes( devices[ device ] );
			}

			if( devices )
				m_x11.m_free_device( devices );

			return axes == 2;
		}

		// one report: its movement joins the batch's while the game's reads come from here.
		void read_report( const raw_event_t& report, std::int32_t& batch_x, std::int32_t& batch_y ) noexcept {
			if( report.m_source != m_source ) {
				m_source = report.m_source;
				m_heard.store( relative( m_source ), std::memory_order_release );
			}

			if( !m_heard.load( std::memory_order_relaxed ) )
				return;

			m_reports.fetch_add( 1, std::memory_order_relaxed );

			if( !m_holds.load( std::memory_order_acquire ) )
				return;

			const raw_motion_t moved = read_raw_motion( report.m_mask, report.m_mask_size, report.m_raw_values );
			batch_x += moved.m_x;
			batch_y += moved.m_y;
		}

		// every report waiting. the game sees a batch whole.
		void drain( ) noexcept {
			std::int32_t x{ };
			std::int32_t y{ };
			bool         read{ };

			while( m_x11.m_pending( m_display ) > 0 ) {
				x_event_t event{ };
				m_x11.m_next_event( m_display, &event );

				if( event.m_type != generic_event || event.m_generic.m_extension != m_extension ||
				    !m_x11.m_event_data( m_display, &event.m_generic ) )
					continue;

				if( event.m_generic.m_event_type == raw_motion ) {
					read_report( *static_cast< const raw_event_t* >( event.m_generic.m_data ), x, y );
					read = true;
				}

				m_x11.m_free_event_data( m_display, &event.m_generic );
			}

			if( x || y )
				m_deltas->add( x, y );

			if( read )
				m_batches.fetch_add( 1, std::memory_order_relaxed );
		}

		void run( ) noexcept {
			for( ;; ) {
				drain( );

				pollfd    files[]{ { m_x11.m_file( m_display ), POLLIN, 0 }, { m_exit, POLLIN, 0 } };
				const int ready = ::poll( files, 2, -1 );

				// a savestate stops every thread with a signal, which ends the wait.
				if( ready < 0 && errno == EINTR )
					continue;

				if( ready < 0 || files[ 1 ].revents )
					break;
			}

			drain( );
		}
	};

	RawInputThread::RawInputThread( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	RawInputThread::~RawInputThread( ) {
		stop( );
	}

	bool RawInputThread::start( void* game_window, RawMouseDeltas* deltas ) {
		stop( );
		m_impl = std::make_unique< impl_t >( );

		impl_t& impl = *m_impl;

		if( !game_window || !deltas )
			return impl.fail( "the game has no window yet" );

		impl.m_exit = eventfd( 0, EFD_CLOEXEC | EFD_NONBLOCK );
		if( impl.m_exit < 0 )
			return impl.fail( "its event couldn't be made" );

		if( !impl.read_sdl_masks( game_window ) )
			return false;

		if( !impl.connect( ) ) {
			impl.disconnect( );
			return false;
		}

		impl.m_deltas = deltas;
		impl.m_thread = std::thread{ &impl_t::run, &impl };

		return true;
	}

	void RawInputThread::stop( ) {
		if( !m_impl || !m_impl->m_thread.joinable( ) )
			return;

		set_game_capture( false );
		eventfd_write( m_impl->m_exit, 1 );
		m_impl->m_thread.join( );
		m_impl->disconnect( );
	}

	bool RawInputThread::running( ) const noexcept {
		return m_impl && m_impl->m_thread.joinable( );
	}

	// SDL keeps the mouse until a report has come here that says how far it moved. so a server that sends the thread
	// nothing, or a mouse that says where it is, leaves the game's mouse as it was.
	void RawInputThread::set_game_capture( bool captured ) noexcept {
		if( !m_impl || !m_impl->m_thread.joinable( ) )
			return;

		const bool holds = captured && m_impl->m_heard.load( std::memory_order_acquire );
		if( holds != m_impl->m_holds.load( std::memory_order_relaxed ) )
			m_impl->hold( holds );
	}

	// SDL asks for the raw motion once, when it starts.
	void RawInputThread::reclaim( ) noexcept {
	}

	bool RawInputThread::legacy_off( ) const noexcept {
		return m_impl && m_impl->m_holds.load( std::memory_order_relaxed );
	}

	std::uint64_t RawInputThread::reports( ) const noexcept {
		return m_impl ? m_impl->m_reports.load( std::memory_order_relaxed ) : 0;
	}

	std::uint64_t RawInputThread::batches( ) const noexcept {
		return m_impl ? m_impl->m_batches.load( std::memory_order_relaxed ) : 0;
	}

	const char* RawInputThread::problem( ) const noexcept {
		return m_impl ? m_impl->m_problem : nullptr;
	}

	void RawInputThread::describe( char* out, std::size_t size ) const noexcept {
		std::snprintf( out, size, "SDL %s the mouse move", legacy_off( ) ? "doesn't hear" : "hears" );
	}

	void* focused_sdl_window( bool& holds_mouse ) noexcept {
		const sdl_t* const sdl    = game_sdl( );
		void* const        window = sdl ? sdl->m_keyboard_focus( ) : nullptr;
		holds_mouse               = window && sdl->m_relative_mode( ) != 0;

		return window;
	}

	const char* sdl_cursor_state( ) noexcept {
		const sdl_t* const sdl = game_sdl( );
		if( !sdl )
			return "";

		// SDL_QUERY (-1) asks without a change.
		const bool visible = sdl->m_show_cursor( -1 ) == 1;
		const bool holds   = sdl->m_relative_mode( ) != 0;

		if( visible )
			return holds ? ", SDL: visible, mouse held" : ", SDL: visible, mouse free";

		return holds ? ", SDL: hidden, mouse held" : ", SDL: hidden, mouse free";
	}
}
