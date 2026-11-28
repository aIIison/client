#include "frame_limiter.h"

#include "address.h"
#include "fixes_signatures.h"
#include "frame_metrics.h"
#include "stack.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace p2sr {

	// preserve the displaced x86 frame and pass its two required pointers to a
	// normal C++ function. the patched site has no ordinary callable ABI, so
	// the per-compiler register thunk (os/abi.h) replaces p2boost's naked
	// `push ebp; push esi; call` stub.
	P2SR_REGISTER_THUNK( FrameCompleteHook, p2sr_frame_complete_dispatch )

	extern "C" void P2SR_CDECL p2sr_frame_complete_dispatch( os::registers_t* registers ) {
		FrameCompleteDispatch( reinterpret_cast< void* >( static_cast< std::uintptr_t >( registers->m_esi ) ),
		                       reinterpret_cast< void* >( static_cast< std::uintptr_t >( registers->m_ebp ) ) );
	}

	FrameLimiter* FrameLimiter::m_instance{ };

	FrameLimiter::~FrameLimiter( ) {
		remove( );
	}

	bool FrameLimiter::install( const portal2_modules_t& modules, FrameMetrics* metrics ) {
		if( m_instance || m_frame_complete.installed( ) || !metrics )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_engine || !game || !game->frame_complete )
			return false;

		// this is the unique CEngine::Frame tail that clears the limiter's
		// accumulated interval in build 23973718.
		const Address frame_tail     = modules.m_engine.find( game->frame_complete );
		const Address frame_complete = frame_tail ? frame_tail.add( game->xref_frame_complete ) : Address{ };
		if( !frame_complete )
			return false;

		const std::vector< std::uint8_t > expected{ 0x0f, 0x57, 0xc0, 0xf3, 0x0f, 0x11, 0x46, 0x18 };
		m_metrics  = metrics;
		m_instance = this;

		if( !m_frame_complete.install( frame_complete.as< void* >( ), expected, reinterpret_cast< void* >( &FrameCompleteHook ) ) ) {
			m_instance = nullptr;
			m_metrics  = nullptr;
			return false;
		}

		return true;
	}

	void FrameLimiter::remove( ) {
		m_frame_complete.remove( );
		m_enabled.store( false, std::memory_order_relaxed );
		m_metrics = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void FrameCompleteDispatch( void* host_state, void* caller_frame ) {
		FrameLimiter*                   limiter = FrameLimiter::m_instance;
		const game::fixes_signatures_t* game    = game::fixes( );
		const Address                   host{ host_state };
		const Stack                     caller{ caller_frame };

		// installed only with an active game, which never goes away again.
		float*      accumulated = host.add( game->frame_accumulator ).as< float* >( );
		const float target      = caller.local( static_cast< std::size_t >( game->frame_target_local ) ).to< float >( );
		*accumulated            = carry_frame_overshoot( *accumulated, target, limiter && limiter->enabled( ) );

		// GameFrame follows the 60 Hz simulation tick. this engine tail runs once
		// per rendered frame and therefore drives the real FPS/frametime metrics.
		if( limiter && limiter->m_metrics )
			limiter->m_metrics->record_frame( );
	}

	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept {
		// preserve sub-frame overshoot but reject hitches as a new timing phase.
		if( enabled && std::isfinite( target ) && std::isfinite( elapsed ) && target > 0.0f && elapsed >= target &&
		    elapsed < target * 1.10f )
			return elapsed - target;

		return 0.0f;
	}

}
