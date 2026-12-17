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
			return static_cast< std::int32_t >( static_cast< std::uint32_t >( sum ) + static_cast< std::uint32_t >( delta ) );
		}

		std::int32_t m_x{ };
		std::int32_t m_y{ };
	};

	// the viewsnaps' count divider (docs/viewsnaps-plan.md): the game gets
	// one count for every n raw ones. each read adds the sums to a carry,
	// hands out carry / n (toward zero, so either direction needs n counts)
	// and keeps the rest. at n == 1 with nothing carried a read is one
	// compare and the sums pass untouched, wrap and all. game thread only.
	class CountDivider {
	public:
		// n raw counts per game count from now on, starting afresh: what was
		// carried is dropped, so a snap armed now needs exactly n counts.
		// 0 counts as 1.
		void set( std::uint32_t n ) noexcept {
			m_n      = n ? n : 1;
			m_x      = 0;
			m_y      = 0;
			m_active = m_n != 1;
		}

		// a standing scale (the auto count divider): n from now on, keeping
		// the raw counts carried so far, so none are lost or made up when the
		// scale is applied or changes. back at 1, the next read hands out the
		// rest.
		void rescale( std::uint32_t n ) noexcept {
			m_n      = n ? n : 1;
			m_active = m_n != 1 || m_x != 0 || m_y != 0;
		}

		void apply( int& x, int& y ) noexcept {
			if( !m_active )
				return;

			x        = divide( m_x, x );
			y        = divide( m_y, y );
			m_active = m_n != 1 || m_x != 0 || m_y != 0;
		}

		std::uint32_t divider( ) const noexcept {
			return m_n;
		}

		// the raw counts not handed out yet; less than n either way.
		std::int64_t carry_x( ) const noexcept {
			return m_x;
		}

		std::int64_t carry_y( ) const noexcept {
			return m_y;
		}

	private:
		int divide( std::int64_t& carry, int counts ) const noexcept {
			carry += counts;
			std::int64_t out = carry / m_n;
			// only a rescale to a small n with a big carry gets here; the rest
			// waits for the next read.
			if( out > INT32_MAX )
				out = INT32_MAX;
			else if( out < INT32_MIN )
				out = INT32_MIN;
			carry -= out * m_n;
			return static_cast< int >( out );
		}

		std::uint32_t m_n{ 1 };
		std::int64_t  m_x{ };
		std::int64_t  m_y{ };
		bool          m_active{ };
	};

	// the factor the auto count divider multiplies the player's sensitivity
	// to angle by (sensitivity and m_yaw together) when the standing scale
	// goes from one divider to another, so a physical count turns the view
	// as far as before.
	constexpr double count_divider_compensation( std::uint32_t from, std::uint32_t to ) noexcept {
		return static_cast< double >( to ? to : 1 ) / static_cast< double >( from ? from : 1 );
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
		void remove( );

		// starts or stops the thread. game thread.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_poll.installed( ) && m_accumulators.installed( );
		}

		bool running( ) const noexcept {
			return m_running;
		}

		const os::RawInputThread& thread( ) const noexcept {
			return m_thread;
		}

		// the game's reads of the raw mouse sums since install.
		std::uint64_t reads( ) const noexcept {
			return m_reads;
		}

		// the count divider on every read of the raw mouse sums, with or
		// without the thread (CountDivider; 1 = off). it acts only while the
		// game reads the mouse raw (m_rawinput 1) and installed( ). game
		// thread.
		void set_count_divider( std::uint32_t n ) noexcept {
			m_divider.set( n );
		}

		// the auto count divider's standing scale: keeps the carry.
		void set_standing_scale( std::uint32_t n ) noexcept {
			m_divider.rescale( n );
		}

		const CountDivider& count_divider( ) const noexcept {
			return m_divider;
		}

	private:
		using poll_fn_t         = void( P2SR_THISCALL* )( void* );
		using accumulators_fn_t = void( P2SR_THISCALL* )( void*, int*, int* );

		static void P2SR_THISCALL_HOOK PollInputState( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK GetRawMouseAccumulators( void* self P2SR_EDX, int* x, int* y );

		void start( );
		void stop( );

		static RawMouse* m_instance;

		VmtHook                m_poll;
		VmtHook                m_accumulators;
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
		std::uint64_t          m_reads{ };
		std::uint64_t          m_reclaim_read{ };  // the read that last asked for a reclaim
	};

}
