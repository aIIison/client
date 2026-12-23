// a fast mouse for a hidden test game on Linux, and what it costs the game thread (docs/re/raw_mouse.md, "What a
// fast mouse costs on Linux"). mouse_cost.ps1 preloads this into the game it starts, and into nothing else.
//
// it puts the mouse's reports into what the game's own X connection reads, as the X server would have sent them, so
// they take the game's whole way: xcb, Xlib, SDL, the launcher, the input system. nothing is sent to an X server.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <link.h>
#include <poll.h>
#include <pthread.h>
#include <string>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
	// the X protocol's sizes and types (X11/Xproto.h, X11/extensions/XI2proto.h).
	constexpr std::size_t   packet_size{ 32 };
	constexpr std::uint8_t  reply_type{ 1 };
	constexpr std::uint8_t  keymap_type{ 11 };
	constexpr std::uint8_t  generic_event_type{ 35 };
	constexpr std::uint16_t raw_motion_type{ 17 };

	// one raw motion report as the server sends it: the event, a mask with both axes, and each axis's value
	// accelerated and raw, as 32.32 fixed point.
	struct raw_motion_t {
		std::uint8_t  m_type{ generic_event_type };
		std::uint8_t  m_extension{ };
		std::uint16_t m_sequence{ };
		std::uint32_t m_length{ 9 };  // what follows the first 32 bytes, in 4 bytes
		std::uint16_t m_event{ raw_motion_type };
		std::uint16_t m_device{ };
		std::uint32_t m_time{ };
		std::uint32_t m_detail{ };
		std::uint16_t m_source{ };
		std::uint16_t m_mask_length{ 1 };
		std::uint32_t m_flags{ };
		std::uint32_t m_pad{ };
		std::uint32_t m_mask{ 0b11 };
		std::uint32_t m_values[ 8 ]{ };  // x, y, raw x, raw y: whole part, fraction
	};

	static_assert( sizeof( raw_motion_t ) == packet_size + 36 );

	// where an X connection's incoming bytes are: a report may only go between two packets.
	struct connection_t {
		int           m_fd{ -1 };
		bool          m_setup{ };  // the server's answer to the connection came
		std::uint32_t m_skip{ };   // bytes of the packet still to come after its header
		std::uint32_t m_have{ };   // bytes of the header read so far
		std::uint8_t  m_header[ packet_size ]{ };
		std::uint16_t m_sequence{ };  // the last packet's

		bool between_packets( ) const {
			return m_setup && m_skip == 0 && m_have == 0;
		}

		void read_header( ) {
			std::uint32_t length{ };

			if( !m_setup ) {
				std::uint16_t words{ };
				std::memcpy( &words, m_header + 6, sizeof( words ) );
				m_setup = true;
				m_skip  = words * 4u;

				return;
			}

			const std::uint8_t type = m_header[ 0 ] & 0x7f;
			std::memcpy( &length, m_header + 4, sizeof( length ) );

			if( m_header[ 0 ] == reply_type || type == generic_event_type )
				m_skip = length * 4;

			if( type != keymap_type )
				std::memcpy( &m_sequence, m_header + 2, sizeof( m_sequence ) );
		}

		void follow( const std::uint8_t* bytes, std::size_t count ) {
			while( count > 0 ) {
				const std::uint32_t whole = m_setup ? packet_size : 8;
				const std::uint32_t want  = m_skip ? m_skip : whole - m_have;
				const std::uint32_t part  = count < want ? static_cast< std::uint32_t >( count ) : want;

				if( m_skip )
					m_skip -= part;
				else {
					std::memcpy( m_header + m_have, bytes, part );
					m_have += part;

					if( m_have == whole ) {
						m_have = 0;
						read_header( );
					}
				}

				bytes += part;
				count -= part;
			}
		}
	};

	connection_t       g_connections[ 32 ];
	std::atomic< int > g_connection_count{ };

	connection_t* find_connection( int fd ) {
		for( int index = g_connection_count.load( ) - 1; index >= 0; --index ) {
			if( g_connections[ index ].m_fd == fd )
				return &g_connections[ index ];
		}

		return nullptr;
	}

	std::int64_t clock_ns( clockid_t clock ) {
		timespec time{ };
		clock_gettime( clock, &time );

		return time.tv_sec * 1000000000ll + time.tv_nsec;
	}

	template < typename fn_t >
	fn_t next( const char* name ) {
		return reinterpret_cast< fn_t >( dlsym( RTLD_NEXT, name ) );
	}

	// a function of a library the game has already loaded.
	template < typename fn_t >
	fn_t loaded( const char* library, const char* name ) {
		void* handle = dlopen( library, RTLD_LAZY | RTLD_NOLOAD );
		return handle ? reinterpret_cast< fn_t >( dlsym( handle, name ) ) : nullptr;
	}

	// SDL2's own layouts, as far as they are read here (SDL_events.h, SDL_syswm.h).
	constexpr std::uint32_t mouse_motion_event{ 0x400 };

	struct sdl_event_t {
		std::uint32_t m_type;
		std::uint32_t m_time;
		std::uint32_t m_window;
		std::uint32_t m_which;
		std::uint32_t m_state;
		std::int32_t  m_x;
		std::int32_t  m_y;
		std::int32_t  m_xrel;
		std::int32_t  m_yrel;
	};

	struct sdl_window_info_t {
		std::uint8_t m_version[ 3 ]{ 2, 0, 0 };
		int          m_system{ };
		void*        m_display{ };
		std::uint8_t m_rest[ 64 ]{ };
	};

	constexpr int rates[]{ 0, 1000, 4000, 8000 };
	constexpr int rate_count{ sizeof( rates ) / sizeof( rates[ 0 ] ) };

	// one rate for some seconds.
	struct stage_t {
		int          m_rate{ };
		std::int64_t m_begin_ns{ };
		std::int64_t m_begin_cpu_ns{ };
		std::int64_t m_sent{ };
		std::int64_t m_sent_x{ };
		std::int64_t m_sent_y{ };
		std::int64_t m_got{ };  // motion events the launcher took from SDL
		std::int64_t m_frames{ };
		std::int64_t m_reads{ };
		std::int64_t m_pump_ns{ };
		std::int64_t m_poll_ns{ };
		std::int64_t m_dispatch_ns{ };
		std::int64_t m_read_x{ };  // what the game read from the launcher
		std::int64_t m_read_y{ };
	};

	struct feed_t {
		std::FILE*    m_out{ };
		int           m_seconds{ 10 };
		int           m_rounds{ 3 };
		int           m_step{ };  // of all rounds' stages
		bool          m_feeding{ };
		bool          m_draining{ };
		std::int64_t  m_wait_ns{ };
		std::int64_t  m_ended_ns{ };
		std::int64_t  m_cpu_ns{ };
		stage_t       m_stage;
		int           m_fd{ -1 };
		pthread_t     m_thread{ };
		std::uint8_t  m_extension{ };
		std::uint16_t m_device{ };
	};

	feed_t g_feed;

	bool feeds( int fd ) {
		return g_feed.m_feeding && fd == g_feed.m_fd && pthread_equal( pthread_self( ), g_feed.m_thread );
	}

	// how many reports the mouse has made by now that the game hasn't been given.
	std::int64_t due( std::int64_t now ) {
		const std::int64_t made = ( now - g_feed.m_stage.m_begin_ns ) * g_feed.m_stage.m_rate / 1000000000ll;
		return made - g_feed.m_stage.m_sent;
	}

	// a hand going right for half a second and left for half a second, up and down a little on the way. no two
	// reports in a row are the same.
	void motion( std::int64_t report, int rate, int& x, int& y ) {
		(void)rate;
		const bool right = ( report / 80 ) % 2 == 0;
		x                = ( right ? 1 : -1 ) * ( report % 2 == 0 ? 1 : 2 );
		y                = report % 4 < 2 ? 1 : -1;
	}

	// puts as many due reports as fit behind what the server sent.
	std::size_t add_reports( const connection_t& connection, std::uint8_t* to, std::size_t room ) {
		const std::int64_t now   = clock_ns( CLOCK_MONOTONIC );
		std::size_t        bytes = 0;

		for( std::int64_t left = due( now ); left > 0 && room - bytes >= sizeof( raw_motion_t ); --left ) {
			int x{ };
			int y{ };
			motion( g_feed.m_stage.m_sent, g_feed.m_stage.m_rate, x, y );

			raw_motion_t report;
			report.m_extension   = g_feed.m_extension;
			report.m_sequence    = connection.m_sequence;
			report.m_device      = g_feed.m_device;
			report.m_source      = g_feed.m_device;
			report.m_time        = static_cast< std::uint32_t >( now / 1000000 );
			report.m_values[ 0 ] = report.m_values[ 4 ] = static_cast< std::uint32_t >( x );
			report.m_values[ 2 ] = report.m_values[ 6 ] = static_cast< std::uint32_t >( y );
			std::memcpy( to + bytes, &report, sizeof( report ) );

			bytes += sizeof( report );
			++g_feed.m_stage.m_sent;
			g_feed.m_stage.m_sent_x += x;
			g_feed.m_stage.m_sent_y += y;
		}

		return bytes;
	}

	// the launcher's GetMouseDelta (CSDLMgr slot 21): what the game reads.
	using mouse_delta_fn_t = void ( * )( void* self, int* x, int* y, bool ignore_next );
	mouse_delta_fn_t g_mouse_delta;

	using self_fn_t = void ( * )( void* self );
	self_fn_t g_pump;
	self_fn_t g_poll;
	self_fn_t g_dispatch;

	void dispatch( void* self ) {
		const std::int64_t begin = clock_ns( CLOCK_THREAD_CPUTIME_ID );
		g_dispatch( self );
		if( g_feed.m_feeding )
			g_feed.m_stage.m_dispatch_ns += clock_ns( CLOCK_THREAD_CPUTIME_ID ) - begin;
	}

	void pump( void* self ) {
		const std::int64_t begin = clock_ns( CLOCK_THREAD_CPUTIME_ID );
		g_pump( self );
		if( g_feed.m_feeding ) {
			g_feed.m_stage.m_pump_ns += clock_ns( CLOCK_THREAD_CPUTIME_ID ) - begin;
			++g_feed.m_stage.m_frames;
		}
	}

	void poll_input( void* self ) {
		const std::int64_t begin = clock_ns( CLOCK_THREAD_CPUTIME_ID );
		g_poll( self );
		if( g_feed.m_feeding )
			g_feed.m_stage.m_poll_ns += clock_ns( CLOCK_THREAD_CPUTIME_ID ) - begin;
	}

	template < typename fn_t >
	void replace( void* object, int index, fn_t& original, fn_t with ) {
		void**      slot = *static_cast< void*** >( object ) + index;
		const long  size = sysconf( _SC_PAGESIZE );
		void* const page = reinterpret_cast< void* >( reinterpret_cast< std::uintptr_t >( slot ) & ~( size - 1 ) );
		mprotect( page, static_cast< std::size_t >( size ), PROT_READ | PROT_WRITE );
		original = reinterpret_cast< fn_t >( *slot );
		*slot    = reinterpret_cast< void* >( with );
	}

	void mouse_delta( void* self, int* x, int* y, bool ignore_next ) {
		g_mouse_delta( self, x, y, ignore_next );
		if( !ignore_next && g_feed.m_feeding )
			++g_feed.m_stage.m_reads;
		g_feed.m_stage.m_read_x += *x;
		g_feed.m_stage.m_read_y += *y;
	}

	// a module the game has loaded, by its file's name.
	void* find_module( const char* name ) {
		struct search_t {
			const char* m_name;
			void*       m_module;
		} search{ name, nullptr };

		dl_iterate_phdr(
		    []( dl_phdr_info* info, std::size_t, void* context ) {
			    auto&             search = *static_cast< search_t* >( context );
			    const char* const slash  = std::strrchr( info->dlpi_name, '/' );

			    if( std::strcmp( slash ? slash + 1 : info->dlpi_name, search.m_name ) != 0 )
				    return 0;

			    search.m_module = dlopen( info->dlpi_name, RTLD_LAZY | RTLD_NOLOAD );
			    return 1;
		    },
		    &search );

		return search.m_module;
	}

	void* find_interface( const char* module, const char* name ) {
		using create_fn_t  = void* (*)( const char* name, int* result );
		void* const handle = find_module( module );
		const auto  create = handle ? reinterpret_cast< create_fn_t >( dlsym( handle, "CreateInterface" ) ) : nullptr;

		return create ? create( name, nullptr ) : nullptr;
	}

	bool watch_reads( ) {
		void* const system = find_interface( "inputsystem.so", "InputSystemVersion001" );
		void* const engine = find_interface( "engine.so", "VEngineClient015" );
		std::fprintf( stderr, "feed: input %p engine %p\n", system, engine );

		if( !system || !engine )
			return false;

		void* const launcher = *reinterpret_cast< void** >( static_cast< char* >( system ) + 611 * 4 );
		Dl_info     info{ };
		dladdr( *static_cast< void** >( engine ), &info );
		void* const game = *reinterpret_cast< void** >( static_cast< char* >( info.dli_fbase ) + 0x9d47b4 );
		replace( game, 17, g_dispatch, &dispatch );
		std::fprintf( stderr, "feed: dispatch at %zx\n",
		              reinterpret_cast< char* >( g_dispatch ) - static_cast< char* >( info.dli_fbase ) );
		replace( system, 12, g_poll, &poll_input );
		replace( launcher, 18, g_pump, &pump );
		replace( engine, 161, g_mouse_delta, &mouse_delta );

		return true;
	}

	// finds SDL's X connection and how the server names raw motion on it.
	bool find_mouse( ) {
		using window_fn_t     = void* (*)( );
		using info_fn_t       = int ( * )( void* window, sdl_window_info_t* info );
		using number_fn_t     = int ( * )( void* display );
		using extension_fn_t  = int ( * )( void* display, const char* name, int* opcode, int* event, int* error );
		using pointer_fn_t    = int ( * )( void* display, unsigned long window, int* device );
		const auto focus      = loaded< window_fn_t >( "libSDL2-2.0.so.0", "SDL_GetKeyboardFocus" );
		const auto info_of    = loaded< info_fn_t >( "libSDL2-2.0.so.0", "SDL_GetWindowWMInfo" );
		const auto number_of  = loaded< number_fn_t >( "libX11.so.6", "XConnectionNumber" );
		const auto extension  = loaded< extension_fn_t >( "libX11.so.6", "XQueryExtension" );
		const auto pointer_of = loaded< pointer_fn_t >( "libXi.so.6", "XIGetClientPointer" );

		if( !focus || !info_of || !number_of || !extension || !pointer_of )
			return false;

		sdl_window_info_t info;
		void* const       window = focus( );

		if( !window || !info_of( window, &info ) || !info.m_display )
			return false;

		int opcode{ };
		int event{ };
		int error{ };
		int device{ };

		if( !extension( info.m_display, "XInputExtension", &opcode, &event, &error ) ||
		    !pointer_of( info.m_display, 0, &device ) )
			return false;

		g_feed.m_fd        = number_of( info.m_display );
		g_feed.m_extension = static_cast< std::uint8_t >( opcode );
		g_feed.m_device    = static_cast< std::uint16_t >( device );
		g_feed.m_thread    = pthread_self( );

		return find_connection( g_feed.m_fd ) != nullptr;
	}

	void begin_stage( std::int64_t now ) {
		// back and forth through the rates, so what slowly changes meets them all alike.
		const int round = g_feed.m_step / rate_count;
		const int place = g_feed.m_step % rate_count;

		g_feed.m_stage                = { };
		g_feed.m_stage.m_rate         = rates[ round % 2 == 0 ? place : rate_count - 1 - place ];
		g_feed.m_stage.m_begin_ns     = now;
		g_feed.m_stage.m_begin_cpu_ns = clock_ns( CLOCK_THREAD_CPUTIME_ID );
		g_feed.m_feeding              = true;
	}

	void write_stage( ) {
		const stage_t& stage = g_feed.m_stage;
		const double   ms    = 1e-6;
		std::fprintf( g_feed.m_out,
		              "stage rate %d seconds %.4f cpu_ms %.3f pump_ms %.3f poll_ms %.3f dispatch_ms %.3f reads %lld "
		              "pumps %lld sent %lld got %lld counts_sent %lld %lld "
		              "counts_read %lld %lld\n",
		              stage.m_rate, static_cast< double >( g_feed.m_ended_ns - stage.m_begin_ns ) * 1e-9,
		              static_cast< double >( g_feed.m_cpu_ns ) * ms, stage.m_pump_ns * ms, stage.m_poll_ns * ms,
		              stage.m_dispatch_ns * ms, static_cast< long long >( stage.m_reads ),
		              static_cast< long long >( stage.m_frames ), static_cast< long long >( stage.m_sent ),
		              static_cast< long long >( stage.m_got ), static_cast< long long >( stage.m_sent_x ),
		              static_cast< long long >( stage.m_sent_y ), static_cast< long long >( stage.m_read_x ),
		              static_cast< long long >( stage.m_read_y ) );
		std::fflush( g_feed.m_out );
	}

	// once per SDL_PollEvent: starts, ends and reports the stages.
	void step( ) {
		const std::int64_t now = clock_ns( CLOCK_MONOTONIC );

		if( g_feed.m_feeding ) {
			if( now - g_feed.m_stage.m_begin_ns < g_feed.m_seconds * 1000000000ll )
				return;

			g_feed.m_cpu_ns   = clock_ns( CLOCK_THREAD_CPUTIME_ID ) - g_feed.m_stage.m_begin_cpu_ns;
			g_feed.m_ended_ns = now;
			g_feed.m_feeding  = false;
			g_feed.m_draining = true;
			g_feed.m_wait_ns  = now + 500000000ll;

			return;
		}

		if( now < g_feed.m_wait_ns )
			return;

		// the script says when the level runs.
		if( g_feed.m_step == 0 &&
		    access( ( std::string( std::getenv( "P2SR_MOUSE_FEED" ) ) + ".go" ).c_str( ), F_OK ) != 0 ) {
			g_feed.m_wait_ns = now + 500000000ll;
			return;
		}

		if( g_feed.m_draining ) {
			write_stage( );
			g_feed.m_draining = false;
			++g_feed.m_step;
		}

		if( g_feed.m_step < g_feed.m_rounds * rate_count )
			begin_stage( now );
		else {
			std::fputs( "done\n", g_feed.m_out );
			std::fclose( g_feed.m_out );
			g_feed.m_out = nullptr;
		}
	}
}

