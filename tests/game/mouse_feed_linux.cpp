// a fast mouse for a hidden test game on Linux, and what it costs the game's main thread (docs/re/raw_mouse.md, "Linux:
// what a fast mouse costs"). mouse_cost.ps1 preloads this into the game it starts, and into nothing else. the reports
// go into what the game's own X connections read, as a server would have sent them; no X server gets anything.
#include "launcher/sdl_manager.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <link.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
	constexpr std::int64_t second_ns{ 1'000'000'000 };

	std::int64_t clock_ns( clockid_t clock ) {
		timespec time{ };
		clock_gettime( clock, &time );

		return time.tv_sec * second_ns + time.tv_nsec;
	}

	template < typename number_t >
	number_t read( const std::uint8_t* from ) {
		number_t number{ };
		std::memcpy( &number, from, sizeof( number ) );

		return number;
	}

	// the C library's own function behind one this library replaces.
	template < typename function_t >
	function_t next( const char* name ) {
		return reinterpret_cast< function_t >( dlsym( RTLD_NEXT, name ) );
	}

	// a function of the game's SDL.
	template < typename function_t >
	function_t sdl( const char* name ) {
		void* const library = dlopen( "libSDL2-2.0.so.0", RTLD_LAZY | RTLD_NOLOAD );
		return library ? reinterpret_cast< function_t >( dlsym( library, name ) ) : nullptr;
	}

	// ---- the X protocol, as far as it is used here (X11/Xproto.h, X11/extensions/XI2proto.h) ----

	constexpr std::size_t   setup_size{ 8 };
	constexpr std::size_t   packet_size{ 32 };
	constexpr std::uint8_t  reply_type{ 1 };
	constexpr std::uint8_t  motion_notify_type{ 6 };
	constexpr std::uint8_t  keymap_type{ 11 };
	constexpr std::uint8_t  generic_event_type{ 35 };
	constexpr std::uint16_t raw_motion_type{ 17 };
	constexpr std::uint8_t  first_extension{ 128 };
	constexpr std::uint8_t  select_events_request{ 46 };  // XISelectEvents
	constexpr std::uint16_t all_master_devices{ 1 };

	// the server's own devices, made in this order by every X server: the pointer all mice move, and one of them.
	constexpr std::uint16_t core_pointer{ 2 };
	constexpr std::uint16_t test_pointer{ 4 };

	// one report as a client that asked for raw motion gets it: a mask with both axes, and each axis's value
	// accelerated and raw, in 32.32 fixed point.
	struct raw_motion_t {
		std::uint8_t  m_type{ generic_event_type };
		std::uint8_t  m_extension{ };
		std::uint16_t m_sequence{ };
		std::uint32_t m_length{ 9 };  // what follows the first 32 bytes, in 4 bytes
		std::uint16_t m_event{ raw_motion_type };
		std::uint16_t m_device{ core_pointer };
		std::uint32_t m_time{ };
		std::uint32_t m_detail{ };
		std::uint16_t m_source{ test_pointer };
		std::uint16_t m_mask_length{ 1 };
		std::uint32_t m_flags{ };
		std::uint32_t m_pad{ };
		std::uint32_t m_mask{ 0b11 };
		std::uint32_t m_values[ 8 ]{ };  // x, y, raw x, raw y: whole part, fraction
	};
	static_assert( sizeof( raw_motion_t ) == packet_size + 36 );

	// the ordinary event the same report also makes for the window under the pointer.
	struct motion_notify_t {
		std::uint8_t  m_type{ motion_notify_type };
		std::uint8_t  m_detail{ };
		std::uint16_t m_sequence{ };
		std::uint32_t m_time{ };
		std::uint32_t m_root{ };
		std::uint32_t m_window{ };
		std::uint32_t m_child{ };
		std::int16_t  m_root_x{ };
		std::int16_t  m_root_y{ };
		std::int16_t  m_x{ };
		std::int16_t  m_y{ };
		std::uint16_t m_state{ };
		std::uint8_t  m_same_screen{ 1 };
		std::uint8_t  m_pad{ };
	};
	static_assert( sizeof( motion_notify_t ) == packet_size );

	constexpr std::size_t report_size{ sizeof( raw_motion_t ) + sizeof( motion_notify_t ) };

	// ---- the mouse: so many reports a second for some seconds, the same ones for every connection ----

	class Mouse {
	public:
		// a new stretch of reports, once the last one's have all been read.
		void start( std::int64_t now, int rate, int seconds ) {
			m_delivered = 0;
			m_begin_ns  = now;
			m_rate      = rate;
			m_count     = static_cast< std::int64_t >( rate ) * seconds;
			m_stretch.fetch_add( 1, std::memory_order_release );
		}

		std::uint32_t stretch( ) const {
			return m_stretch.load( std::memory_order_acquire );
		}

		std::int64_t count( ) const {
			return m_count;
		}

		// count raw reports actually written, once per batch on the connection that asked for them.
		void record_delivery( std::int64_t reports ) {
			m_delivered.fetch_add( reports, std::memory_order_relaxed );
		}

		std::int64_t waiting( ) const {
			return m_count - m_delivered.load( std::memory_order_relaxed );
		}

		// how many of the stretch's reports the mouse has made by now.
		std::int64_t made( std::int64_t now ) const {
			const std::int64_t made = ( now - m_begin_ns ) * m_rate / second_ns;
			return made < m_count ? made : m_count.load( );
		}

		std::int64_t made_at( std::int64_t report ) const {
			return m_rate ? m_begin_ns + report * second_ns / m_rate : m_begin_ns.load( );
		}

		// a hand going right for 80 reports and left for 80, by a little less, and up and down on the way.
		static int x_of( std::int64_t report ) {
			const bool right = ( report / 80 ) % 2 == 0;
			return right ? 2 : -1;
		}

		static int y_of( std::int64_t report ) {
			return report % 4 < 3 ? 1 : -1;
		}

	private:
		std::atomic< std::int64_t >  m_begin_ns{ };
		std::atomic< std::int64_t >  m_rate{ };
		std::atomic< std::int64_t >  m_count{ };
		std::atomic< std::int64_t >  m_delivered{ };
		std::atomic< std::uint32_t > m_stretch{ };
	};

	Mouse g_mouse;

	// the X window of the game's, which gets the ordinary events, and the connection it is on.
	std::atomic< std::uint32_t > g_window{ };
	std::atomic_int              g_window_file{ -1 };

	// ---- one of the game's X connections ----

	class Connection {
	public:
		std::atomic_int m_file{ -1 };

		void open( int file ) {
			m_setup    = false;
			m_skip     = 0;
			m_have     = 0;
			m_sequence = 0;
			m_hears    = false;
			m_file     = file;
		}

		// it asked for the mouse's raw motion.
		bool hears( ) const {
			return m_hears;
		}

		// the bytes the server sent: a report may only go between two packets.
		void follow_server( const std::uint8_t* bytes, std::size_t count );

		// what the client asks for: whether it wants raw motion.
		void follow_client( const std::uint8_t* bytes, std::size_t count );

		// how long until a report is due here; 0 when one is, and -1 when none is on its way.
		std::int64_t next_due_ns( std::int64_t now );

		// puts as many due reports as fit in the room behind what the server sent.
		std::size_t add_reports( std::uint8_t* to, std::size_t room );

	private:
		bool gets_reports( ) const {
			return m_hears || m_file == g_window_file;
		}

		// the next report of the mouse's stretch.
		void follow_mouse( ) {
			if( m_stretch == g_mouse.stretch( ) )
				return;

			m_stretch = g_mouse.stretch( );
			m_next    = 0;
		}

		void        read_header( );
		std::size_t write_report( std::uint8_t* to ) const;

		bool          m_setup{ };  // the server's answer to the connection came
		std::size_t   m_skip{ };   // bytes of the packet still to come after its header
		std::size_t   m_have{ };   // bytes of the header read so far
		std::uint8_t  m_header[ packet_size ]{ };
		std::uint16_t m_sequence{ };  // the last packet's

		std::atomic_bool m_hears{ };
		std::uint8_t     m_extension{ };  // XInput's number on this connection
		std::uint32_t    m_root{ };

		std::uint32_t m_stretch{ };
		std::int64_t  m_next{ };
	};

	void Connection::read_header( ) {
		if( !m_setup ) {
			m_setup = true;
			m_skip  = read< std::uint16_t >( m_header + 6 ) * 4u;

			return;
		}

		const std::uint8_t type = m_header[ 0 ] & 0x7f;

		if( type == reply_type || type == generic_event_type )
			m_skip = read< std::uint32_t >( m_header + 4 ) * 4u;

		if( type != keymap_type )
			m_sequence = read< std::uint16_t >( m_header + 2 );
	}

	void Connection::follow_server( const std::uint8_t* bytes, std::size_t count ) {
		while( count > 0 ) {
			const std::size_t whole = m_setup ? packet_size : setup_size;
			const std::size_t want  = m_skip ? m_skip : whole - m_have;
			const std::size_t part  = count < want ? count : want;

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

	// XISelectEvents with one mask for the master pointers, wherever it is among the requests: they are 4 bytes apart.
	void Connection::follow_client( const std::uint8_t* bytes, std::size_t count ) {
		constexpr std::size_t request_size{ 20 };  // with a mask of 4 bytes

		for( std::size_t at = 0; at + request_size <= count; at += 4 ) {
			const std::uint8_t* const request   = bytes + at;
			const std::uint16_t       mask_size = read< std::uint16_t >( request + 14 );

			const bool selects = request[ 0 ] >= first_extension && request[ 1 ] == select_events_request &&
			                     read< std::uint16_t >( request + 2 ) == 4 + mask_size && mask_size > 0;
			const bool one_mask = read< std::uint16_t >( request + 8 ) == 1 &&
			                      read< std::uint16_t >( request + 12 ) == all_master_devices;
			if( !selects || !one_mask )
				continue;

			m_extension = request[ 0 ];
			m_root      = read< std::uint32_t >( request + 4 );
			m_hears     = ( read< std::uint32_t >( request + 16 ) & 1u << raw_motion_type ) != 0;
		}
	}

	std::int64_t Connection::next_due_ns( std::int64_t now ) {
		follow_mouse( );
		if( !gets_reports( ) || m_next >= g_mouse.count( ) )
			return -1;

		const std::int64_t due = g_mouse.made_at( m_next + 1 ) - now;
		return due > 0 ? due : 0;
	}

	std::size_t Connection::write_report( std::uint8_t* to ) const {
		const auto  time = static_cast< std::uint32_t >( g_mouse.made_at( m_next + 1 ) / 1'000'000 );
		std::size_t size = 0;

		if( m_hears ) {
			raw_motion_t raw;
			raw.m_extension   = m_extension;
			raw.m_sequence    = m_sequence;
			raw.m_time        = time;
			raw.m_values[ 0 ] = raw.m_values[ 4 ] = static_cast< std::uint32_t >( Mouse::x_of( m_next ) );
			raw.m_values[ 2 ] = raw.m_values[ 6 ] = static_cast< std::uint32_t >( Mouse::y_of( m_next ) );
			std::memcpy( to, &raw, sizeof( raw ) );
			size = sizeof( raw );
		}

		if( m_file == g_window_file ) {
			motion_notify_t motion;
			motion.m_sequence = m_sequence;
			motion.m_time     = time;
			motion.m_root     = m_root;
			motion.m_window   = g_window;
			std::memcpy( to + size, &motion, sizeof( motion ) );
			size += sizeof( motion );
		}

		return size;
	}

	std::size_t Connection::add_reports( std::uint8_t* to, std::size_t room ) {
		const bool between_packets = m_setup && m_skip == 0 && m_have == 0;
		if( !between_packets || !gets_reports( ) )
			return 0;

		follow_mouse( );
		const std::int64_t made  = g_mouse.made( clock_ns( CLOCK_MONOTONIC ) );
		std::size_t        size  = 0;
		const std::int64_t first = m_next;
		for( ; m_next < made && room - size >= report_size; ++m_next )
			size += write_report( to + size );

		if( m_hears && first != m_next )
			g_mouse.record_delivery( m_next - first );

		return size;
	}

	Connection g_connections[ 32 ];

	Connection* find_connection( int file ) {
		for( Connection& connection : g_connections ) {
			if( file >= 0 && connection.m_file == file )
				return &connection;
		}

		return nullptr;
	}

	// the client's mouse thread listens: a connection other than SDL's hears raw motion.
	bool thread_listens( ) {
		for( const Connection& connection : g_connections ) {
			if( connection.m_file >= 0 && connection.m_file != g_window_file && connection.hears( ) )
				return true;
		}

		return false;
	}

	// ---- what one rate cost, and the order the rates come in ----

	// SDL2's SDL_MouseMotionEvent (SDL_events.h). the launcher's pump reads one more event
	// than it handles (docs/re/raw_mouse.md). keep that motion separate from the game's reads.
	constexpr std::uint32_t mouse_motion{ 0x400 };
	constexpr int           pump_limit{ 100 };

	struct motion_t {
		int m_reports{ };
		int m_x{ };
		int m_y{ };

		void add( const std::uint8_t* event ) {
			++m_reports;
			m_x += read< std::int32_t >( event + 28 );
			m_y += read< std::int32_t >( event + 32 );
		}
	};

	struct cost_t {
		std::int64_t m_main_ns{ };      // all of the main thread's time
		std::int64_t m_pump_ns{ };      // the launcher's event pump: X, SDL and the sums
		std::int64_t m_poll_ns{ };      // the input system's read of the launcher's events
		std::int64_t m_hand_out_ns{ };  // the engine handing them to the game
		std::int64_t m_thread_ns{ };    // the client's mouse thread
		std::int64_t m_read_x{ };       // the counts the game read
		std::int64_t m_read_y{ };
		std::int64_t m_waiting{ };  // at the end of the timed part, before the last reads
		std::int64_t m_before_settle_x{ };
		std::int64_t m_before_settle_y{ };
		motion_t     m_polled;
		motion_t     m_over_limit;
	};

	// the first is no measurement: the thread takes the mouse from SDL at its first report.
	constexpr int rates[]{ 1000, 0, 1000, 4000, 8000 };
	constexpr int rate_count{ sizeof( rates ) / sizeof( rates[ 0 ] ) };

	// each time the row is switched, once through the rates.
	class Rounds {
	public:
		bool open( const char* path ) {
			m_out = std::fopen( path, "w" );
			return m_out != nullptr;
		}

		// once per event pump of the game's.
		void step( const p2sr::sdk::CSDLMgr& launcher );

		// count every event toward the pump limit, but only motion toward the two sums.
		void polled( const std::uint8_t* event ) {
			++m_events;
			if( read< std::uint32_t >( event ) != mouse_motion )
				return;

			m_cost.m_polled.add( event );
			if( m_events == pump_limit + 1 )
				m_cost.m_over_limit.add( event );
		}

		// the round's cost so far, while the mouse moves; null outside of that.
		cost_t* cost( ) {
			return m_moving ? &m_cost : nullptr;
		}

		// the game's reads count until the next rate, as the last reports are read a moment after they were made.
		void read_counts( int x, int y ) {
			m_cost.m_read_x += x;
			m_cost.m_read_y += y;
		}

		std::atomic< std::int64_t > m_thread_cpu_ns{ };

	private:
		void start_rate( std::int64_t now );
		void stop_rate( std::int64_t now );
		void write_cost( const p2sr::sdk::CSDLMgr& launcher ) const;

		std::FILE*   m_out{ };
		bool         m_thread{ };            // the row, as this round has it
		int          m_place{ rate_count };  // in the round; rate_count: over
		bool         m_moving{ };
		bool         m_moved{ };  // a rate is over and not written yet
		std::int64_t m_next_ns{ };
		std::int64_t m_begin_ns{ };
		int          m_events{ };
		cost_t       m_cost;
	};

	Rounds            g_rounds;
	thread_local bool g_in_pump{ };

	constexpr int          rate_seconds{ 4 };
	constexpr std::int64_t settle_ns{ second_ns / 2 };

	void Rounds::start_rate( std::int64_t now ) {
		m_cost             = { };
		m_cost.m_main_ns   = -clock_ns( CLOCK_THREAD_CPUTIME_ID );
		m_cost.m_thread_ns = -m_thread_cpu_ns;
		m_begin_ns         = now;
		m_next_ns          = now + rate_seconds * second_ns;
		m_moving           = true;
		g_mouse.start( now, rates[ m_place ], rate_seconds );
	}

	void Rounds::stop_rate( std::int64_t now ) {
		m_cost.m_main_ns += clock_ns( CLOCK_THREAD_CPUTIME_ID );
		m_cost.m_thread_ns += m_thread_cpu_ns;

		// the clock stops here. the next half second still counts toward the movement.
		m_cost.m_waiting         = g_mouse.waiting( );
		m_cost.m_before_settle_x = m_cost.m_read_x;
		m_cost.m_before_settle_y = m_cost.m_read_y;

		m_begin_ns = now - m_begin_ns;
		m_next_ns  = now + settle_ns;
		m_moving   = false;
		m_moved    = true;
	}

	void Rounds::write_cost( const p2sr::sdk::CSDLMgr& launcher ) const {
		std::int64_t sent_x{ };
		std::int64_t sent_y{ };

		for( std::int64_t report = 0; report < g_mouse.count( ); ++report ) {
			sent_x += Mouse::x_of( report );
			sent_y += Mouse::y_of( report );
		}

		const double seconds = static_cast< double >( m_begin_ns ) / second_ns;
		const double scale   = 1e-6 / seconds;
		std::fprintf( m_out,
		              "thread=%d rate=%d main_ms=%.3f pump_ms=%.3f poll_ms=%.3f hand_out_ms=%.3f thread_ms=%.3f "
		              "sent=%lld,%lld read=%lld,%lld ",
		              m_thread, rates[ m_place ], m_cost.m_main_ns * scale, m_cost.m_pump_ns * scale,
		              m_cost.m_poll_ns * scale, m_cost.m_hand_out_ns * scale, m_cost.m_thread_ns * scale,
		              static_cast< long long >( sent_x ), static_cast< long long >( sent_y ),
		              static_cast< long long >( m_cost.m_read_x ), static_cast< long long >( m_cost.m_read_y ) );

		// write the observations separately from the pass or fail comparison.
		std::fprintf( m_out,
		              "waiting=%lld,%lld late=%lld,%lld pending=%d,%d polled=%d,%d,%d over_limit=%d,%d,%d\n",
		              static_cast< long long >( m_cost.m_waiting ), static_cast< long long >( g_mouse.waiting( ) ),
		              static_cast< long long >( m_cost.m_read_x - m_cost.m_before_settle_x ),
		              static_cast< long long >( m_cost.m_read_y - m_cost.m_before_settle_y ),
		              launcher.m_nMouseX, launcher.m_nMouseY,
		              m_cost.m_polled.m_reports, m_cost.m_polled.m_x, m_cost.m_polled.m_y,
		              m_cost.m_over_limit.m_reports, m_cost.m_over_limit.m_x, m_cost.m_over_limit.m_y );
		std::fflush( m_out );
	}

	void Rounds::step( const p2sr::sdk::CSDLMgr& launcher ) {
		m_events = 0;

		const std::int64_t now = clock_ns( CLOCK_MONOTONIC );
		if( now < m_next_ns )
			return;

		if( m_moving ) {
			stop_rate( now );
			return;
		}

		if( m_moved ) {
			// the row was switched meanwhile: that rate had some of both.
			if( m_place > 0 && thread_listens( ) == m_thread )
				write_cost( launcher );

			m_moved = false;
			++m_place;
		}

		// the row was switched: a round begins once the thread has settled.
		if( thread_listens( ) != m_thread ) {
			m_thread  = !m_thread;
			m_place   = 0;
			m_next_ns = now + settle_ns;

			return;
		}

		if( m_place < rate_count )
			start_rate( now );
	}

	// ---- the game's three steps of its input, timed ----

	using step_fn_t        = void ( * )( void* self );
	using mouse_delta_fn_t = void ( * )( void* self, int* x, int* y, bool ignore_next );

	step_fn_t        g_pump;
	step_fn_t        g_poll;
	step_fn_t        g_hand_out;
	mouse_delta_fn_t g_mouse_delta;

	// runs one of the steps and adds its time.
	void time_step( step_fn_t step, void* self, std::int64_t cost_t::* total ) {
		const std::int64_t begin = clock_ns( CLOCK_THREAD_CPUTIME_ID );
		step( self );

		if( cost_t* const cost = g_rounds.cost( ) )
			cost->*total += clock_ns( CLOCK_THREAD_CPUTIME_ID ) - begin;
	}

	void timed_pump( void* self ) {
		const auto* launcher = static_cast< const p2sr::sdk::CSDLMgr* >( self );
		g_rounds.step( *launcher );

		g_in_pump = true;
		time_step( g_pump, self, &cost_t::m_pump_ns );
		g_in_pump = false;
	}

	void timed_poll( void* self ) {
		time_step( g_poll, self, &cost_t::m_poll_ns );
	}

	void timed_hand_out( void* self ) {
		time_step( g_hand_out, self, &cost_t::m_hand_out_ns );
	}

	void counted_mouse_delta( void* self, int* x, int* y, bool ignore_next ) {
		g_mouse_delta( self, x, y, ignore_next );
		g_rounds.read_counts( *x, *y );
	}

	// swaps one of an object's virtual functions for ours.
	template < typename function_t >
	void replace( void* object, int slot, function_t& original, function_t ours ) {
		void** const         entry = *static_cast< void*** >( object ) + slot;
		const auto           size  = static_cast< std::uintptr_t >( sysconf( _SC_PAGESIZE ) );
		const std::uintptr_t page  = reinterpret_cast< std::uintptr_t >( entry ) & ~( size - 1 );
		mprotect( reinterpret_cast< void* >( page ), size, PROT_READ | PROT_WRITE );

		original = reinterpret_cast< function_t >( *entry );
		*entry   = reinterpret_cast< void* >( ours );
	}

	// the engine's input step (engine.so 1825b391…, 0x5764d0): it calls the launcher's pump, the input system's poll
	// and the hand-out, each on an object it loads from a global. -1 stands for any byte.
	constexpr int         input_step[]{ 0x83, 0xEC, 0x28, 0xA1, -1, -1, -1, -1, 0x8B, 0x10, 0x50, 0xFF, 0x52, 0x48,
	                                    0xA1, -1, -1, -1, -1, 0x8B, 0x10, 0x89, 0x04, 0x24, 0xFF, 0x52, 0x30 };
	constexpr std::size_t launcher_operand{ 4 };
	constexpr std::size_t input_system_operand{ 15 };
	constexpr std::size_t game_operand{ 64 };

	bool matches_input_step( const std::uint8_t* code ) {
		for( const int byte : input_step ) {
			if( byte >= 0 && *code != byte )
				return false;

			++code;
		}

		return true;
	}

	// dl_iterate_phdr's callback: looks through the engine's code.
	int search_engine( dl_phdr_info* module, std::size_t, void* found ) {
		const char* const slash = std::strrchr( module->dlpi_name, '/' );
		if( !slash || std::strcmp( slash + 1, "engine.so" ) != 0 )
			return 0;

		for( int index = 0; index < module->dlpi_phnum; ++index ) {
			const ElfW( Phdr )& segment = module->dlpi_phdr[ index ];
			if( segment.p_type != PT_LOAD || !( segment.p_flags & PF_X ) )
				continue;

			const auto* const code = reinterpret_cast< const std::uint8_t* >( module->dlpi_addr + segment.p_vaddr );

			for( std::size_t at = 0; at + game_operand + 4 <= segment.p_memsz; at += 4 ) {
				if( !matches_input_step( code + at ) )
					continue;

				*static_cast< const std::uint8_t** >( found ) = code + at;
				return 1;
			}
		}

		return 1;
	}

	void* object_at( const std::uint8_t* operand ) {
		return *read< void** >( operand );
	}

	bool time_the_input( ) {
		const std::uint8_t* code{ };
		dl_iterate_phdr( &search_engine, &code );
		if( !code )
			return false;

		void* const launcher = object_at( code + launcher_operand );
		replace( launcher, 18, g_pump, &timed_pump );
		replace( launcher, 21, g_mouse_delta, &counted_mouse_delta );
		replace( object_at( code + input_system_operand ), 12, g_poll, &timed_poll );
		replace( object_at( code + game_operand ), 17, g_hand_out, &timed_hand_out );

		return true;
	}

	// SDL2's public layout (SDL_syswm.h), on X11.
	struct sdl_window_info_t {
		std::uint8_t  m_version[ 3 ]{ 2, 0, 0 };
		int           m_system{ };
		void*         m_display{ };
		unsigned long m_window{ };
		std::uint8_t  m_rest[ 64 ]{ };
	};

	bool find_window( ) {
		const auto focus     = sdl< void* (*)( ) >( "SDL_GetKeyboardFocus" );
		const auto info_of   = sdl< int ( * )( void*, sdl_window_info_t* ) >( "SDL_GetWindowWMInfo" );
		void*      xlib      = dlopen( "libX11.so.6", RTLD_LAZY | RTLD_NOLOAD );
		const auto number_of = reinterpret_cast< int ( * )( void* ) >( dlsym( xlib, "XConnectionNumber" ) );

		sdl_window_info_t info;
		void* const       window = focus ? focus( ) : nullptr;
		if( !window || !number_of || !info_of || !info_of( window, &info ) || !info.m_display )
			return false;

		g_window      = static_cast< std::uint32_t >( info.m_window );
		g_window_file = number_of( info.m_display );

		return find_connection( g_window_file ) != nullptr;
	}

	// a server's local socket, whose name starts with a zero byte when it isn't a file's.
	bool names_x_server( const sockaddr* address ) {
		constexpr char    folder[]{ "/tmp/.X11-unix/X" };
		const std::size_t length = sizeof( folder ) - 1;
		if( address->sa_family != AF_UNIX )
			return false;

		const char* const path = reinterpret_cast< const sockaddr_un* >( address )->sun_path;
		return std::strncmp( path, folder, length ) == 0 || std::memcmp( path + 1, folder, length ) == 0;
	}

	// poll on a connection reports are due on: ready when one is, and awake in time for the next.
	int poll_with_mouse( Connection& connection, pollfd* files, nfds_t count, int timeout_ms ) {
		constexpr std::int64_t look_again_ns{ second_ns / 100 };
		const std::int64_t     begin = clock_ns( CLOCK_MONOTONIC );

		for( ;; ) {
			const std::int64_t now  = clock_ns( CLOCK_MONOTONIC );
			const std::int64_t due  = connection.next_due_ns( now );
			const std::int64_t left = begin + timeout_ms * 1'000'000ll - now;
			std::int64_t       wait = due < 0 || due > look_again_ns ? look_again_ns : due;

			if( timeout_ms >= 0 && left < wait )
				wait = left > 0 ? left : 0;

			const timespec time{ static_cast< time_t >( wait / second_ns ), static_cast< long >( wait % second_ns ) };
			const int      ready = ppoll( files, count, &time, nullptr );

			if( due == 0 ) {
				files->revents |= POLLIN;
				return ready > 0 ? ready : 1;
			}

			const bool timed_out = timeout_ms >= 0 && left <= 0;
			if( ready != 0 || timed_out )
				return ready;
		}
	}
}

// what the game calls in place of the C library's and SDL's.
extern "C" __attribute__( ( visibility( "default" ) ) ) int connect( int file, const sockaddr* address, socklen_t size ) {
	static const auto original = next< int ( * )( int, const sockaddr*, socklen_t ) >( "connect" );
	const int         result   = original( file, address, size );
	if( result != 0 || !names_x_server( address ) )
		return result;

	for( Connection& connection : g_connections ) {
		if( connection.m_file < 0 ) {
			connection.open( file );
			break;
		}
	}

	return result;
}

extern "C" __attribute__( ( visibility( "default" ) ) ) int close( int file ) {
	static const auto original = next< int ( * )( int ) >( "close" );

	if( Connection* const connection = find_connection( file ) )
		connection->m_file = -1;

	return original( file );
}

extern "C" __attribute__( ( visibility( "default" ) ) ) ssize_t writev( int file, const iovec* parts, int count ) {
	static const auto original = next< ssize_t ( * )( int, const iovec*, int ) >( "writev" );

	if( Connection* const connection = find_connection( file ) ) {
		for( int index = 0; index < count; ++index )
			connection->follow_client( static_cast< const std::uint8_t* >( parts[ index ].iov_base ),
			                           parts[ index ].iov_len );
	}

	return original( file, parts, count );
}

extern "C" __attribute__( ( visibility( "default" ) ) ) ssize_t recv( int file, void* to, std::size_t size, int flags ) {
	static const auto original   = next< ssize_t ( * )( int, void*, std::size_t, int ) >( "recv" );
	const ssize_t     count      = original( file, to, size, flags );
	Connection* const connection = find_connection( file );

	if( connection && count > 0 && !( flags & MSG_PEEK ) )
		connection->follow_server( static_cast< const std::uint8_t* >( to ), static_cast< std::size_t >( count ) );

	return count;
}

extern "C" __attribute__( ( visibility( "default" ) ) ) ssize_t recvmsg( int file, msghdr* message, int flags ) {
	static const auto original   = next< ssize_t ( * )( int, msghdr*, int ) >( "recvmsg" );
	const ssize_t     count      = original( file, message, flags );
	Connection* const connection = find_connection( file );
	if( !connection || message->msg_iovlen != 1 || count == 0 )
		return count;

	auto* const       to   = static_cast< std::uint8_t* >( message->msg_iov[ 0 ].iov_base );
	const std::size_t came = count > 0 ? static_cast< std::size_t >( count ) : 0;
	connection->follow_server( to, came );

	const std::size_t added = connection->add_reports( to + came, message->msg_iov[ 0 ].iov_len - came );
	if( added == 0 )
		return count;

	// a call that got nothing leaves these as they were passed in, and xcb reads them after any bytes.
	if( count < 0 ) {
		message->msg_controllen = 0;
		message->msg_flags      = 0;
	}

	return static_cast< ssize_t >( came + added );
}

extern "C" __attribute__( ( visibility( "default" ) ) ) int poll( pollfd* files, nfds_t count, int timeout ) {
	static const auto original   = next< int ( * )( pollfd*, nfds_t, int ) >( "poll" );
	Connection* const connection = count > 0 && ( files->events & POLLIN ) ? find_connection( files->fd ) : nullptr;
	if( !connection )
		return original( files, count, timeout );

	if( connection->m_file != g_window_file && connection->hears( ) )
		g_rounds.m_thread_cpu_ns = clock_ns( CLOCK_THREAD_CPUTIME_ID );

	return poll_with_mouse( *connection, files, count, timeout );
}

// observe only events that SDL hands out, without changing what the launcher gets.
extern "C" __attribute__( ( visibility( "default" ) ) ) int SDL_PollEvent( void* event ) {
	static const auto original = sdl< int ( * )( void* ) >( "SDL_PollEvent" );
	if( !original )
		return 0;

	const int result = original( event );
	if( g_in_pump && result > 0 && event )
		g_rounds.polled( static_cast< const std::uint8_t* >( event ) );

	return result;
}

// the game takes the mouse once it is in a level.
extern "C" __attribute__( ( visibility( "default" ) ) ) int SDL_SetRelativeMouseMode( int on ) {
	static const auto original = sdl< int ( * )( int ) >( "SDL_SetRelativeMouseMode" );
	const int         result   = original( on );
	const char* const path     = std::getenv( "P2SR_MOUSE_FEED" );
	if( !on || !path || g_pump || !find_window( ) )
		return result;

	if( !g_rounds.open( path ) || !time_the_input( ) )
		std::fputs( "mouse feed: this build's input step wasn't found\n", stderr );

	return result;
}
