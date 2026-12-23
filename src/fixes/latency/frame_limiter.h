#pragma once

#include "abi.h"
#include "hook.h"
#include "latency_pacer.h"
#include "portal2_context.h"
#include "precise_wait.h"
#include "present_timing.h"
#include "vulkan_layer.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	namespace game {
		struct fixes_signatures_t;
	}

	// the patched CEngine::Frame tail, reached through a register thunk
	// (frame_limiter.cpp): the host state is in esi and the caller's frame in ebp.
	void FrameCompleteDispatch( void* host_state, void* caller_frame );

	// carry only ordinary deadline overshoot. real work and hitches reset phase.
	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept;

	// the shortest frame time Host_AccumulateTime simulates as it is: it counts
	// a shorter one as this long (docs/re/frametime.md), unless frametime_uncap
	// removes the floor.
	inline constexpr float engine_min_frame_time{ 0.001f };

	// the real time a frame that carries time from the last one must still
	// wait for: the engine's minimum, or the interval when that is
	// shorter (above 1000 fps). a carried frame that ran on less would be
	// counted as 1 ms with the floor in, and game time would run ahead.
	float min_fresh_time( float target ) noexcept;

	// how long CEngine::Frame's call at now should hold before a frame runs,
	// in tier0's clock (Plat_FloatTime): until the frame limiter's interval
	// is reached when precise (the target less what accumulated), no
	// earlier than pace_interval after the last frame started when pacing
	// (Low latency), and, while the last frame carried time into this one,
	// until min_fresh_time of new time has passed since it, whatever
	// the limiter's setting. 0 when nothing holds it: the engine's own check
	// decides.
	double frame_due( double now, float accumulated, float target, bool precise, double last_start,
	                  double pace_interval, float carried = 0.0f ) noexcept;

	// the time the game's outer loop takes between a "not yet" and the
	// engine's next call (its messages and input), in seconds: the precise
	// wait leaves it to the loop, so the frame's input is read just before the
	// frame. it falls fast and rises slowly: measured, a gap that rises fast
	// follows the loop's rare long turns and leaves the input of most frames
	// a millisecond older; a call that comes late only starts that frame late,
	// which the limiter's carry absorbs.
	struct call_gap_t {
		static constexpr double initial{ 0.0005 };
		static constexpr double maximum{ 0.002 };
		static constexpr double fall{ 0.25 };
		static constexpr double rise{ 1.0 / 32.0 };

		// a wait shorter than this past the gap stays in the check.
		static constexpr double minimum_split{ 0.0002 };

		double m_value{ initial };

		void   observe( double gap ) noexcept;
		double value( ) const noexcept {
			return m_value;
		}
	};

	// what CEngine::Frame does with a call's time (docs/re/latency.md): the
	// real time since its last call, rounded to a float, added to the
	// accumulated interval. returns the new interval.
	float accumulate_time( float accumulated, double last_call, double now ) noexcept;

	// the frame time the host simulates: the accumulated interval without the
	// overshoot the last frame carried into it, which is time an earlier frame
	// already simulated. never below 0.
	float host_frame_time( float accumulated, float carried ) noexcept;

	// fps_max on a fixed schedule: each frame is due exactly one interval after
	// the last one was due, not one interval after it actually started, so the
	// real rate is fps_max instead of about 2% below it. a frame that starts
	// more than 10% of an interval late starts a new schedule (no catch-up
	// frames). the engine's accumulated interval is both what fps_max waits on
	// and the host's frame time, so the carried overshoot is taken back out of
	// the frame time at the host call: game time stays exactly real time. a
	// carried frame still waits for the engine's minimum of new time
	// (min_fresh_time), so the floor never counts it longer than it was;
	// where the wait isn't available, nothing is carried.
	//
	// the wait itself: CEngine::Frame's fps_max check (frame_ready_call)
	// goes through the limiter. while the interval isn't reached yet, the
	// limiter waits on a high-resolution timer and a short final spin
	// (os/precise_wait.h) instead of the engine's 1 ms sleeps and spin over
	// many calls. far from the due time (frame_due), it waits until the outer
	// loop's time before it (call_gap_t) and says "not yet", so the loop reads
	// input once more and the next call comes about when the frame is due.
	// close to it, it waits the rest and makes the engine's next call itself,
	// with the engine's own arithmetic (accumulate_time): it adds the real
	// time since the call to the interval, checks again and runs the frame in
	// this call. the frame time the host simulates is the real time since the
	// last frame, as with the engine's own polls.
	// Low latency adds the pacing (latency_pacer.h) to the same wait and
	// raises the game thread's priority. where the Video page's rows chose a
	// vendor's path (Reflex, Anti-Lag 2: core/latency_rows.h) and the
	// client's Vulkan layer has it (platform/vulkan_layer.h), the driver's
	// wait runs, with Low latency on or off, and replaces the pacing: once a
	// frame, before the input the frame reads, and the layer marks the
	// frame's start and end.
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
			return installed( ) && m_ready_call.installed( ) && m_float_time && m_start_time;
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

		// what held frames back last: the client's pacing or a vendor's
		// path through the client's Vulkan layer.
		latency_path_t latency_path( ) const noexcept {
			return m_path.load( std::memory_order_relaxed );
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

		static bool P2SR_THISCALL_HOOK FrameReady( void* engine P2SR_EDX, float accumulated, float* target );

		// frame_limiter.cpp: the wait in the fps_max check.
		void install_wait( const portal2_modules_t& modules, const game::fixes_signatures_t& game );
		bool frame_ready( void* engine, float accumulated, float* target ) noexcept;
		bool follow_latency_rows( bool low_latency, bool& marked ) noexcept;

		// true when it took longer than the outer loop's own turn.
		bool   driver_wait( ) noexcept;
		void   wait_for( double seconds ) noexcept;
		double pace( ) noexcept;
		bool   presents_recent( ) const noexcept;
		void   start_frame( double at, bool marked ) noexcept;
		void   update_priority( bool raise ) noexcept;

		using host_frame_fn_t  = void( P2SR_CDECL* )( float );
		using float_time_fn_t  = double( P2SR_CDECL* )( );
		using frame_ready_fn_t = bool( P2SR_THISCALL* )( void* engine, float accumulated, float* target );

		static FrameLimiter* m_instance;

		CallSitePatch    m_frame_complete;
		CallSitePatch    m_host_call;
		host_frame_fn_t  m_host_frame{ };
		std::atomic_bool m_enabled{ };

		// what the last frame's tail left in the accumulator; read and cleared
		// by the next host call. engine thread only.
		float m_carried{ };

		// the wait. engine thread only, but for the counters.
		CallSitePatch                m_ready_call;
		frame_ready_fn_t             m_frame_ready{ };
		std::ptrdiff_t               m_current_time{ };
		double                       m_last_start{ };   // when the last frame ran, Plat_FloatTime
		double                       m_returned_at{ };  // when the check last said "not yet" after a wait; 0 if not
		call_gap_t                   m_call_gap;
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

		// the vendor's path: whether this frame's driver wait ran, and
		// whether the running frame is one the layer marks.
		bool                          m_vendor_slept{ };
		bool                          m_vendor_frame{ };
		std::atomic< latency_path_t > m_path{ };
	};

}
