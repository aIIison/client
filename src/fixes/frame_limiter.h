#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>

namespace p2sr {

	class FrameMetrics;

	// the patched CEngine::Frame tail, reached through a register thunk
	// (frame_limiter.cpp): the host state is in esi and the caller's frame in ebp.
	void FrameCompleteDispatch( void* host_state, void* caller_frame );

	// carry only ordinary deadline overshoot. real work and hitches reset phase.
	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept;

	class FrameLimiter {
	public:
		~FrameLimiter( );

		bool install( const portal2_modules_t& modules, FrameMetrics* metrics );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_frame_complete.installed( );
		}

	private:
		friend void FrameCompleteDispatch( void*, void* );

		static FrameLimiter* m_instance;

		CallSitePatch    m_frame_complete;
		FrameMetrics*    m_metrics{ };
		std::atomic_bool m_enabled{ };
	};

}
