#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"
#include "raw_input.h"

#include <atomic>
#include <cstdint>

namespace p2sr {
	namespace sdk {
		class ICvar;
		class IVEngineClient;
		struct InputSystemMouse;
	}

	struct con_var_t;

	// whether the game holds the mouse for mouse look, from the input
	// system's state: the mouse captured, the cursor hidden (a level with
	// no menu, console or client screen open) and m_rawinput 1. only then
	// may the thread take Windows' legacy mouse messages away.
	inline bool raw_mouse_game_capture( bool captured, bool cursor_hidden, int raw_input ) noexcept {
		return captured && cursor_hidden && raw_input != 0;
	}

	// the thread's sums, handed to the game on the stock schedule: each of
	// the input system's reads (PollInputState, which pumps the window
	// messages) moves what the thread summed so far to ready, as that pump
	// would have added the same reports' WM_INPUT; the game's getter adds
	// ready to its own sums and zeroes it. so the reports land in the same
	// read, and the same frame, as they would without the thread. game
	// thread only.
	class RawMouseLatch {
	public:
		void latch( os::RawMouseDeltas& pending ) noexcept {
			std::int32_t x{ };
			std::int32_t y{ };
			pending.take( x, y );
			m_x = add( m_x, x );
			m_y = add( m_y, y );
		}

		// the game's own sums plus ready, as the getter returns them; ready
		// is zero after.
		void read( int& x, int& y ) noexcept {
			x   = add( x, m_x );
			y   = add( y, m_y );
			m_x = 0;
			m_y = 0;
		}

		bool empty( ) const noexcept {
			return m_x == 0 && m_y == 0;
		}

	private:
		// the game's int sums wrap; so do these.
		static std::int32_t add( std::int32_t sum, std::int32_t delta ) noexcept {
			return static_cast< std::int32_t >( static_cast< std::uint32_t >( sum ) +
			                                    static_cast< std::uint32_t >( delta ) );
		}

		std::int32_t m_x{ };
		std::int32_t m_y{ };
	};

	// the viewsnaps' count divider (docs/viewsnaps-plan.md): the game gets
	// one count for every n raw ones, with its own n on each axis, as a
	// mouse set to a lower DPI (X and Y apart, as some mice allow) does. It
	// quantizes the hand's position as a coarser sensor would: its bins are
	// n raw counts wide, the hand at set( ) in the middle of one, and the
	// game counts since set( ) are the bins the hand moved across:
	// floor( ( total + n / 2 ) / n ), the total the net raw counts since
	// then. Each read hands out what its sum changes that by. So the same
	// hand movement gives the same counts however the reads split it, a hand
	// back where it started gives every count back, and k counts need the
	// hand k bins out, give or take half a bin. at 1 on both axes a read is
	// one compare and the sums pass untouched, wrap and all. game thread
	// only.
	class CountDivider {
	public:
		// x and y raw counts per game count from now on, starting afresh:
		// the hand is in the middle of a bin now. 0 counts as 1.
		void set( std::uint32_t x, std::uint32_t y ) noexcept {
			m_nx     = x ? x : 1;
			m_ny     = y ? y : 1;
			m_x      = { };
			m_y      = { };
			m_active = m_nx != 1 || m_ny != 1;
		}

		void apply( int& x, int& y ) noexcept {
			if( !m_active )
				return;

			x = m_x.add( x, m_nx );
			y = m_y.add( y, m_ny );
		}

		std::uint32_t divider_x( ) const noexcept {
			return m_nx;
		}

		std::uint32_t divider_y( ) const noexcept {
			return m_ny;
		}

		// how far the hand is from the middle of its bin, in raw counts:
		// within half a bin either way.
		std::int64_t carry_x( ) const noexcept {
			return m_x.carry( m_nx );
		}

		std::int64_t carry_y( ) const noexcept {
			return m_y.carry( m_ny );
		}

	private:
		struct axis_t {
			std::int64_t m_total{ };  // raw counts since set( ), net
			std::int64_t m_given{ };  // game counts handed out since, net: the bin the hand is in

			static std::int64_t bin( std::int64_t total, std::int64_t n ) noexcept {
				const std::int64_t shifted = total + n / 2;
				return shifted >= 0 ? shifted / n : -( ( -shifted + n - 1 ) / n );
			}

			// at n == 1 the read passes untouched (wrapped sums too). at n >= 2
			// the out is at most half an int past the read plus one: it fits.
			int add( int counts, std::uint32_t n ) noexcept {
				if( n == 1 )
					return counts;

				m_total += counts;
				const std::int64_t want = bin( m_total, n );
				const std::int64_t out  = want - m_given;
				m_given                 = want;

				return static_cast< int >( out );
			}

			std::int64_t carry( std::uint32_t n ) const noexcept {
				return n == 1 ? 0 : m_total - m_given * static_cast< std::int64_t >( n );
			}
		};

		std::uint32_t m_nx{ 1 };
		std::uint32_t m_ny{ 1 };
		axis_t        m_x;
		axis_t        m_y;
		bool          m_active{ };
	};

