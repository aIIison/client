#include "restart_cover.h"

#include "library_functions_linux.h"
#include "restart_cover_linux.h"
#include "restart_cover_picture.h"
#include "user_data.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// the restart's cover on Linux. p2sr becomes the game, so the cover is a process of its own, with an X11 window like the
// game's (XWayland's on a Wayland desktop). the new game's core finds it by a socket named after p2sr's process.
namespace p2sr::os {
	namespace {
		// what the old game tells p2sr: its window and its picture. and what p2sr tells the new game's core: p2sr's own
		// process, which the cover's socket is named after.
		constexpr const char* cover_variable   = "P2SR_RESTART_COVER";
		constexpr const char* process_variable = "P2SR_RESTART_COVER_PROCESS";

		// how long p2sr waits for the cover (as long as the old game does), and the core for the cover's answer.
		constexpr int open_ms{ 3000 };
		constexpr int answer_ms{ 500 };

		// the picture in the size of the old game's window, and the window's place.
		struct cover_t : cover_picture_t {
			int m_x{ }, m_y{ };
		};

		// why there is no cover, for restart_cover_problem.
		std::string g_problem;

		// the core's connection to the cover, which shows as long as this is open.
		int g_cover{ -1 };

		// true once there is something to read, or nobody is left to write it, within the time.
		bool readable( int file, int wait_ms ) {
			pollfd waiting{ file, POLLIN, 0 };
			return poll( &waiting, 1, wait_ms ) == 1;
		}

		// -- the old game's window --

		struct sdl_t {
			const char* ( *m_video_driver )( );
			void* ( *m_keyboard_focus )( );
			void ( *m_window_position )( void* window, int* x, int* y );
			void ( *m_window_size )( void* window, int* width, int* height );
		};

		bool load_sdl( sdl_t& sdl ) noexcept {
			void* const library = loaded_library( sdl_library );

			return find_function( library, "SDL_GetCurrentVideoDriver", sdl.m_video_driver ) &&
			       find_function( library, "SDL_GetKeyboardFocus", sdl.m_keyboard_focus ) &&
			       find_function( library, "SDL_GetWindowPosition", sdl.m_window_position ) &&
			       find_function( library, "SDL_GetWindowSize", sdl.m_window_size );
		}

		// place, size and the bar's percent, as open_restart_cover reads them; or why there is nothing to cover.
		std::string describe_window( float percent ) {
			sdl_t sdl{ };
			if( !load_sdl( sdl ) )
				return "the old game had no SDL2";

			// a Wayland window doesn't know its place.
			const char* driver = sdl.m_video_driver( );
			if( !driver || std::strcmp( driver, "x11" ) != 0 )
				return "the old game's window wasn't an X11 one";

			// the cover goes above everything, so another program in front would vanish below it.
			void* const window = sdl.m_keyboard_focus( );
			if( !window )
				return "the old game wasn't in front";

			int x{ }, y{ }, width{ }, height{ };
			sdl.m_window_position( window, &x, &y );
			sdl.m_window_size( window, &width, &height );

			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%d %d %d %d %.3f", x, y, width, height, static_cast< double >( percent ) );

			return text;
		}

		// -- the cover's socket --

		// the zero byte in front makes the name abstract: it is no file, so none stays behind, and Steam's container has it
		// too.
		sockaddr_un cover_address( long process ) {
			sockaddr_un address{ };
			address.sun_family = AF_UNIX;
			std::snprintf( address.sun_path + 1, sizeof( address.sun_path ) - 1, "p2sr-restart-cover-%ld", process );

			return address;
		}

		// a connection to the cover of that process; -1 when none shows.
		int connect_cover( long process ) {
			const sockaddr_un address = cover_address( process );
			const int         cover   = socket( AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0 );
			if( connect( cover, reinterpret_cast< const sockaddr* >( &address ), sizeof( address ) ) == 0 )
				return cover;

			close( cover );
			return -1;
		}

