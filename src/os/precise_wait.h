#pragma once

#include <chrono>

// a precise wait for the frame limiter (#1168), next to os.h like
// raw_input.h. the engine's own fps_max wait sleeps 1 ms at a time while more
// than 2.25 ms remain and spins the rest, so it keeps a core busy and spins
// the whole wait at caps near 1000. this one sleeps on a high-resolution
// waitable timer (Windows) or clock_nanosleep (Linux) until shortly before the
// deadline, then spins only the last stretch. how long that stretch is adapts
// to how late the timer woke up recently (spin_margin below), so the deadline
// is met as exactly as a spin and the core is free for the rest.
namespace p2sr::os {
	using wait_clock_t    = std::chrono::steady_clock;
	using wait_duration_t = std::chrono::nanoseconds;

	// the spin margin: how long before a deadline the sleep ends. it starts at
	// initial, rises at once to a late wake-up plus some headroom, and decays
	// slowly back toward minimum while the timer keeps waking on time.
	struct spin_margin_t {
		static constexpr wait_duration_t initial{ 500'000 };
		static constexpr wait_duration_t minimum{ 50'000 };
		static constexpr wait_duration_t maximum{ 2'000'000 };
		static constexpr wait_duration_t headroom{ 50'000 };

		wait_duration_t m_value{ initial };

		// a sleep meant to end at its target woke late by late (0 or more).
		void observe( wait_duration_t late ) noexcept {
			const wait_duration_t wanted = late + late / 4 + headroom;
			if( wanted > m_value )
				m_value = wanted;
			else
				m_value -= ( m_value - wanted ) / 64;
			if( m_value < minimum )
				m_value = minimum;
			if( m_value > maximum )
				m_value = maximum;
		}
	};

	// one thread's waits. open( ) and until( ) on the same thread.
	class PreciseWait {
	public:
		~PreciseWait( );
		PreciseWait( )                               = default;
		PreciseWait( const PreciseWait& )            = delete;
		PreciseWait& operator=( const PreciseWait& ) = delete;

		// makes the timer. false when the OS has no high-resolution timer;
		// until( ) then spins the whole wait, as the engine does.
		bool open( );
		void close( );

		bool opened( ) const noexcept {
			return m_timer != nullptr;
		}

		// returns at deadline or just after it; at once when it has passed.
		void until( wait_clock_t::time_point deadline ) noexcept;

		wait_duration_t margin( ) const noexcept {
			return m_margin.m_value;
		}

	private:
		void*         m_timer{ };  // the timer's handle (Windows) or a non-null marker (Linux)
		spin_margin_t m_margin;
	};

	// one spin step: a pause instruction, so the spin leaves the core's other
	// hardware thread its share.
	void spin_pause( ) noexcept;

	// the calling thread's priority, raised one step above normal for the game
	// thread and the presenting thread while Low latency is on. raise returns
	// what restore needs to put it back; false when the OS refused.
	struct thread_priority_t {
		int  m_previous{ };
		bool m_raised{ };
	};

	thread_priority_t raise_thread_priority( ) noexcept;
	void              restore_thread_priority( const thread_priority_t& priority ) noexcept;
}