	// what one of the game's reads gets: its own sums (x and y) with the
	// thread's, through the divider. dropped: the game throws the read away,
	// as when it takes the mouse after a load. it empties the sums like any
	// other, but the view doesn't turn by it, so the divider doesn't see it:
	// the hand stays where in its bin it was. game thread only.
	inline void hand_out_mouse_read( RawMouseLatch& latch, CountDivider& divider, int& x, int& y,
	                                 bool dropped ) noexcept {
		latch.read( x, y );

		if( !dropped )
			divider.apply( x, y );
	}

	// raw_mouse_thread (#1162): a 4000 to 8000 Hz mouse costs the game a
	// third of its frame rate on Windows, because the input system reads
	// each report on the game thread (one WM_INPUT, one GetRawInputData) and
	// Windows adds WM_MOUSEMOVE on top. with the row on, the mouse's raw
	// input goes to a thread of the client's own (os::RawInputThread), which
	// reads it in batches; the input system's raw mouse getter (slot 50)
	// returns the game's own sums plus the thread's, latched at each of the
	// input system's reads (RawMouseLatch), so the game sees the same counts
	// in the same frames. while the game holds the mouse with m_rawinput 1
	// and its window has the focus, Windows makes no legacy mouse messages
	// and the thread posts the button and wheel ones itself; a menu, the
	// cursor, focus loss or m_rawinput 0 brings Windows' own back. Windows
	// only (docs/re/raw_mouse.md); Linux is #1165.
	// the count divider acts on the same read on Windows. on Linux the client
	// reads the mouse from the engine client (GetMouseDelta), whatever
	// m_rawinput is, so the divider hooks that (#1289).
	class RawMouse {
	public:
		RawMouse( ) = default;
		~RawMouse( );
		RawMouse( const RawMouse& )            = delete;
		RawMouse& operator=( const RawMouse& ) = delete;

		// hooks the input system's read and raw mouse getter once their code
		// matches the fields it reads; false, changing nothing, when this OS
		// has no signatures or the code differs.
		bool install( const portal2_modules_t& modules, sdk::ICvar* cvar );

		// hooks the engine client's mouse read, for the count divider alone;
		// false, changing nothing, when this OS's client doesn't read the mouse
		// there or the code differs.
		bool install_mouse_delta( const portal2_modules_t& modules, sdk::IVEngineClient* engine_client );
		void remove( );

		// starts or stops the thread. game thread.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_poll.installed( ) && m_accumulators.installed( );
		}

		// the game's read of the mouse goes through the count divider, and the
		// reads it drops are told apart.
		bool divider_installed( ) const noexcept {
			return ( installed( ) && m_taken_return && m_cleared_return ) || m_mouse_delta.installed( );
		}

		bool running( ) const noexcept {
			return m_running;
		}

		const os::RawInputThread& thread( ) const noexcept {
			return m_thread;
		}

		// the game's reads of the mouse since install, without those it drops.
		std::uint64_t reads( ) const noexcept {
			return m_reads;
		}

		// the count divider on every read of the mouse, with or without the
		// thread (CountDivider; 1 1 = off). it acts only while
		// divider_installed( ) and, on Windows, the game reads the mouse raw
		// (m_rawinput 1). game thread.
		void set_count_divider( std::uint32_t x, std::uint32_t y ) noexcept {
			m_divider.set( x, y );
			m_divider_read = m_reads;
		}

		// reads( ) when the divider was last set: the next read is its first.
		std::uint64_t divider_read( ) const noexcept {
			return m_divider_read;
		}

		// the map loaded, no frame of it yet: the next read is its first.
		void map_loaded( ) noexcept {
			m_map_read = m_reads;
		}

		// reads( ) when the last map loaded.
		std::uint64_t map_read( ) const noexcept {
			return m_map_read;
		}

		const CountDivider& count_divider( ) const noexcept {
			return m_divider;
		}

	private:
		using poll_fn_t         = void( P2SR_THISCALL* )( void* );
		using accumulators_fn_t = void( P2SR_THISCALL* )( void*, int*, int* );
		using mouse_delta_fn_t  = void( P2SR_THISCALL* )( void*, int*, int*, bool );

		static void P2SR_THISCALL_HOOK PollInputState( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK GetRawMouseAccumulators( void* self P2SR_EDX, int* x, int* y );
		static void P2SR_THISCALL_HOOK GetMouseDelta( void* self P2SR_EDX, int* x, int* y, bool ignore_next );

		void start( );
		void stop( );

		static RawMouse* m_instance;

		VmtHook                m_poll;
		VmtHook                m_accumulators;
		VmtHook                m_mouse_delta;
		sdk::InputSystemMouse* m_input{ };
		sdk::ICvar*            m_cvar{ };
		const con_var_t*       m_raw_input{ };  // null until the client registers it
		std::uint32_t          m_lookup_polls{ };
		os::RawInputThread     m_thread;
		os::RawMouseDeltas     m_pending;  // the thread adds, PollInputState takes
		RawMouseLatch          m_latch;
		CountDivider           m_divider;
		bool                   m_wanted{ };   // the row is on
		bool                   m_running{ };  // the thread holds the mouse
		bool                   m_start_failed{ };
		bool                   m_capture{ };  // what the thread was last told

		// where the client's two dropped reads return to (Windows).
		const void*   m_taken_return{ };
		const void*   m_cleared_return{ };
		std::uint64_t m_reads{ };
		std::uint64_t m_divider_read{ };
		std::uint64_t m_map_read{ };
		std::uint64_t m_reclaim_read{ };  // the read that last asked for a reclaim
	};

}
