#include "frame_limiter.h"

#include "address.h"
#include "fixes_signatures.h"
#include "interfaces/engine.h"
#include "stack.h"

#include <algorithm>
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

	namespace {
		// never hold a frame longer than this: fps_max's lowest is 30 (33 ms)
		// and the pacing stops at 100 ms, so a longer wait is a clock problem.
		constexpr double max_wait{ 0.25 };

		// Presents further apart than this leave the pacing (LatencyPacer::stale_after).
		constexpr std::int64_t stale_ns{ 250'000'000 };

		std::int64_t steady_ns( ) noexcept {
			return std::chrono::duration_cast< os::wait_duration_t >( os::wait_clock_t::now( ).time_since_epoch( ) )
			    .count( );
		}

		// the check's "not yet". the engine's 1 ms sleep while 2.25 ms remain
		// reads the target less the interval: nothing remains for it.
		bool not_yet( float interval, float* target ) noexcept {
			if( target && *target > interval )
				*target = interval;

			return false;
		}
	}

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

		const auto host_register = static_cast< std::size_t >( game->frame_host_register );
		if( !frame_complete || length < 5 || host_register % 4 != 0 || host_register >= sizeof( os::registers_t ) )
			return false;

		// the call that passes the accumulated interval to the host frame. the
		// carry would otherwise be simulated twice: game time would run ahead
		// of real time by the overshoot, about 2% at fps_max 300.
		const Address host_site = game->frame_host_call ? modules.m_engine.find( game->frame_host_call ) : Address{ };
		const Address host_call = host_site ? host_site.add( game->xref_frame_host_call ) : Address{ };

		const Address host = host_call ? host_call.call_target( ) : Address{ };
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
		    !m_frame_complete.install( frame_complete.as< void* >( ), expected,
		                               reinterpret_cast< void* >( &FrameCompleteHook ) ) ) {
			remove( );
			return false;
		}

		install_wait( modules, *game );
		return true;
	}

	// the precise wait and the pacing, where this OS has the
	// fps_max check's call, the call's time in CEngine and tier0's clock.
	// optional: without them the engine's own wait holds the cap.
	void FrameLimiter::install_wait( const portal2_modules_t& modules, const game::fixes_signatures_t& game ) {
		const Address ready_site = game.frame_ready_call ? modules.m_engine.find( game.frame_ready_call ) : Address{ };
		const Address ready_call = ready_site ? ready_site.add( game.xref_frame_ready_call ) : Address{ };
		const Address ready      = ready_call ? ready_call.call_target( ) : Address{ };

		const auto float_time = game.float_time_export && modules.m_tier0
		                            ? modules.m_tier0.export_function< float_time_fn_t >( game.float_time_export )
		                            : nullptr;
		if( modules.m_engine.contains( ready, 1 ) && float_time && game.frame_start_time > 0 &&
		    game.frame_current_time > 0 ) {
			const auto*                       bytes = ready_call.as< const std::uint8_t* >( );
			const std::vector< std::uint8_t > expected_ready( bytes, bytes + 5 );
			m_frame_ready  = ready.as< frame_ready_fn_t >( );
			m_float_time   = float_time;
			m_start_time   = game.frame_start_time;
			m_current_time = game.frame_current_time;
			m_wait.open( );

			if( !m_ready_call.install( ready_call.as< void* >( ), expected_ready,
			                           reinterpret_cast< void* >( &FrameReady ) ) ) {
				m_frame_ready = nullptr;
				m_float_time  = nullptr;
				m_start_time  = 0;
			}
		}
	}

	void FrameLimiter::remove( ) {
		m_ready_call.remove( );

		// the tail first, so no carry is left for a host call without the fix.
		m_frame_complete.remove( );
		m_host_call.remove( );
		m_carried = 0.0f;
		m_enabled.store( false, std::memory_order_relaxed );
		m_low_latency.store( false, std::memory_order_relaxed );
		m_timing.m_enabled.store( false, std::memory_order_relaxed );
		m_timing.m_raise_priority.store( false, std::memory_order_relaxed );
		m_frame_ready  = nullptr;
		m_float_time   = nullptr;
		m_start_time   = 0;
		m_current_time = 0;
		m_last_start   = 0.0;
		m_returned_at  = 0.0;
		m_call_gap     = call_gap_t{ };
		m_vendor_slept = false;
		m_vendor_frame = false;
		m_path.store( latency_path_t::client, std::memory_order_relaxed );
		m_wait.close( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void FrameCompleteDispatch( void* host_state, void* caller_frame ) {
		FrameLimiter*                   limiter = FrameLimiter::m_instance;
		const game::fixes_signatures_t* game    = game::fixes( );
		auto*                           engine  = static_cast< sdk::CEngine* >( host_state );
		const Stack                     caller{ caller_frame };

		// installed only with an active game, which never goes away again.
		// only where the fps_max check is hooked: it holds the next frame until
		// enough new time has passed. without it the engine's own check
		// would start that frame early, so nothing is carried.
		const float target = caller.local( static_cast< std::size_t >( game->frame_target_local ) ).to< float >( );
		engine->m_accumulated_time = carry_frame_overshoot(
		    engine->m_accumulated_time, target, limiter && limiter->enabled( ) && limiter->wait_available( ) );

		// the next host call takes this back out of its frame time.
		if( limiter )
			limiter->m_carried = engine->m_accumulated_time;

		// the frame the vendor's path marked ends here.
		if( limiter && limiter->m_vendor_frame ) {
			limiter->m_vendor_frame = false;
			vulkan_layer( ).frame_end( );
		}

		// p2boost recorded its frame trace here; the client records it in the
		// engine bridge instead, so p2sr_trace works on every OS and without
		// the fixes.
	}

	void P2SR_CDECL FrameLimiter::HostFrame( float accumulated ) {
		FrameLimiter* limiter = m_instance;
		if( !limiter || !limiter->m_host_frame )
			return;

		const float carried = limiter->m_carried;
		limiter->m_carried  = 0.0f;
		limiter->m_host_frame( host_frame_time( accumulated, carried ) );
	}

	bool P2SR_THISCALL_HOOK FrameLimiter::FrameReady( void* engine P2SR_EDX, float accumulated, float* target ) {
		FrameLimiter* limiter = m_instance;
		return limiter && limiter->m_frame_ready ? limiter->frame_ready( engine, accumulated, target ) : true;
	}

	bool FrameLimiter::frame_ready( void* engine, float accumulated, float* target ) noexcept {
		const bool ready       = m_frame_ready( engine, accumulated, target );
		const bool precise     = enabled( );
		const bool low_latency = m_low_latency.load( std::memory_order_relaxed );
		bool       marked{ };
		const bool vendor = follow_latency_rows( low_latency, marked );

		// this call's time: CEngine::Frame stored it just before the check.
		// after a "not yet" of ours, the time since it is the outer loop's
		// (messages, input) before this call: learn it.
		const double now = Address{ engine }.at< double >( m_start_time );

		if( m_returned_at > 0.0 ) {
			m_call_gap.observe( now - m_returned_at );
			m_returned_at = 0.0;
		}

		if( vendor && !m_vendor_slept && driver_wait( ) )
			return not_yet( accumulated, target );

		// a carry from the last frame holds this one too, even with the
		// limiter just switched off or fps_max just changed.
		const double interval = low_latency && !vendor ? pace( ) : 0.0;
		const float  limit    = target ? *target : 0.0f;
		const double due      = precise || low_latency || m_carried > 0.0f
		                            ? frame_due( now, accumulated, limit, precise, m_last_start, interval, m_carried )
		                            : 0.0;

		const double remaining = due > 0.0 ? due - m_float_time( ) : 0.0;
		if( !( remaining > 0.0 ) || remaining > max_wait ) {
			if( ready )
				start_frame( now, marked );

			return ready;
		}

		m_waits.fetch_add( 1, std::memory_order_relaxed );

		if( interval > 0.0 && due > frame_due( now, accumulated, limit, precise, 0.0, 0.0, m_carried ) )
			m_paced.fetch_add( 1, std::memory_order_relaxed );

		// far from due: wait until the outer loop's time before it and say
		// "not yet", so the next call reads fresh input and arrives about
		// when the frame is due.
		const double gap = m_call_gap.value( );
		if( remaining > gap + call_gap_t::minimum_split ) {
			wait_for( remaining - gap );
			m_returned_at = m_float_time( );

			return not_yet( accumulated, target );
		}

		// close to due: wait the rest here, then make the call the engine
		// would make now, in this one, with its own arithmetic (its time in
		// both fields, the real time since the last call added to the
		// interval) and check again, so the frame starts on time.
		wait_for( remaining );
		auto*        state = static_cast< sdk::CEngine* >( engine );
		const double later = m_float_time( );
		const float  total = accumulate_time( state->m_accumulated_time, now, later );

		*Address{ engine }.add( m_current_time ).as< double* >( ) = later;
		*Address{ engine }.add( m_start_time ).as< double* >( )   = later;
		state->m_accumulated_time                                 = total;

		if( m_frame_ready( engine, total, target ) && !( frame_due( later, total, target ? *target : 0.0f, precise,
		                                                            m_last_start, interval, m_carried ) > 0.0 ) ) {
			start_frame( later, marked );
			return true;
		}

		// still short (it never should be): "not yet", and the engine's
		// next call decides.
		return not_yet( total, target );
	}

	// what the latency rows ask of this frame; whether a vendor's path runs,
	// and in marked whether its frames are marked.
	bool FrameLimiter::follow_latency_rows( bool low_latency, bool& marked ) noexcept {
		// the presenting thread times its Presents and raises its priority
		// only while Low latency is on; the game thread follows here.
		m_timing.m_enabled.store( low_latency, std::memory_order_relaxed );
		m_timing.m_raise_priority.store( low_latency, std::memory_order_relaxed );
		update_priority( low_latency );

		// the vendor's path the Video page's rows chose, where the client's
		// Vulkan layer has it, whether or not Low latency is on; the client's
		// pacing steps aside meanwhile, as the two would only add their waits.
		// forced pacing (p2sr_pacing_test) keeps the
		// client's. the frames are marked while the vendor path runs or its
		// timings are collected.
		VulkanLayer& layer  = vulkan_layer( );
		const bool   forced = m_forced_interval > 0.0;
		layer.set_low_latency( !forced );
		const latency_path_t path   = forced ? latency_path_t::client : layer.path( );
		const bool           vendor = path != latency_path_t::client;
		marked                      = ( low_latency || vendor ) && layer.marking( );
		m_path.store( path, std::memory_order_relaxed );

		if( ( !low_latency || vendor ) && ( m_seen_presents || m_pacer.interval( ) > 0.0 ) ) {
			m_pacer.reset( );
			m_seen_presents    = 0;
			m_last_returned_ns = 0;
			m_pace_ms.store( 0.0f, std::memory_order_relaxed );
		}

		return vendor;
	}

	// the driver's wait, once a frame, before the input the frame reads.
	// a wait longer than the loop's own turn leaves the loop to read
	// input again first, as the limiter's long waits do. while no
	// Present comes (a load) nothing waits.
	bool FrameLimiter::driver_wait( ) noexcept {
		m_vendor_slept      = true;
		const double before = m_float_time( );

		if( !presents_recent( ) || !vulkan_layer( ).sleep( ) ||
		    !( m_float_time( ) - before > m_call_gap.value( ) + call_gap_t::minimum_split ) )
			return false;

		m_paced.fetch_add( 1, std::memory_order_relaxed );
		m_returned_at = m_float_time( );

		return true;
	}

	void FrameLimiter::wait_for( double seconds ) noexcept {
		m_wait.until( os::wait_clock_t::now( ) +
		              std::chrono::duration_cast< os::wait_duration_t >( std::chrono::duration< double >( seconds ) ) );
	}

	double FrameLimiter::pace( ) noexcept {
		if( m_forced_interval > 0.0 ) {
			m_pace_ms.store( static_cast< float >( m_forced_interval * 1000.0 ), std::memory_order_relaxed );
			return m_forced_interval;
		}

		// the newest Present the presenting thread timed, if there is one.
		const std::uint32_t presents = m_timing.m_presents.load( std::memory_order_acquire );
		if( presents != m_seen_presents ) {
			const std::int64_t  returned = m_timing.m_returned_ns.load( std::memory_order_relaxed );
			const std::int64_t  held     = m_timing.m_held_ns.load( std::memory_order_relaxed );
			const std::uint32_t count    = m_seen_presents ? presents - m_seen_presents : 1;
			const double        since    = m_last_returned_ns && returned > m_last_returned_ns
			                                   ? static_cast< double >( returned - m_last_returned_ns ) / 1e9 / count
			                                   : 0.0;
			m_pacer.present( static_cast< double >( held ) / 1e9, since );
			m_seen_presents    = presents;
			m_last_returned_ns = returned;
		}
		else if( m_last_returned_ns && steady_ns( ) - m_last_returned_ns > stale_ns ) {
			// no Present for a while (a load): start over.
			m_pacer.reset( );
			m_last_returned_ns = 0;
		}

		m_pace_ms.store( static_cast< float >( m_pacer.interval( ) * 1000.0 ), std::memory_order_relaxed );
		return m_pacer.interval( );
	}

	void FrameLimiter::start_frame( double at, bool marked ) noexcept {
		m_last_start   = at;
		m_vendor_slept = false;

		// the layer marks the frame from its start to CEngine::Frame's tail.
		if( marked ) {
			vulkan_layer( ).frame_begin( );
			m_vendor_frame = true;
		}
	}

	bool FrameLimiter::presents_recent( ) const noexcept {
		const std::int64_t returned = m_timing.m_returned_ns.load( std::memory_order_relaxed );
		return returned && steady_ns( ) - returned <= stale_ns;
	}

	void FrameLimiter::update_priority( bool raise ) noexcept {
		if( raise == m_priority_wanted )
			return;

		if( raise )
			m_priority = os::raise_thread_priority( );
		else
			os::restore_thread_priority( m_priority );

		m_priority_wanted = raise;

		if( !raise )
			m_priority = { };
	}

	float min_fresh_time( float target ) noexcept {
		return std::isfinite( target ) && target > 0.0f ? std::min( target, engine_min_frame_time )
		                                                : engine_min_frame_time;
	}

	double frame_due( double now, float accumulated, float target, bool precise, double last_start,
	                  double pace_interval, float carried ) noexcept {
		if( !std::isfinite( now ) || !std::isfinite( accumulated ) )
			return 0.0;

		double due = 0.0;

		if( precise && std::isfinite( target ) && target > 0.0f && accumulated < target )
			due = now + static_cast< double >( target ) - static_cast< double >( accumulated );

		if( std::isfinite( pace_interval ) && pace_interval > 0.0 && last_start > 0.0 )
			due = std::max( due, last_start + pace_interval );

		// the new time, in the float the host call passes (host_frame_time):
		// waiting for the rest keeps the carry from being counted twice;
		// rounding the frame time up would count it anyway.
		if( std::isfinite( carried ) && carried > 0.0f ) {
			const float fresh   = host_frame_time( accumulated, carried );
			const float minimum = min_fresh_time( target );
			if( fresh < minimum )
				due = std::max( due, now + static_cast< double >( minimum ) - static_cast< double >( fresh ) );
		}

		return due > now ? due : 0.0;
	}

	void call_gap_t::observe( double gap ) noexcept {
		if( !std::isfinite( gap ) || gap < 0.0 )
			return;

		gap = std::min( gap, maximum );
		m_value += ( gap - m_value ) * ( gap < m_value ? fall : rise );
	}

	float accumulate_time( float accumulated, double last_call, double now ) noexcept {
		const float elapsed = static_cast< float >( now - last_call );
		return elapsed + accumulated;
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