		// where the cover answers; -1 with the reason in errno.
		int open_socket( long process ) {
			const sockaddr_un address  = cover_address( process );
			const int         listener = socket( AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0 );
			if( listener < 0 )
				return -1;

			const bool named = bind( listener, reinterpret_cast< const sockaddr* >( &address ), sizeof( address ) ) == 0;
			return named && listen( listener, 4 ) == 0 ? listener : -1;
		}

		// who called the cover last. the old game only looks whether somebody answers, and hangs up. the new game's core sends
		// a byte, gets the bar's percent and stays connected as long as it needs the cover.
		struct caller_t {
			int  m_connection{ -1 };
			bool m_has_bar{ };
		};

		// the caller has sent its byte or hung up. true when that ends the cover.
		bool answer( caller_t& caller, float percent ) {
			if( caller.m_has_bar )
				return true;

			char question{ };
			if( recv( caller.m_connection, &question, 1, 0 ) == 1 ) {
				send( caller.m_connection, &percent, sizeof( percent ), MSG_NOSIGNAL );
				caller.m_has_bar = true;
				return false;
			}

			close( caller.m_connection );
			caller.m_connection = -1;

			return false;
		}

		// -- the cover's window --

		// Xlib's names for windows, pictures and atoms.
		using xid_t = unsigned long;

		// XSetWindowAttributes. the layout of this and of the functions below never changes, so a build needs no X headers.
		struct x_attributes_t {
			xid_t         m_background_pixmap;
			unsigned long m_background_pixel;
			xid_t         m_border_pixmap;
			unsigned long m_border_pixel;
			int           m_bit_gravity;
			int           m_window_gravity;
			int           m_backing_store;
			unsigned long m_backing_planes;
			unsigned long m_backing_pixel;
			int           m_save_under;
			long          m_event_mask;
			long          m_do_not_propagate;
			int           m_override_redirect;
			xid_t         m_colormap;
			xid_t         m_cursor;
		};

		// CWBackPixmap, CWOverrideRedirect and CWDontPropagate; ButtonPressMask and ButtonReleaseMask.
		constexpr unsigned long attributes_mask{ 1 << 0 | 1 << 9 | 1 << 12 };
		constexpr long          clicks{ 1 << 2 | 1 << 3 };

		constexpr int          z_pixmap{ 2 };
		constexpr unsigned int input_output{ 1 };
		constexpr xid_t        atom_type{ 4 };
		constexpr int          colour_depth{ 24 };

		struct x11_t {
			// the display, the file it is reached by, and its screen.
			void* ( *m_open_display )( const char* name );
			int ( *m_connection )( void* display );
			int ( *m_screen )( void* display );
			xid_t ( *m_root )( void* display );
			int ( *m_depth )( void* display, int screen );
			void* ( *m_visual )( void* display, int screen );
			void* ( *m_context )( void* display, int screen );

			// the picture.
			xid_t ( *m_create_pixmap )( void* display, xid_t root, unsigned int width, unsigned int height, unsigned int depth );
			void* ( *m_create_image )( void* display, void* visual, unsigned int depth, int format, int offset, char* data, unsigned int width, unsigned int height, int pad, int line_size );
			int ( *m_put_image )( void* display, xid_t target, void* context, void* image, int from_x, int from_y, int x, int y, unsigned int width, unsigned int height );

			// the window.
			xid_t ( *m_create_window )( void* display, xid_t parent, int x, int y, unsigned int width, unsigned int height, unsigned int border, int depth, unsigned int type, void* visual, unsigned long mask, x_attributes_t* attributes );
			xid_t ( *m_atom )( void* display, const char* name, int only_if_exists );
			int ( *m_change_property )( void* display, xid_t window, xid_t property, xid_t type, int format, int mode, const unsigned char* data, int count );
			int ( *m_store_name )( void* display, xid_t window, const char* name );
			int ( *m_set_background )( void* display, xid_t window, xid_t pixmap );
			int ( *m_clear_area )( void* display, xid_t window, int x, int y, unsigned int width, unsigned int height, int exposures );
			int ( *m_map_raised )( void* display, xid_t window );
			int ( *m_raise )( void* display, xid_t window );