extern "C" {
int connect( int fd, const sockaddr* address, socklen_t size ) {
	static const auto original = next< int ( * )( int, const sockaddr*, socklen_t ) >( "connect" );
	const int         result   = original( fd, address, size );

	// the address starts with a zero byte in the abstract namespace.
	const auto*       unix_address = reinterpret_cast< const sockaddr_un* >( address );
	constexpr char    folder[]{ "/tmp/.X11-unix/X" };
	const std::size_t length = sizeof( folder ) - 1;
	const int         index  = g_connection_count.load( );

	if( result == 0 && address->sa_family == AF_UNIX && index < 32 &&
	    ( std::strncmp( unix_address->sun_path, folder, length ) == 0 ||
	      std::memcmp( unix_address->sun_path + 1, folder, length ) == 0 ) ) {
		g_connections[ index ]      = { };
		g_connections[ index ].m_fd = fd;
		g_connection_count          = index + 1;
	}

	return result;
}

ssize_t recv( int fd, void* to, std::size_t size, int flags ) {
	static const auto original = next< ssize_t ( * )( int, void*, std::size_t, int ) >( "recv" );
	const ssize_t     count    = original( fd, to, size, flags );

	if( count > 0 && !( flags & MSG_PEEK ) ) {
		if( connection_t* connection = find_connection( fd ) )
			connection->follow( static_cast< const std::uint8_t* >( to ), static_cast< std::size_t >( count ) );
	}

	return count;
}

ssize_t recvmsg( int fd, msghdr* message, int flags ) {
	static const auto original   = next< ssize_t ( * )( int, msghdr*, int ) >( "recvmsg" );
	ssize_t           count      = original( fd, message, flags );
	connection_t*     connection = find_connection( fd );

	if( !connection || message->msg_iovlen != 1 )
		return count;

	auto* const       to   = static_cast< std::uint8_t* >( message->msg_iov[ 0 ].iov_base );
	const std::size_t real = count > 0 ? static_cast< std::size_t >( count ) : 0;
	connection->follow( to, real );

	// nothing came or whole packets did: the reports go behind them.
	if( count != 0 && feeds( fd ) && connection->between_packets( ) ) {
		const std::size_t added = add_reports( *connection, to + real, message->msg_iov[ 0 ].iov_len - real );

		if( added > 0 ) {
			// a call that got nothing leaves these as they were passed in, and xcb reads them after any bytes.
			if( count < 0 ) {
				message->msg_controllen = 0;
				message->msg_flags      = 0;
			}

			count = static_cast< ssize_t >( real + added );
		}
	}

	return count;
}

int poll( pollfd* files, nfds_t count, int timeout ) {
	static const auto original = next< int ( * )( pollfd*, nfds_t, int ) >( "poll" );

	if( count == 1 && ( files->events & POLLIN ) && feeds( files->fd ) && due( clock_ns( CLOCK_MONOTONIC ) ) > 0 ) {
		const int ready = original( files, count, 0 );
		files->revents |= POLLIN;

		return ready < 0 ? ready : 1;
	}

	return original( files, count, timeout );
}

int SDL_PollEvent( sdl_event_t* event ) {
	static const auto original = loaded< int ( * )( sdl_event_t* ) >( "libSDL2-2.0.so.0", "SDL_PollEvent" );

	if( g_feed.m_out )
		step( );

	const int got = original( event );

	if( got && event->m_type == mouse_motion_event && ( event->m_xrel || event->m_yrel ) )
		++g_feed.m_stage.m_got;

	return got;
}

// the game takes the mouse once it is in a level: the first stage starts some seconds after.
int SDL_SetRelativeMouseMode( int on ) {
	static const auto original = loaded< int ( * )( int ) >( "libSDL2-2.0.so.0", "SDL_SetRelativeMouseMode" );
	const int         result   = original( on );
	const char* const path     = std::getenv( "P2SR_MOUSE_FEED" );

	if( !on || !path || g_feed.m_fd >= 0 || !find_mouse( ) )
		return result;

	if( const char* const seconds = std::getenv( "P2SR_MOUSE_FEED_SECONDS" ) )
		g_feed.m_seconds = std::atoi( seconds );

	if( const char* const rounds = std::getenv( "P2SR_MOUSE_FEED_ROUNDS" ) )
		g_feed.m_rounds = std::atoi( rounds );

	const bool reads = watch_reads( );
	g_feed.m_out     = std::fopen( path, "w" );
	g_feed.m_wait_ns = clock_ns( CLOCK_MONOTONIC ) + 20000000000ll;

	if( g_feed.m_out ) {
		std::fprintf( g_feed.m_out, "mouse device %d extension %d relative %d reads watched %d\n", g_feed.m_device,
		              g_feed.m_extension, result, reads );
		std::fflush( g_feed.m_out );
	}

	return result;
}
}
