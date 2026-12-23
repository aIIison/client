#include "frame_limiter.h"

#include "address.h"
#include "fixes_signatures.h"
#include "interfaces/engine.h"
#include "stack.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace p2sr {

	// the patched site has no ordinary callable ABI, so the per-compiler register thunk (os/abi.h) keeps the displaced
	// frame's registers and hands them to a normal C++ function.
	P2SR_REGISTER_THUNK( FrameCompleteHook, p2sr_frame_complete_dispatch )

	extern "C" void P2SR_CDECL p2sr_frame_complete_dispatch( os::registers_t* registers ) {
		// the host state is in a different register per compiler (fixes_signatures.h).
		const std::uint32_t host = Address{ registers }.at< std::uint32_t >( game::fixes( )->frame_host_register );

		FrameCompleteDispatch( reinterpret_cast< void* >( static_cast< std::uintptr_t >( host ) ),
		                       reinterpret_cast< void* >( static_cast< std::uintptr_t >( registers->m_ebp ) ) );
	}

	FrameLimiter* FrameLimiter::m_instance{ };

	namespace {
		// never hold a frame longer than this: fps_max's lowest is 30 (33 ms) and the pacing stops at 100 ms, so a
		// longer wait is a clock problem.
		constexpr double max_wait{ 0.25 };

		constexpr double nanoseconds_per_second{ 1e9 };

		// Presents further apart than this leave the pacing.
		constexpr auto stale_ns = static_cast< std::int64_t >( LatencyPacer::stale_after * nanoseconds_per_second );

		// a call is this long: its opcode and the distance to its target.
		constexpr std::size_t call_length{ 5 };

		std::int64_t steady_ns( ) noexcept {
			const auto since = os::wait_clock_t::now( ).time_since_epoch( );
			return std::chrono::duration_cast< os::wait_duration_t >( since ).count( );
		}

		// the check's "not yet". the engine's 1 ms sleep while 2.25 ms remain reads the target less the interval:
		// nothing remains for it.
		bool not_yet( float interval, float* target ) noexcept {
			if( target && *target > interval )
				*target = interval;

			return false;
		}

		// the code at a call or patch site now, as its signature matched it.
		std::vector< std::uint8_t > bytes_at( Address site, std::size_t length ) {
			const auto* bytes = site.as< const std::uint8_t* >( );
			return { bytes, bytes + length };
		}
	}

	FrameLimiter::~FrameLimiter( ) {
		remove( );
	}

	// -- set-up --

	bool FrameLimiter::install( const portal2_modules_t& modules ) {
		if( m_instance || m_frame_complete.installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_engine || !game || !game->frame_complete )
			return false;

		// the one CEngine::Frame tail that clears the limiter's accumulated interval.
		const Address frame_tail     = modules.m_engine.find( game->frame_complete );
		const Address frame_complete = frame_tail.add( game->xref_frame_complete );
		const auto    length         = static_cast< std::size_t >( game->frame_complete_length );
		if( !frame_complete || length < call_length )
			return false;

		// does the thunk keep the register the host state is in?
		const auto host_register = static_cast< std::size_t >( game->frame_host_register );
		if( host_register % 4 != 0 || host_register >= sizeof( os::registers_t ) )
			return false;

		// the call that passes the accumulated interval to the host frame. the carry would otherwise be simulated
		// twice: game time would run ahead of real time by the overshoot, about 2% at fps_max 300.
		const Address host_site = game->frame_host_call ? modules.m_engine.find( game->frame_host_call ) : Address{ };
		const Address host_call = host_site.add( game->xref_frame_host_call );
		const Address host      = host_call.call_target( );
		if( !modules.m_engine.contains( host, 1 ) )
			return false;

		// nothing is carried yet.
		m_instance   = this;
		m_host_frame = host.as< host_frame_fn_t >( );
		m_carried    = 0.0f;

		// the host call first: a carry must never reach a frame time unchecked.
		if( !m_host_call.install( host_call.as< void* >( ), bytes_at( host_call, call_length ),
		                          reinterpret_cast< void* >( &HostFrame ) ) ||
		    !m_frame_complete.install( frame_complete.as< void* >( ), bytes_at( frame_complete, length ),
		                               reinterpret_cast< void* >( &FrameCompleteHook ) ) ) {
			remove( );
			return false;
		}

		install_wait( modules, *game );
		return true;
	}

	// the precise wait and the pacing, where this OS has the fps_max check's call, the call's time in CEngine and
	// tier0's clock. optional: without them the engine's own wait holds the cap.
	void FrameLimiter::install_wait( const portal2_modules_t& modules, const game::fixes_signatures_t& game ) {
		if( !game.frame_ready_call || !game.float_time_export || !modules.m_tier0 )
			return;

		if( game.frame_start_time <= 0 || game.frame_current_time <= 0 )
			return;

		// find the check and the clock.
		const Address ready_site = modules.m_engine.find( game.frame_ready_call );
		const Address ready_call = ready_site.add( game.xref_frame_ready_call );
		const Address ready      = ready_call.call_target( );
		const auto    float_time = modules.m_tier0.export_function< float_time_fn_t >( game.float_time_export );
		if( !modules.m_engine.contains( ready, 1 ) || !float_time )
			return;

		// send the check through the limiter.
		m_frame_ready  = ready.as< frame_ready_fn_t >( );
		m_float_time   = float_time;
		m_start_time   = game.frame_start_time;
		m_current_time = game.frame_current_time;
		m_wait.open( );

		// without the hook nothing may think the wait is there.
		if( !m_ready_call.install( ready_call.as< void* >( ), bytes_at( ready_call, call_length ),
		                           reinterpret_cast< void* >( &FrameReady ) ) ) {
			m_frame_ready = nullptr;
			m_float_time  = nullptr;
			m_start_time  = 0;
		}
	}

	void FrameLimiter::remove( ) {
		m_ready_call.remove( );

		// the tail first, so no carry is left for a host call without the fix.
		m_frame_complete.remove( );
		m_host_call.remove( );
		m_carried = 0.0f;

		// nothing asks for anything any more.
		m_enabled.store( false, std::memory_order_relaxed );
		m_low_latency.store( false, std::memory_order_relaxed );
		m_timing.m_enabled.store( false, std::memory_order_relaxed );
		m_timing.m_raise_priority.store( false, std::memory_order_relaxed );

		// forget the engine's functions and what the last frames left.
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

	// -- the frame's end and its host call --

	void FrameCompleteDispatch( void* host_state, void* caller_frame ) {
		// installed only with an active game, which never goes away again.
		FrameLimiter*                   limiter = FrameLimiter::m_instance;
		const game::fixes_signatures_t* game    = game::fixes( );
		auto*                           engine  = static_cast< sdk::CEngine* >( host_state );
		const Stack                     caller{ caller_frame };

		// carry only where the fps_max check is hooked: it holds the next frame until enough new time has passed. the
		// engine's own check would start that frame early.
		const float target  = caller.local( static_cast< std::size_t >( game->frame_target_local ) ).to< float >( );
		const bool  carries = limiter && limiter->enabled( ) && limiter->wait_available( );

		engine->m_accumulated_time = carry_frame_overshoot( engine->m_accumulated_time, target, carries );

		if( !limiter )
			return;

		// the next host call takes this back out of its frame time.
		limiter->m_carried = engine->m_accumulated_time;

		// the frame the vendor's path marked ends here.
		if( limiter->m_vendor_frame ) {
			limiter->m_vendor_frame = false;
			vulkan_layer( ).frame_end( );
		}
	}

	void P2SR_CDECL FrameLimiter::HostFrame( float accumulated ) {
		FrameLimiter* limiter = m_instance;
		if( !limiter || !limiter->m_host_frame )
			return;

		const float carried = limiter->m_carried;
		limiter->m_carried  = 0.0f;
		limiter->m_host_frame( host_frame_time( accumulated, carried ) );
	}

	// -- the fps_max check --

	bool P2SR_THISCALL_HOOK FrameLimiter::FrameReady( sdk::CEngine* engine P2SR_EDX, float accumulated,
	                                                  float* target ) {
		FrameLimiter* limiter = m_instance;
		return limiter && limiter->m_frame_ready ? limiter->frame_ready( engine, accumulated, target ) : true;
	}

	bool FrameLimiter::frame_ready( sdk::CEngine* engine, float accumulated, float* target ) noexcept {
		// the engine's own answer, and what the rows ask for.
		const bool ready       = m_frame_ready( engine, accumulated, target );
		const bool precise     = enabled( );
		const bool low_latency = m_low_latency.load( std::memory_order_relaxed );
		bool       marked{ };
		const bool vendor = follow_latency_rows( low_latency, marked );

		// this call's time: CEngine::Frame stored it just before the check.
		const double now = Address{ engine }.at< double >( m_start_time );

		// after a "not yet" of ours, the time since it is the outer loop's (messages, input) before this call: learn
		// it.
		if( m_returned_at > 0.0 ) {
			m_call_gap.observe( now - m_returned_at );
			m_returned_at = 0.0;
		}

		if( vendor && !m_vendor_slept && driver_wait( ) )
			return not_yet( accumulated, target );

		frame_timing_t timing{ };
		timing.m_now           = now;
		timing.m_accumulated   = accumulated;
		timing.m_target        = target ? *target : 0.0f;
		timing.m_precise       = precise;
		timing.m_last_start    = m_last_start;
		timing.m_pace_interval = low_latency && !vendor ? pace( ) : 0.0;
		timing.m_carried       = m_carried;

		// how long until the frame is due? a carry from the last frame holds this one too, even with the limiter just
		// switched off or fps_max just changed.
		const bool   holds     = precise || low_latency || m_carried > 0.0f;
		const double due       = holds ? frame_due( timing ) : 0.0;
		const double remaining = due > 0.0 ? due - m_float_time( ) : 0.0;

		// nothing to wait for: the engine's answer stands.
		if( !( remaining > 0.0 ) || remaining > max_wait ) {
			if( ready )
				start_frame( now, marked );

			return ready;
		}

		m_waits.fetch_add( 1, std::memory_order_relaxed );

		// is it the pacing that holds this frame?
		if( timing.m_pace_interval > 0.0 ) {
			frame_timing_t unpaced  = timing;
			unpaced.m_last_start    = 0.0;
			unpaced.m_pace_interval = 0.0;

			if( due > frame_due( unpaced ) )
				m_paced.fetch_add( 1, std::memory_order_relaxed );
		}

		// far from due: wait until the outer loop's time before it and say "not yet", so the next call reads fresh
		// input and arrives about when the frame is due.
		const double gap = m_call_gap.value( );
		if( remaining > gap + call_gap_t::minimum_split ) {
			wait_for( remaining - gap );
			m_returned_at = m_float_time( );

			return not_yet( accumulated, target );
		}

		wait_for( remaining );

		// close to due, and waited for: make the call the engine would make now, in this one, so the frame starts on
		// time. it uses the engine's own arithmetic: its time in both fields, and the real time since the last call
		// added to the interval.
		const double later = m_float_time( );
		const float  total = accumulate_time( engine->m_accumulated_time, now, later );

		*Address{ engine }.add( m_current_time ).as< double* >( ) = later;
		*Address{ engine }.add( m_start_time ).as< double* >( )   = later;
		engine->m_accumulated_time                                = total;

		// check again.
		if( m_frame_ready( engine, total, target ) ) {
			timing.m_now         = later;
			timing.m_accumulated = total;
			timing.m_target      = target ? *target : 0.0f;

			if( !( frame_due( timing ) > 0.0 ) ) {
				start_frame( later, marked );
				return true;
			}
		}

		// still short (it never should be): "not yet", and the engine's next call decides.
		return not_yet( total, target );
	}

	// what the latency rows ask of this frame: whether a vendor's path runs, and in marked whether its frames are
	// marked.
	bool FrameLimiter::follow_latency_rows( bool low_latency, bool& marked ) noexcept {
		// the presenting thread times its Presents and raises its priority only while Low latency is on; the game
		// thread follows here.
		m_timing.m_enabled.store( low_latency, std::memory_order_relaxed );
		m_timing.m_raise_priority.store( low_latency, std::memory_order_relaxed );
		update_priority( low_latency );

		// the vendor's path the Video page's rows chose, where the client's Vulkan layer has it, whether or not Low
		// latency is on. forced pacing (p2sr_pacing_test) keeps the client's.
		VulkanLayer& layer  = vulkan_layer( );
		const bool   forced = m_forced_interval > 0.0;
		layer.set_low_latency( !forced );

		const latency_path_t path   = forced ? latency_path_t::client : layer.path( );
		const bool           vendor = path != latency_path_t::client;
		m_path.store( path, std::memory_order_relaxed );

		// frames are marked while the vendor's path runs or its timings are collected.
		marked = ( low_latency || vendor ) && layer.marking( );

		// the client's pacing steps aside meanwhile: the two would only add their waits.
		const bool pacing = low_latency && !vendor;

		if( !pacing && ( m_seen_presents || m_pacer.interval( ) > 0.0 ) ) {
			m_pacer.reset( );
			m_seen_presents    = 0;
			m_last_returned_ns = 0;
			m_pace_ms.store( 0.0f, std::memory_order_relaxed );
		}

		return vendor;
	}

	void FrameLimiter::update_priority( bool raise ) noexcept {
		if( raise == m_priority_wanted )
			return;

		m_priority_wanted = raise;

		if( raise ) {
			m_priority = os::raise_thread_priority( );
			return;
		}

		os::restore_thread_priority( m_priority );
		m_priority = { };
	}

	// the driver's wait, once a frame, before the input the frame reads. true when it took longer than the loop's own
	// turn: the loop then reads input again first, as after the limiter's long waits.
	bool FrameLimiter::driver_wait( ) noexcept {
		m_vendor_slept      = true;
		const double before = m_float_time( );

		// while no Present comes (a load) nothing waits.
		if( !presents_recent( ) || !vulkan_layer( ).sleep( ) )
			return false;

		if( !( m_float_time( ) - before > m_call_gap.value( ) + call_gap_t::minimum_split ) )
			return false;

		m_paced.fetch_add( 1, std::memory_order_relaxed );
		m_returned_at = m_float_time( );

		return true;
	}

	bool FrameLimiter::presents_recent( ) const noexcept {
		const std::int64_t returned = m_timing.m_returned_ns.load( std::memory_order_relaxed );
		return returned && steady_ns( ) - returned <= stale_ns;
	}

	// the shortest time between two frame starts now; 0: no pacing.
	double FrameLimiter::pace( ) noexcept {
		if( m_forced_interval > 0.0 ) {
			m_pace_ms.store( static_cast< float >( m_forced_interval * 1000.0 ), std::memory_order_relaxed );
			return m_forced_interval;
		}

		// has the presenting thread timed a new Present?
		const std::uint32_t presents = m_timing.m_presents.load( std::memory_order_acquire );

		if( presents != m_seen_presents ) {
			const std::int64_t  returned = m_timing.m_returned_ns.load( std::memory_order_relaxed );
			const std::int64_t  held     = m_timing.m_held_ns.load( std::memory_order_relaxed );
			const std::uint32_t count    = m_seen_presents ? presents - m_seen_presents : 1;

			// the time between two Presents, over all that came since the last look.
			double since = 0.0;
			if( m_last_returned_ns && returned > m_last_returned_ns )
				since = static_cast< double >( returned - m_last_returned_ns ) / nanoseconds_per_second / count;

			m_pacer.present( static_cast< double >( held ) / nanoseconds_per_second, since );
			m_seen_presents    = presents;
			m_last_returned_ns = returned;
		}

		// no Present for a while (a load): start over.
		else if( m_last_returned_ns && steady_ns( ) - m_last_returned_ns > stale_ns ) {
			m_pacer.reset( );
			m_last_returned_ns = 0;
		}

		m_pace_ms.store( static_cast< float >( m_pacer.interval( ) * 1000.0 ), std::memory_order_relaxed );
		return m_pacer.interval( );
	}

	void FrameLimiter::wait_for( double seconds ) noexcept {
		const std::chrono::duration< double > duration{ seconds };
		m_wait.until( os::wait_clock_t::now( ) + std::chrono::duration_cast< os::wait_duration_t >( duration ) );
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

	// -- the arithmetic --

	float min_fresh_time( float target ) noexcept {
		if( !std::isfinite( target ) || target <= 0.0f )
			return engine_min_frame_time;

		return std::min( target, engine_min_frame_time );
	}

	double frame_due( const frame_timing_t& timing ) noexcept {
		const double now         = timing.m_now;
		const float  accumulated = timing.m_accumulated;
		const float  target      = timing.m_target;
		if( !std::isfinite( now ) || !std::isfinite( accumulated ) )
			return 0.0;

		double due = 0.0;

		// the rest of fps_max's interval.
		const bool capped = timing.m_precise && std::isfinite( target ) && target > 0.0f;
		if( capped && accumulated < target )
			due = now + static_cast< double >( target ) - static_cast< double >( accumulated );

		// the pacing's interval after the last frame started.
		const bool paced = std::isfinite( timing.m_pace_interval ) && timing.m_pace_interval > 0.0;
		if( paced && timing.m_last_start > 0.0 )
			due = std::max( due, timing.m_last_start + timing.m_pace_interval );

		// the new time, in the float the host call passes (host_frame_time): waiting for the rest keeps the carry from
		// being counted twice; rounding the frame time up would count it anyway.
		if( std::isfinite( timing.m_carried ) && timing.m_carried > 0.0f ) {
			const float fresh   = host_frame_time( accumulated, timing.m_carried );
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
		if( !enabled || target <= 0.0f )
			return 0.0f;

		if( !std::isfinite( target ) || !std::isfinite( elapsed ) )
			return 0.0f;

		// a little late is carried; a hitch isn't.
		if( elapsed >= target && elapsed < target * 1.10f )
			return elapsed - target;

		return 0.0f;
	}

	float host_frame_time( float accumulated, float carried ) noexcept {
		// the carry is the part of the interval the previous frame already counted; what is left is the real time since
		// that frame started.
		if( !std::isfinite( carried ) || carried <= 0.0f )
			return accumulated;

		const float real = accumulated - carried;
		return real > 0.0f ? real : 0.0f;
	}

}