			// sends what is written so far; the first one waits until the server has done it.
			int ( *m_sync )( void* display, int discard );
			int ( *m_flush )( void* display );
		};

		// false with the reason in dlerror.
		bool load_x11( x11_t& x11 ) noexcept {
			void* const library = dlopen( "libX11.so.6", RTLD_NOW );

			return find_function( library, "XOpenDisplay", x11.m_open_display ) &&
			       find_function( library, "XConnectionNumber", x11.m_connection ) &&
			       find_function( library, "XDefaultScreen", x11.m_screen ) &&
			       find_function( library, "XDefaultRootWindow", x11.m_root ) &&
			       find_function( library, "XDefaultDepth", x11.m_depth ) &&
			       find_function( library, "XDefaultVisual", x11.m_visual ) &&
			       find_function( library, "XDefaultGC", x11.m_context ) &&
			       find_function( library, "XCreatePixmap", x11.m_create_pixmap ) &&
			       find_function( library, "XCreateImage", x11.m_create_image ) &&
			       find_function( library, "XPutImage", x11.m_put_image ) &&
			       find_function( library, "XCreateWindow", x11.m_create_window ) &&
			       find_function( library, "XInternAtom", x11.m_atom ) &&
			       find_function( library, "XChangeProperty", x11.m_change_property ) &&
			       find_function( library, "XStoreName", x11.m_store_name ) &&
			       find_function( library, "XSetWindowBackgroundPixmap", x11.m_set_background ) &&
			       find_function( library, "XClearArea", x11.m_clear_area ) &&
			       find_function( library, "XMapRaised", x11.m_map_raised ) &&
			       find_function( library, "XRaiseWindow", x11.m_raise ) &&
			       find_function( library, "XSync", x11.m_sync ) &&
			       find_function( library, "XFlush", x11.m_flush );
		}

		// an X11 window with the cover's picture. an X error, or the display's end, ends the process: that is Xlib's own way.
		class CoverWindow {
		public:
			// shows the cover; says why it can't, or nothing.
			std::string open( cover_t& cover );

			// false while the server stands still, as it can while it changes the display mode. writing to it would hold the
			// cover up then.
			bool takes_more( ) const;

			// goes above what came to the front since, and draws the bar if it moved in the cover's frame.
			void next_frame( const cover_bar_t& bar, bool moved );

		private:
			void send_picture( cover_t& cover );
			void send_part( int x, int y, unsigned int width, unsigned int height );
			void create( const cover_t& cover );

			x11_t m_x11{ };
			void* m_display{ };
			int   m_screen{ };

			// the window, and the picture that is its background.
			xid_t        m_window{ }, m_picture{ };
			unsigned int m_width{ }, m_height{ };

			// the picture has a bar that the window doesn't show yet.
			bool m_unseen{ };

			// the cover's frame as Xlib wants it, by the frame's address.
			void* m_image{ };
		};

		std::string CoverWindow::open( cover_t& cover ) {
			if( !load_x11( m_x11 ) )
				return dlerror( );

			m_display = m_x11.m_open_display( nullptr );
			if( !m_display )
				return "no X server answers (DISPLAY=" + environment_variable( "DISPLAY" ) + ")";

			// the picture's pixels go to the server as they are.
			m_screen = m_x11.m_screen( m_display );
			if( m_x11.m_depth( m_display, m_screen ) != colour_depth )
				return "the X screen's colours aren't 24 bits deep";

			m_width  = static_cast< unsigned int >( cover.m_width );
			m_height = static_cast< unsigned int >( cover.m_height );
			send_picture( cover );
			create( cover );

			// on screen once the server has answered.
			m_x11.m_map_raised( m_display, m_window );
			m_x11.m_sync( m_display, 0 );

			return { };
		}

