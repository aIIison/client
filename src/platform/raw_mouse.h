#pragma once

#include "inputsystem/input_system.h"
#include "portal2_context.h"
#include "raw_input.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {
	class RenderHook;

	namespace sdk {
		class ICvar;
		class IVEngineClient;
		struct CSDLMgr;
	}

	namespace sdk {
		struct ConVar;
	}

	// Linux: where the engine keeps its pointer to the launcher, which the first instruction of its GetMouseDelta loads
	// (docs/re/raw_mouse.md). null when that isn't one of the engine's variables.
	sdk::CSDLMgr** launcher_place( Address get_mouse_delta, const Module& engine ) noexcept;

	// Windows: whether the game holds the mouse for mouse look: captured, the cursor hidden (a level
	// with no menu, console or client screen open) and m_rawinput 1. only then may the thread
	// take Windows' legacy mouse messages away.
	inline bool raw_mouse_game_capture( bool captured, bool cursor_hidden, int raw_input ) noexcept {
		return captured && cursor_hidden && raw_input != 0;
	}

	// the thread's sums, handed to the game on the stock schedule: latched at each of the input
	// system's reads (PollInputState), whose message pump would have added the same reports, so
	// they land in the same read and frame. game thread only.
	class RawMouseLatch {
	public:
		void latch( os::RawMouseDeltas& pending ) noexcept {
			std::int32_t x{ };
			std::int32_t y{ };
			pending.take( x, y );
			m_x = add( m_x, x );
			m_y = add( m_y, y );
		}

		// the game's own sums plus ready, as the getter returns them; ready is zero after.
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

	// the viewsnaps' count divider (docs/viewsnaps-plan.md, "Where the divider lives"): one game
	// count for every n raw ones, as a mouse set to a lower DPI gives. it counts the bins of n
	// that the hand moved across since set( ). game thread only.
	class CountDivider {
	public:
		// x and y raw counts per game count from now on, starting afresh: the hand is in the
		// middle of a bin now. 0 counts as 1.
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

		// how far the hand is from the middle of its bin, in raw counts: within half a bin
		// either way.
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

			// at n == 1 the read passes untouched (wrapped sums too). at n >= 2 the result is
			// at most half an int past the read plus one: it fits.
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

	// what one of the game's reads gets: its own sums (x and y) with the thread's, through the
	// divider. a dropped read, which the game throws away as when it takes the mouse after a
	// load, empties the sums, but the hand stays where in its bin it was. game thread only.
	inline void hand_out_mouse_read( RawMouseLatch& latch, CountDivider& divider, int& x, int& y,
	                                 bool dropped ) noexcept {
		latch.read( x, y );

		if( !dropped )
			divider.apply( x, y );
	}

	// a level starts with the view it gives, whatever the hand did under the loading screen: from the map's load on
	// every poll's sums are dropped, until the level's first picture shows. the level runs for up to 0.3 s before that.
	// game thread only.
	class LoadMoves {
	public:
		void map_loaded( ) noexcept {
			m_loads = true;
		}

		// also a start that came back without a load (an instant restart).
		void level_started( ) noexcept {
			m_loads   = false;
			m_started = true;
		}

		// asked once at each poll: its sums are dropped. shown: a picture has shown since the start. the sums of the poll
		// that finds one are from before it.
		bool drops_poll( bool shown ) noexcept {
			const bool drops = m_loads || m_started;
			m_started        = m_started && !shown;

			return drops;
		}

	private:
		bool m_loads{ };
		bool m_started{ };
	};

	// the game's reads of the mouse (docs/re/raw_mouse.md): raw_mouse_thread, which takes a 4000 to
	// 8000 Hz mouse's reports off the game thread and hands it the same counts in the same frames,
	// and the count divider.
	class RawMouse {
	public:
		RawMouse( ) = default;
		~RawMouse( );
		RawMouse( const RawMouse& )            = delete;
		RawMouse& operator=( const RawMouse& ) = delete;

		// Linux, before install: hooks the engine client's mouse read, which is all the count
		// divider needs; false, changing nothing, on Windows, whose client doesn't read the
		// mouse there, and when launcher_place finds nothing in it.
		bool install_mouse_delta( const portal2_modules_t& modules, sdk::IVEngineClient* engine_client );

		// what the thread needs: the input system's read, and the place its counts go to; false,
		// changing nothing, when one of them isn't there.
		bool install( const portal2_modules_t& modules, sdk::ICvar* cvar );
		void remove( );

		// starts or stops the thread. game thread.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_PollInputState.installed( );
		}

		// the game's read of the mouse goes through the count divider, and the reads it drops
		// are told apart.
		bool divider_installed( ) const noexcept {
			return ( m_GetRawMouseAccumulators.installed( ) && m_taken_return && m_cleared_return ) ||
			       m_GetMouseDelta.installed( );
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

		// the count divider on every read of the mouse, with or without the thread (1 1 = off).
		// it acts only while divider_installed( ) and, on Windows, with m_rawinput 1. game
		// thread.
		void set_count_divider( std::uint32_t x, std::uint32_t y ) noexcept {
			m_divider.set( x, y );
			m_divider_read = m_reads;
		}

		// reads( ) when the divider was last set: the next read is its first.
		std::uint64_t divider_read( ) const noexcept {
			return m_divider_read;
		}

		// the map loaded, no frame of it yet: the next read is its first, and may come before a poll.
		void map_loaded( ) noexcept {
			m_map_read = m_reads;
			m_load_moves.map_loaded( );
			drop_moves( );
		}

		// render counts the pictures, up to the level's first.
		void level_started( const RenderHook& render ) noexcept;

		// reads( ) when the last map loaded.
		std::uint64_t map_read( ) const noexcept {
			return m_map_read;
		}

		const CountDivider& count_divider( ) const noexcept {
			return m_divider;
		}

	private:
		// the input system's read of the devices; its raw mouse sums, for the client (Windows); and the engine client's
		// read of the mouse, for the client (Linux).
		static void PollInputState( sdk::IInputSystem* input );
		static void GetRawMouseAccumulators( const void* caller, sdk::IInputSystem* input, int* x, int* y );
		static void GetMouseDelta( sdk::IVEngineClient* engine_client, int* x, int* y, bool ignore_next );

		static inline Hook< void( sdk::IInputSystem* input ) >                                             m_PollInputState;
		static inline Hook< void( sdk::IInputSystem* input, int* x, int* y ) >                             m_GetRawMouseAccumulators;
		static inline Hook< void( sdk::IVEngineClient* engine_client, int* x, int* y, bool ignore_next ) > m_GetMouseDelta;

		bool install_poll( const portal2_modules_t& modules, sdk::IInputSystem* input );
		bool install_accumulators( const portal2_modules_t& modules, sdk::ICvar* cvar, sdk::IInputSystem* input );

		void  start( void* window );
		void  stop( );
		void  latch( ) noexcept;
		void  drop_moves( ) noexcept;
		void  after_poll( );
		void* game_window( bool& holds_mouse ) noexcept;

		static RawMouse* m_instance;

		sdk::CInputSystem* m_input{ };           // Windows
		sdk::CSDLMgr*      m_launcher{ };        // Linux
		sdk::CSDLMgr**     m_launcher_place{ };  // where the engine keeps it
		sdk::ICvar*        m_cvar{ };
		const sdk::ConVar* m_raw_input{ };  // null until the client registers it
		std::uint32_t      m_lookup_polls{ };
		os::RawInputThread m_thread;
		os::RawMouseDeltas m_pending;  // the thread adds, PollInputState takes
		RawMouseLatch      m_latch;
		CountDivider       m_divider;
		LoadMoves          m_load_moves;
		const RenderHook*  m_render{ };          // null before the first level
		std::uint32_t      m_start_pictures{ };  // its pictures( ) as the level started
		bool               m_wanted{ };          // the row is on
		bool               m_running{ };         // the thread holds the mouse
		bool               m_start_failed{ };

		// where the client's two dropped reads return to (Windows).
		const void*   m_taken_return{ };
		const void*   m_cleared_return{ };
		std::uint64_t m_reads{ };
		std::uint64_t m_divider_read{ };
		std::uint64_t m_map_read{ };
		std::uint64_t m_reclaim_read{ };  // the read that last asked for a reclaim
	};
}
