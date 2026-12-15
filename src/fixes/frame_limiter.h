#pragma once

#include "abi.h"
#include "hook.h"
#include "latency_pacer.h"
#include "portal2_context.h"
#include "precise_wait.h"
#include "present_timing.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the patched CEngine::Frame tail, reached through a register thunk
	// (frame_limiter.cpp): the host state is in esi and the caller's frame in ebp.
	void FrameCompleteDispatch( void* host_state, void* caller_frame );

	// carry only ordinary deadline overshoot. real work and hitches reset phase.
	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept;

	// when the next frame may start, in tier0's clock (Plat_FloatTime), from
	// this frame's start and its target interval: the frame limiter's due time
	// (one interval after this frame was due, which is its start less the
	// carried overshoot) when precise, and no earlier than pace_interval after
	// this frame's start when pacing (Low latency). 0 when nothing holds it:
	// the engine's own wait then decides, as in the stock game.
	double next_frame_due( double frame_start, float target, float carried, bool precise, double pace_interval ) noexcept;

	// the frame time the host simulates: the accumulated interval without the
	// overshoot the last frame carried into it, which is time an earlier frame
	// already simulated (#580). never below 0.
	float host_frame_time( float accumulated, float carried ) noexcept;

	// fps_max on a fixed schedule: each frame is due exactly one interval after
	// the last one was due, not one interval after it actually started, so the
	// real rate is fps_max instead of about 2% below it. a frame that starts
	// more than 10% of an interval late starts a new schedule (no catch-up
	// frames). the engine's accumulated interval is both what fps_max waits on
	// and the host's frame time, so the carried overshoot is taken back out of
	// the frame time at the host call: game time stays exactly real time.
	class FrameLimiter {
	public:
		~FrameLimiter( );

		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_frame_complete.installed( ) && m_host_call.installed( );
		}

		// the precise wait and the pacing need tier0's clock and the frame's
		// start; false where they aren't known (not ported).
		bool wait_available( ) const noexcept {
			return installed( ) && m_float_time && m_start_time;
		}

		// Low latency: the pacing and the raised priorities.
		void set_low_latency( bool enabled ) noexcept {
			m_low_latency.store( enabled, std::memory_order_relaxed );
		}

		bool low_latency( ) const noexcept {
			return m_low_latency.load( std::memory_order_relaxed );
		}

		// what the presenting thread reports to the pacing; the render hook
		// takes it (RenderHook::set_present_timing).
		present_timing_t& present_timing( ) noexcept {
			return m_timing;
		}

		// for p2sr_feature: frames held by the wait, the current spin margin
		// and the pacing's interval.
		std::uint64_t waits( ) const noexcept {
			return m_waits.load( std::memory_order_relaxed );
		}

		std::uint64_t paced( ) const noexcept {
			return m_paced.load( std::memory_order_relaxed );
		}

		double margin_us( ) const noexcept {
			return static_cast< double >( m_wait.margin( ).count( ) ) / 1000.0;
		}

		float pace_interval_ms( ) const noexcept {
			return m_pace_ms.load( std::memory_order_relaxed );
		}

		bool priority_raised( ) const noexcept {
			return m_priority.m_raised;
		}

		// development and tests (p2sr_pacing_test): pace at this interval
		// whatever the Presents say; 0 gives the pacing back.
		void force_pace_interval( double seconds ) noexcept {
			m_forced_interval = seconds > 0.0 ? seconds : 0.0;
		}

		double forced_pace_interval( ) const noexcept {
			return m_forced_interval;
		}

	private:
		friend void FrameCompleteDispatch( void*, void* );

		static void P2SR_CDECL HostFrame( float accumulated );

		// frame_limiter.cpp: the wait at the frame's tail.
		void   wait_for_next_frame( const void* engine, float target, float carried ) noexcept;
		double pace( ) noexcept;
		void   update_priority( bool raise ) noexcept;

		using host_frame_fn_t = void( P2SR_CDECL* )( float );
		using float_time_fn_t = double( P2SR_CDECL* )( );

		static FrameLimiter* m_instance;

		CallSitePatch    m_frame_complete;
		CallSitePatch    m_host_call;
		host_frame_fn_t  m_host_frame{ };
		std::atomic_bool m_enabled{ };
		// what the last frame's tail left in the accumulator; read and cleared
		// by the next host call. engine thread only.
		float m_carried{ };

		// the wait (#1168). engine thread only, but for the counters.
		float_time_fn_t              m_float_time{ };
		std::ptrdiff_t               m_start_time{ };
		os::PreciseWait              m_wait;
		std::atomic_bool             m_low_latency{ };
		present_timing_t             m_timing;
		LatencyPacer                 m_pacer;
		std::uint32_t                m_seen_presents{ };
		std::int64_t                 m_last_returned_ns{ };
		double                       m_forced_interval{ };
		os::thread_priority_t        m_priority{ };
		bool                         m_priority_wanted{ };
		std::atomic< std::uint64_t > m_waits{ };
		std::atomic< std::uint64_t > m_paced{ };
		std::atomic< float >         m_pace_ms{ };
	};

}