		// the cover's first frame.
		void CoverWindow::send_picture( cover_t& cover ) {
			compose_cover( cover, cover.m_from );
			void* const visual = m_x11.m_visual( m_display, m_screen );
			char* const pixels = reinterpret_cast< char* >( cover.m_frame.data( ) );
			m_image            = m_x11.m_create_image( m_display, visual, colour_depth, z_pixmap, 0, pixels, m_width, m_height, 32, 0 );

			m_picture = m_x11.m_create_pixmap( m_display, m_x11.m_root( m_display ), m_width, m_height, colour_depth );
			send_part( 0, 0, m_width, m_height );
		}

		// a part of the frame, into the server's picture.
		void CoverWindow::send_part( int x, int y, unsigned int width, unsigned int height ) {
			void* const context = m_x11.m_context( m_display, m_screen );
			m_x11.m_put_image( m_display, m_picture, context, m_image, x, y, x, y, width, height );
		}

		// no window manager handles the window: no frame, no keyboard, no task bar. it hears no input either, and clicks on it
		// go nowhere, as on Windows.
		void CoverWindow::create( const cover_t& cover ) {
			// the server draws the background by itself, also where another window was above it.
			x_attributes_t attributes{ };
			attributes.m_background_pixmap = m_picture;
			attributes.m_do_not_propagate  = clicks;
			attributes.m_override_redirect = 1;

			// its depth and visual are the root window's.
			m_window = m_x11.m_create_window( m_display, m_x11.m_root( m_display ), cover.m_x, cover.m_y, m_width, m_height, 0, 0, input_output, nullptr, attributes_mask, &attributes );
			m_x11.m_store_name( m_display, m_window, "P2SR Client" );

			// some Wayland desktops (sway, labwc) give such a window the keyboard, unless it says that it is one of a popup's kinds.
			const xid_t kind    = m_x11.m_atom( m_display, "_NET_WM_WINDOW_TYPE", 0 );
			const xid_t utility = m_x11.m_atom( m_display, "_NET_WM_WINDOW_TYPE_UTILITY", 0 );
			m_x11.m_change_property( m_display, m_window, kind, atom_type, 32, 0, reinterpret_cast< const unsigned char* >( &utility ), 1 );
		}

		bool CoverWindow::takes_more( ) const {
			pollfd connection{ m_x11.m_connection( m_display ), POLLOUT, 0 };
			return poll( &connection, 1, 0 ) == 1;
		}

		// Xlib waits before every write until the server takes more, so a frame has only one. the picture's new bar comes
		// last, as Xlib sends it together with everything before it, and the window shows it in the next frame.
		void CoverWindow::next_frame( const cover_bar_t& bar, bool moved ) {
			const unsigned int width  = static_cast< unsigned int >( bar.m_right - bar.m_left );
			const unsigned int height = static_cast< unsigned int >( bar.m_bottom - bar.m_top );

			// a picture that was drawn into has to be set as the background again.
			if( m_unseen ) {
				m_x11.m_set_background( m_display, m_window, m_picture );
				m_x11.m_clear_area( m_display, m_window, bar.m_left, bar.m_top, width, height, 0 );
			}

			m_x11.m_raise( m_display, m_window );

			m_unseen = moved;
			if( moved )
				send_part( bar.m_left, bar.m_top, width, height );

			m_x11.m_flush( m_display );
		}

		// -- the cover's process --

