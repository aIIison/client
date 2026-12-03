#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>

namespace p2sr {

	// the patched CEngine::Frame tail, reached through a register thunk
	// (frame_limiter.cpp): the host state is in esi and the caller's frame in ebp.
	void FrameCompleteDispatch( void* host_state, void* caller_frame );

	// carry only ordinary deadline overshoot. real work and hitches reset phase.
	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept;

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

	private:
		friend void FrameCompleteDispatch( void*, void* );

		static void P2SR_CDECL HostFrame( float accumulated );

		using host_frame_fn_t = void( P2SR_CDECL* )( float );

		static FrameLimiter* m_instance;

		CallSitePatch    m_frame_complete;
		CallSitePatch    m_host_call;
		host_frame_fn_t  m_host_frame{ };
		std::atomic_bool m_enabled{ };
		// what the last frame's tail left in the accumulator; read and cleared
		// by the next host call. engine thread only.
		float m_carried{ };
	};

}
