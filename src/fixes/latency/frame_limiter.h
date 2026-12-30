#pragma once

#include "feature.h"
#include "hook.h"
#include "latency_pacer.h"
#include "precise_wait.h"
#include "present_timing.h"
#include "typed_hook.h"
#include "vulkan_layer.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	namespace sdk {
		struct CEngine;
		struct CGlobalVars;
		using CGlobalVarsBase = CGlobalVars;
	}

	// the patched CEngine::Frame tail, reached through a register thunk (frame_limiter.cpp).
	void FrameCompleteDispatch( void* host_state, void* caller_frame );

	// how far past its target a frame started, for the next one to make up. only ordinary overshoot: more than 10% of
	// the target (a hitch) starts a new schedule.
	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept;

	// the shortest frame time Host_AccumulateTime simulates as it is: it counts a shorter one as this long
	// (docs/re/frametime.md), unless frametime_uncap removes the floor.
	inline constexpr float engine_min_frame_time{ 0.001f };

	// the real time a frame that carries time from the last one must still wait for: the engine's minimum, or the
	// interval when that is shorter (above 1000 fps). on less it would be counted as 1 ms with the floor in, and game
	// time would run ahead.
	float min_fresh_time( float target ) noexcept;

	// what decides when a frame may start, in tier0's clock (Plat_FloatTime) and seconds.
	struct frame_timing_t {
		// the engine's call: its time, the interval accumulated by then, and fps_max's interval.
		double m_now{ };
		float  m_accumulated{ };
		float  m_target{ };

		// hold the frame until that interval is reached.
		bool m_precise{ };

		// Low latency: start no earlier than this; 0: no pacing.
		double m_paced_start{ };

		// what the last frame carried into this one: at least min_fresh_time of new time has to pass, whatever the
		// limiter's setting.
		float m_carried{ };
	};

	// when the frame may start; 0 when nothing holds it and the engine's own check decides.
	double frame_due( const frame_timing_t& timing ) noexcept;

	// how long the game's outer loop takes between a "not yet" and the engine's next call (its messages and input), in
	// seconds. the precise wait leaves that time to the loop, so the input is read just before the frame.
	struct call_gap_t {
		static constexpr double initial{ 0.0005 };
		static constexpr double maximum{ 0.002 };

		// it falls fast and rises slowly: one that rises fast follows the loop's rare long turns, and leaves the input
		// of most frames a millisecond older. a call that comes late only starts that frame late, which the carry
		// absorbs.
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

	// what CEngine::Frame does with a call's time (docs/re/latency.md): the real time since its last call, rounded to a
	// float, added to the accumulated interval. returns the new interval.
	float accumulate_time( float accumulated, double last_call, double now ) noexcept;

	// the frame time the host simulates: the accumulated interval without what the last frame carried into it, which an
	// earlier frame already simulated. never below 0.
	float host_frame_time( float accumulated, float carried ) noexcept;

	// frame_limiter (docs/re/latency.md, "What the client does instead"): each frame is due one interval after the last
	// one was due, not after it started, so the real rate is fps_max instead of about 2% below it. game time stays real
	// time. low_latency's pacing is in the same wait.
	class FrameLimiter : public Feature< FrameLimiter > {
	public:
		FrameLimiter( );
		~FrameLimiter( ) override;

		void install( ) override;
		void remove( ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

		// the precise wait and the pacing need the fps_max check and tier0's clock; false where they weren't found.
		bool wait_available( ) const noexcept {
			return m_FrameReady.installed( );
		}

		// Low latency: the pacing and the raised priorities.
		void set_low_latency( bool enabled ) noexcept {
			m_low_latency.store( enabled, std::memory_order_relaxed );
		}

		bool low_latency( ) const noexcept {
			return m_low_latency.load( std::memory_order_relaxed );
		}

		// the display's refresh rate in Hz, for the pacing under vsync; 0 while it isn't known. game thread.
		void set_refresh_rate( std::int32_t rate ) noexcept {
			m_pacer.set_rate( rate );
		}

		// whether the pacing knows when frames should start, for a demo's report. game thread.
		pacer_state_t pacer_state( ) const noexcept;

		// what the presenting thread reports to the pacing; the render hook takes it (RenderHook::set_present_timing).
		present_timing_t& present_timing( ) noexcept {
			return m_timing;
		}

		const present_timing_t& present_timing( ) const noexcept {
			return m_timing;
		}

		// for p2sr_feature: frames held by the pacing or the driver's own wait.
		std::uint64_t paced( ) const noexcept {
			return m_paced.load( std::memory_order_relaxed );
		}

		bool priority_raised( ) const noexcept {
			return m_priority.m_raised;
		}

		// what held frames back last: the client's pacing alone, or a vendor's path with it.
		latency_path_t latency_path( ) const noexcept {
			return m_path.load( std::memory_order_relaxed );
		}

		// development and tests (p2sr_pacing_test): pace at this interval whatever the Presents say; 0 gives the pacing
		// back.
		void force_pace_interval( double seconds ) noexcept {
			m_forced_interval = seconds > 0.0 ? seconds : 0.0;
		}

		double forced_pace_interval( ) const noexcept {
			return m_forced_interval;
		}

	private:
		friend void FrameCompleteDispatch( void*, void* );

		// the call to the host frame: takes the carry back out of its frame time.
		static void HostFrame( float accumulated );

		// CEngine::Frame's fps_max check: whether a frame may run in this call.
		static bool FrameReady( sdk::CEngine* engine, float accumulated, float* target );

		// the carry: its two places in CEngine::Frame. false when this build doesn't match.
		bool install_carry( );
		void install_wait( );

		// the check's steps, in their order.
		bool   frame_ready( sdk::CEngine* engine, float accumulated, float* target ) noexcept;
		bool   follow_latency_rows( bool low_latency ) noexcept;
		void   update_priority( bool raise ) noexcept;
		bool   driver_wait( ) noexcept;
		bool   presents_recent( ) const noexcept;
		void   learn_frame_ends( ) noexcept;
		double paced_start( ) noexcept;
		void   wait_for( double seconds ) noexcept;
		void   start_frame( double at, bool paced ) noexcept;

		static FrameLimiter* m_instance;

		// the names are ours.
		static inline FunctionHook< void( float accumulated ) >                              m_HostFrame;
		static inline Hook< bool( sdk::CEngine* engine, float accumulated, float* target ) > m_FrameReady;

		// everything below is the engine thread's only, except the atomics and what present_timing( ) hands out.
		CallSitePatch m_frame_complete;

		// what the last frame's tail left in the accumulator; read and cleared by the next host call.
		float m_carried{ };

		// the wait. m_last_start: when the last frame ran; m_returned_at: when the check last said "not yet" after a
		// wait, 0 if it didn't.
		os::PreciseWait m_wait;
		call_gap_t      m_call_gap;
		double          m_last_start{ };
		double          m_returned_at{ };

		// Low latency: the pacing, when the game was ready for the next frame (steady clock, 0: not yet), and when it
		// simulates next.
		std::atomic_bool m_low_latency{ };
		present_timing_t m_timing;
		LatencyPacer     m_pacer;
		double           m_ready_at{ };
		double           m_next_tick{ };

		sdk::CGlobalVarsBase* const* m_globals{ };
		double                       m_forced_interval{ };

		// the game thread's own priority, to give back.
		os::thread_priority_t m_priority{ };
		bool                  m_priority_wanted{ };

		// whether this frame's driver wait ran, and whether the layer follows the running frame.
		bool                          m_vendor_slept{ };
		bool                          m_layer_frame{ };
		std::atomic< latency_path_t > m_path{ };

		// for p2sr_feature.
		std::atomic< std::uint64_t > m_waits{ };
		std::atomic< std::uint64_t > m_paced{ };
	};

}