		// moves the bar on until the new game's core takes it over, and returns once the core lets go of the cover, or once
		// launch_end can be read: the process that was p2sr, by then Steam's helper or the game, is gone.
		void show_cover( cover_t& cover, CoverWindow& window, int listener, int launch_end ) {
			const auto start   = std::chrono::steady_clock::now( );
			float      percent = cover.m_from;
			caller_t   caller;

			for( ;; ) {
				// until the next frame is due, or something happens. poll skips a file that is -1.
				const int calls = caller.m_has_bar ? -1 : listener;
				pollfd    files[]{ { launch_end, POLLIN, 0 }, { caller.m_connection, POLLIN, 0 }, { calls, POLLIN, 0 } };
				poll( files, 3, cover_frame_ms );
				const bool launch_ended = files[ 0 ].revents != 0;
				const bool heard        = files[ 1 ].revents != 0;
				const bool called       = files[ 2 ].revents != 0;

				if( launch_ended || ( heard && answer( caller, percent ) ) )
					return;

				// a new caller takes the place of a silent one.
				if( called && !caller.m_has_bar ) {
					close( caller.m_connection );
					caller.m_connection = accept4( listener, nullptr, nullptr, SOCK_CLOEXEC );
				}

				if( !window.takes_more( ) )
					continue;

				// the bar stays where the core took it over.
				bool moved{ };

				if( !caller.m_has_bar && cover.m_bar.m_found ) {
					const auto now = std::chrono::steady_clock::now( );
					percent        = cover_percent_after( cover.m_from, std::chrono::duration< float >( now - start ).count( ) );
					moved          = compose_cover( cover, percent );
				}

				window.next_frame( cover.m_bar, moved );
			}
		}

		std::string not_started( int error ) {
			return std::string( "its process couldn't start: " ) + std::strerror( error );
		}

		// tells p2sr why the cover can't show, or nothing. the ending zero goes with it, so that nothing is a byte too. false
		// once p2sr has stopped waiting.
		bool tell( int report, const std::string& problem ) {
			return write( report, problem.c_str( ), problem.size( ) + 1 ) > 0;
		}

		// the process: tells p2sr that the cover shows, or why not, and shows it until it isn't needed any more.
		[[noreturn]] void run_cover( cover_t& cover, long process, int launch_end, int report ) {
			// SIGALRM ends it at the limit, whatever it waits for. the old game may have blocked or ignored signals, and a new
			// process inherits that.
			sigset_t none;
			sigemptyset( &none );
			sigprocmask( SIG_SETMASK, &none, nullptr );
			signal( SIGALRM, SIG_DFL );
			alarm( cover_give_up_ms / 1000 );

			// open it. somebody who can connect to its socket knows that it shows.
			CoverWindow window;
			std::string problem  = window.open( cover );
			const int   listener = problem.empty( ) ? open_socket( process ) : -1;
			if( problem.empty( ) && listener < 0 )
				problem = std::string( "its socket couldn't open: " ) + std::strerror( errno );

			// once p2sr has stopped waiting the cover is too late.
			const bool told = tell( report, problem );
			close( report );

			if( told && problem.empty( ) )
				show_cover( cover, window, listener, launch_end );

			_exit( 0 );
		}

		// what the cover's process told: why it can't show, or nothing.
		std::string read_report( int report ) {
			if( !readable( report, open_ms ) )
				return "it didn't show in time";

			char text[ 256 ]{ };
			return read( report, text, sizeof( text ) - 1 ) > 0 ? text : "its process ended";
		}

		// the old game's window, as name_restart_cover describes it, and its picture in that window's size; says why there is
		// nothing to show, or nothing.
		std::string read_cover( const std::string& window, const std::string& picture, cover_t& cover ) {
			int width{ }, height{ };
			if( std::sscanf( window.c_str( ), "%d %d %d %d %f", &cover.m_x, &cover.m_y, &width, &height, &cover.m_from ) != 5 )
				return window;

			if( !read_cover_picture( picture, cover ) )
				return "the old game's picture couldn't be read";

			// a fullscreen game draws a smaller picture when its resolution is lower than the monitor's.
			cover.m_bar = find_cover_bar( cover );
			if( !scale_cover_picture( cover, width, height ) )
				return "the old game's window had no usable size";

			return { };
		}

