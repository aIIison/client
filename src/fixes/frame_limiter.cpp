#include "frame_limiter.h"

#include "address.h"
#include "fixes_signatures.h"
#include "interfaces/engine.h"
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
		// the host state is in a different register per compiler (fixes_signatures.h).
		const std::uint32_t host = Address{ registers }.at< std::uint32_t >( game::fixes( )->frame_host_register );
		FrameCompleteDispatch( reinterpret_cast< void* >( static_cast< std::uintptr_t >( host ) ),
		                       reinterpret_cast< void* >( static_cast< std::uintptr_t >( registers->m_ebp ) ) );
	}

	FrameLimiter* FrameLimiter::m_instance{ };

	FrameLimiter::~FrameLimiter( ) {
		remove( );
	}

	bool FrameLimiter::install( const portal2_modules_t& modules ) {
		if( m_instance || m_frame_complete.installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_engine || !game || !game->frame_complete )
			return false;

		// this is the unique CEngine::Frame tail that clears the limiter's
		// accumulated interval in build 23973718.
		const Address frame_tail     = modules.m_engine.find( game->frame_complete );
		const Address frame_complete = frame_tail ? frame_tail.add( game->xref_frame_complete ) : Address{ };
		const auto    length         = static_cast< std::size_t >( game->frame_complete_length );
		const auto    host_register  = static_cast< std::size_t >( game->frame_host_register );
		if( !frame_complete || length < 5 || host_register % 4 != 0 || host_register >= sizeof( os::registers_t ) )
			return false;

		// the call that passes the accumulated interval to the host frame. the
		// carry would otherwise be simulated twice: game time would run ahead
		// of real time by the overshoot, about 2% at fps_max 300 (#580).
		const Address host_site = game->frame_host_call ? modules.m_engine.find( game->frame_host_call ) : Address{ };
		const Address host_call = host_site ? host_site.add( game->xref_frame_host_call ) : Address{ };
		const Address host      = host_call ? host_call.call_target( ) : Address{ };
		if( !modules.m_engine.contains( host, 1 ) )
			return false;

		// the clear the call replaces, as the signature matched it.
		const auto*                       clear = frame_complete.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( clear, clear + length );
		const auto*                       call = host_call.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected_call( call, call + 5 );
		m_instance   = this;
		m_host_frame = host.as< host_frame_fn_t >( );
		m_carried    = 0.0f;

		// the host call first: a carry must never reach a frame time unchecked.
		if( !m_host_call.install( host_call.as< void* >( ), expected_call, reinterpret_cast< void* >( &HostFrame ) ) ||
		    !m_frame_complete.install( frame_complete.as< void* >( ), expected, reinterpret_cast< void* >( &FrameCompleteHook ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void FrameLimiter::remove( ) {
		// the tail first, so no carry is left for a host call without the fix.
		m_frame_complete.remove( );
		m_host_call.remove( );
		m_carried = 0.0f;
		m_enabled.store( false, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void FrameCompleteDispatch( void* host_state, void* caller_frame ) {
		FrameLimiter*                   limiter = FrameLimiter::m_instance;
		const game::fixes_signatures_t* game    = game::fixes( );
		auto*                           engine  = static_cast< sdk::CEngine* >( host_state );
		const Stack                     caller{ caller_frame };

		// installed only with an active game, which never goes away again.
		const float target         = caller.local( static_cast< std::size_t >( game->frame_target_local ) ).to< float >( );
		engine->m_accumulated_time = carry_frame_overshoot( engine->m_accumulated_time, target, limiter && limiter->enabled( ) );
		// the next host call takes this back out of its frame time.
		if( limiter )
			limiter->m_carried = engine->m_accumulated_time;

		// p2boost recorded its frame trace here; the client records it in the
		// engine bridge instead, so p2sr_trace works on every OS and without
		// the fixes (#72).
	}

	void P2SR_CDECL FrameLimiter::HostFrame( float accumulated ) {
		FrameLimiter* limiter = m_instance;
		if( !limiter || !limiter->m_host_frame )
			return;

		const float carried = limiter->m_carried;
		limiter->m_carried  = 0.0f;
		limiter->m_host_frame( host_frame_time( accumulated, carried ) );
	}

	float carry_frame_overshoot( float elapsed, float target, bool enabled ) noexcept {
		// preserve sub-frame overshoot but reject hitches as a new timing phase.
		if( enabled && std::isfinite( target ) && std::isfinite( elapsed ) && target > 0.0f && elapsed >= target &&
		    elapsed < target * 1.10f )
			return elapsed - target;

		return 0.0f;
	}

	float host_frame_time( float accumulated, float carried ) noexcept {
		// the carry is the part of the interval the previous frame already
		// counted; what is left is the real time since that frame started.
		if( !std::isfinite( carried ) || carried <= 0.0f )
			return accumulated;

		const float real = accumulated - carried;
		return real > 0.0f ? real : 0.0f;
	}

}