		// p2sr: starts the cover's process and waits until it shows; says why it doesn't, or nothing.
		std::string start_cover( cover_t& cover ) {
			// a file that can be read once this process has ended, whatever it is by then: p2sr, Steam's helpers or the game.
			const long process    = getpid( );
			const int  launch_end = static_cast< int >( syscall( SYS_pidfd_open, process, 0 ) );

			int report[ 2 ];
			if( launch_end < 0 || pipe2( report, O_CLOEXEC ) != 0 )
				return not_started( errno );

			// the process between ends at once, so the cover isn't a child of this one: outside Steam's container this one
			// becomes Steam's reaper, which would wait for the cover, and the cover for the reaper.
			const pid_t between    = fork( );
			const int   fork_error = errno;

			if( between == 0 ) {
				close( report[ 0 ] );
				const pid_t shows = fork( );
				if( shows == 0 )
					run_cover( cover, process, launch_end, report[ 1 ] );

				if( shows < 0 )
					tell( report[ 1 ], not_started( errno ) );

				_exit( 0 );
			}

			// what only the cover needs.
			close( launch_end );
			close( report[ 1 ] );

			if( between > 0 )
				waitpid( between, nullptr, 0 );

			const std::string problem = between > 0 ? read_report( report[ 0 ] ) : not_started( fork_error );
			close( report[ 0 ] );

			return problem;
		}
	}

	// -- the old game --

	// "x y width height percent|picture". when there is nothing to cover, the reason stands in place of the numbers.
	void name_restart_cover( const std::string& picture, float percent ) {
		set_environment_variable( cover_variable, describe_window( percent ) + "|" + picture );
	}

	// nothing to allow, as the cover takes no focus here. p2sr has the variable by now, so this game doesn't need it.
	void allow_restart_cover( std::uint32_t ) {
		set_environment_variable( cover_variable, { } );
	}

	bool restart_cover_shown( std::uint32_t process ) {
		const int cover = connect_cover( static_cast< long >( process ) );
		if( cover < 0 )
			return false;

		close( cover );
		return true;
	}

	// -- p2sr --

	bool open_restart_cover( ) {
		const std::string value = environment_variable( cover_variable );
		set_environment_variable( cover_variable, { } );

		// the number of an earlier restart goes. an update's new p2sr runs in the same process, whose cover still shows.
		const std::string process = std::to_string( getpid( ) );
		if( environment_variable( process_variable ) != process )
			set_environment_variable( process_variable, { } );

		// is this a restart with a picture?
		const std::size_t end = value.find( '|' );
		if( end == std::string::npos )
			return false;

		// nobody else needs the picture's file.
		cover_t           cover;
		const std::string picture = value.substr( end + 1 );
		g_problem                 = read_cover( value.substr( 0, end ), picture, cover );
		unlink( picture.c_str( ) );

		if( g_problem.empty( ) )
			g_problem = start_cover( cover );

		if( !g_problem.empty( ) )
			return false;

		// the new game's core finds the cover by it.
		set_environment_variable( process_variable, process );
		return true;
	}

	const std::string& restart_cover_problem( ) noexcept {
		return g_problem;
	}

	// -- the new game's core --

	float restart_cover_percent( ) {
		const std::string process = environment_variable( process_variable );
		g_cover                   = connect_cover( std::strtol( process.c_str( ), nullptr, 10 ) );
		if( g_cover < 0 )
			return -1.0f;

		// any byte is the question.
		float percent{ -1.0f };
		if( send( g_cover, "", 1, MSG_NOSIGNAL ) == 1 && readable( g_cover, answer_ms ) )
			recv( g_cover, &percent, sizeof( percent ), 0 );

		// no answer in time: hang up. once the cover runs again it finds that nobody is there any more, and closes.
		if( percent < 0.0f ) {
			close( g_cover );
			g_cover = -1;
		}

		return percent;
	}

	void close_restart_cover( ) {
		// the cover closes when whoever asked for the percent hangs up. without the boot screen nobody has asked yet, so ask
		// first.
		if( g_cover < 0 && restart_cover_percent( ) < 0.0f )
			return;

		close( g_cover );
		g_cover = -1;
	}
}
