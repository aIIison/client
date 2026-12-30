#include "frame_limiter.h"

#include "abi.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/globals.h"
#include "engine/engine.h"
#include "report.h"
#include "stack.h"
#include "tier0/platform.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace p2sr {

	// the patched site has no ordinary callable ABI, so the per-compiler register thunk (os/abi.h) keeps the displaced
	// frame's registers and hands them to a normal C++ function.
	__register_thunk( FrameCompleteHook, p2sr_frame_complete_dispatch )

	extern "C" void p2sr_frame_complete_dispatch( os::registers_t* registers ) {
		FrameCompleteDispatch( sdk::CEngine::at_frame_tail( *registers ),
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

		// a time of the steady clock in seconds.
		double seconds( std::int64_t ns ) noexcept {
			return static_cast< double >( ns ) / nanoseconds_per_second;
		}

		double steady_seconds( ) noexcept {
			return seconds( os::steady_ns( ) );
		}

		// the check's "not yet". the engine's 1 ms sleep while 2.25 ms remain reads the target less the interval:
		// nothing remains for it.
		bool not_yet( float interval, float* target ) noexcept {
			if( target && *target > interval )
				*target = interval;

			return false;
		}
	}

	// -- set-up --

	FrameLimiter::FrameLimiter( )
	    : Feature{ "frame_limiter",
	               "carry fps_max deadline overshoot instead of dropping it, and wait for the next frame on a "
	               "high-resolution timer and a short spin instead of the engine's sleeps and spin" } {
		row( "Frame rate & latency", "Steadier frame limiter", "Runs the game right at your FPS cap." );
		performance( );
		goes_in( stage_t::first_frame );
	}

	FrameLimiter::~FrameLimiter( ) {
		remove( );
	}

	void FrameLimiter::install( ) {
		if( !install_carry( ) ) {
			fail( "frame-limiter signature mismatch" );
			return;
		}

		// the carry works without the wait.
		install_wait( );
		client( ).require( wait_available( ),
		                   "frame_limiter: the fps_max check or tier0's Plat_FloatTime wasn't found on this build; the "
		                   "engine's own wait holds the cap" );
	}

	bool FrameLimiter::install_carry( ) {
		// a carry goes through the call of the host frame too: it would otherwise be simulated twice, and game time
		// would run ahead of real time by the overshoot, about 2% at fps_max 300.
		const marked_code_t clear      = sdk::CEngine::frame_tail.find( ).mark( 1 );
		const marked_code_t host_frame = sdk::CEngine::host_frame_call.find( ).mark( 1 );
		if( !clear.m_start || !sdk::engine( ).contains( host_frame.lead( ) ) )
			return false;

		const auto*                       bytes = clear.m_start.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > clears( bytes, bytes + clear.m_size );

		// nothing is carried yet.
		m_instance = this;
		m_carried  = 0.0f;

		// the host call first: a carry must never reach a frame time unchecked.
		return m_HostFrame.install_at_call< &HostFrame >( host_frame ) &&
		       m_frame_complete.install( clear.m_start.as< void* >( ), clears,
		                                 reinterpret_cast< void* >( &FrameCompleteHook ) );
	}

	// the precise wait and the pacing. optional: without the fps_max check and tier0's clock the engine's own wait
	// holds the cap.
	void FrameLimiter::install_wait( ) {
		const marked_code_t ready = sdk::CEngine::frame_ready_call.find( ).mark( 1 );
		if( !sdk::engine( ).contains( ready.lead( ) ) || !&sdk::Plat_FloatTime )
			return;

		// the render thread may present a frame from the moment its drawing is recorded.
		game( ).set_frame_recorded( [] { vulkan_layer( ).frame_recorded( ); } );

		// without the client's clock the pacing doesn't know which frames simulate.
		m_globals = &sdk::gpGlobals;

		// the check waits from its first call on.
		m_wait.open( );
		m_FrameReady.install_at_call< &FrameReady >( ready );
	}

	void FrameLimiter::remove( ) {
		if( wait_available( ) ) {
			game( ).set_frame_recorded( nullptr );
			vulkan_layer( ).frame_ends( ).set_pacing( false );
		}

		m_FrameReady.remove( );

		// the tail first, so no carry is left for a host call without the fix.
		m_frame_complete.remove( );
		m_HostFrame.remove( );
		m_carried = 0.0f;

		// nothing asks for anything any more.
		m_low_latency.store( false, std::memory_order_relaxed );
		m_timing.m_enabled.store( false, std::memory_order_relaxed );
		m_timing.m_raise_priority.store( false, std::memory_order_relaxed );

		// forget what the last frames left.
		m_last_start   = 0.0;
		m_ready_at     = 0.0;
		m_returned_at  = 0.0;
		m_call_gap     = call_gap_t{ };
		m_vendor_slept = false;
		m_vendor_frame = false;
		m_path.store( latency_path_t::client, std::memory_order_relaxed );
		m_wait.close( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	std::string FrameLimiter::detail( ) const {
		if( !wait_available( ) )
			return { };

		char         text[ 96 ]{ };
		const double margin = static_cast< double >( m_wait.margin( ).count( ) ) / 1000.0;
		std::snprintf( text, sizeof( text ), "precise wait, %llu frames held, spin margin %.0f us",
		               static_cast< unsigned long long >( m_waits.load( std::memory_order_relaxed ) ), margin );

		return text;
	}

	void FrameLimiter::report( Report& report ) const {
		const bool        precise = on( ) && wait_available( );
		const char* const word    = precise ? "precise" : "fallback";

		report.state( "frame_limiter", on( ) ? word : state_word( ) );
		report.value( "carry", precise );
	}

	// -- the frame's end and its host call --

	void FrameCompleteDispatch( void* host_state, void* caller_frame ) {
		FrameLimiter* limiter = FrameLimiter::m_instance;
		auto*         engine  = static_cast< sdk::CEngine* >( host_state );
		const Stack   caller{ caller_frame };

		// carry only where the fps_max check is hooked: it holds the next frame until enough new time has passed. the
		// engine's own check would start that frame early.
		const float target  = sdk::CEngine::target_interval( caller );
		const bool  carries = limiter && limiter->on( ) && limiter->wait_available( );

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

	void FrameLimiter::HostFrame( float accumulated ) {
		FrameLimiter* limiter = m_instance;
		if( !limiter ) {
			m_HostFrame.original( accumulated );
			return;
		}

		const float carried = limiter->m_carried;
		limiter->m_carried  = 0.0f;
		m_HostFrame.original( host_frame_time( accumulated, carried ) );
	}

	// -- the fps_max check --

	bool FrameLimiter::FrameReady( sdk::CEngine* engine, float accumulated, float* target ) {
		FrameLimiter* limiter = m_instance;
		return limiter ? limiter->frame_ready( engine, accumulated, target )
		               : m_FrameReady.original( engine, accumulated, target );
	}

	bool FrameLimiter::frame_ready( sdk::CEngine* engine, float accumulated, float* target ) noexcept {
		// the engine's own answer, and what the rows ask for.
		const bool ready       = m_FrameReady.original( engine, accumulated, target );
		const bool precise     = on( );
		const bool low_latency = m_low_latency.load( std::memory_order_relaxed );
		bool       marked{ };
		const bool vendor = follow_latency_rows( low_latency, marked );

		// this call's time: CEngine::Frame stored it just before the check.
		const double now = engine->m_previous_time;

		// after a "not yet" of ours, the time since it is the outer loop's (messages, input) before this call: learn
		// it.
		if( m_returned_at > 0.0 ) {
			m_call_gap.observe( now - m_returned_at );
			m_returned_at = 0.0;
		}

		if( vendor && !m_vendor_slept && driver_wait( ) )
			return not_yet( accumulated, target );

		frame_timing_t timing{ };
		timing.m_now         = now;
		timing.m_accumulated = accumulated;
		timing.m_target      = target ? *target : 0.0f;
		timing.m_precise     = precise;
		timing.m_paced_start = low_latency && !vendor ? paced_start( ) : 0.0;
		timing.m_carried     = m_carried;

		// how long until the frame is due? a carry from the last frame holds this one too, even with the limiter just
		// switched off or fps_max just changed.
		const bool   holds     = precise || low_latency || m_carried > 0.0f;
		const double due       = holds ? frame_due( timing ) : 0.0;
		const double remaining = due > 0.0 ? due - sdk::Plat_FloatTime( ) : 0.0;

		// nothing to wait for: the engine's answer stands.
		if( !( remaining > 0.0 ) || remaining > max_wait ) {
			if( ready )
				start_frame( now, marked );

			return ready;
		}

		m_waits.fetch_add( 1, std::memory_order_relaxed );

		// is it the pacing that holds this frame?
		if( due == timing.m_paced_start )
			m_paced.fetch_add( 1, std::memory_order_relaxed );

		// far from due: wait until the outer loop's time before it and say "not yet", so the next call reads fresh
		// input and arrives about when the frame is due.
		const double gap = m_call_gap.value( );
		if( remaining > gap + call_gap_t::minimum_split ) {
			wait_for( remaining - gap );
			m_returned_at = sdk::Plat_FloatTime( );

			return not_yet( accumulated, target );
		}

		wait_for( remaining );

		// close to due, and waited for: make the call the engine would make now, in this one, so the frame starts on
		// time. it uses the engine's own arithmetic: its time in both fields, and the real time since the last call
		// added to the interval.
		const double later = sdk::Plat_FloatTime( );
		const float  total = accumulate_time( engine->m_accumulated_time, now, later );

		engine->m_current_time     = later;
		engine->m_previous_time    = later;
		engine->m_accumulated_time = total;

		// check again.
		if( m_FrameReady.original( engine, total, target ) ) {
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
		// the vendor's path the Video page's rows chose, where the client's Vulkan layer has it, whether or not Low
		// latency is on. forced pacing (p2sr_pacing_test) keeps the client's.
		VulkanLayer& layer  = vulkan_layer( );
		const bool   forced = m_forced_interval > 0.0;
		layer.set_low_latency( !forced );

		const latency_path_t path   = forced ? latency_path_t::client : layer.path( );
		const bool           vendor = path != latency_path_t::client;
		m_path.store( path, std::memory_order_relaxed );

		// the driver's wait follows the Presents, the client's pacing how the frames end.
		m_timing.m_enabled.store( vendor, std::memory_order_relaxed );

		// both threads' priority goes with Low latency alone.
		m_timing.m_raise_priority.store( low_latency, std::memory_order_relaxed );
		update_priority( low_latency );

		// the client's pacing steps aside for a vendor's path: the two would only add their waits.
		layer.frame_ends( ).set_pacing( low_latency && !vendor );
		learn_frame_ends( );

		// frames are marked while a path runs or its timings are collected.
		marked = ( low_latency || vendor ) && layer.marking( );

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
		const double before = sdk::Plat_FloatTime( );

		// while no Present comes (a load) nothing waits.
		if( !presents_recent( ) || !vulkan_layer( ).sleep( ) )
			return false;

		if( !( sdk::Plat_FloatTime( ) - before > m_call_gap.value( ) + call_gap_t::minimum_split ) )
			return false;

		m_paced.fetch_add( 1, std::memory_order_relaxed );
		m_returned_at = sdk::Plat_FloatTime( );

		return true;
	}

	bool FrameLimiter::presents_recent( ) const noexcept {
		const std::int64_t returned = m_timing.m_returned_ns.load( std::memory_order_relaxed );
		return returned && os::steady_ns( ) - returned <= stale_ns;
	}

	// what the Vulkan layer saw since the last look, and when the game simulates next.
	void FrameLimiter::learn_frame_ends( ) noexcept {
		for( frame_end_t end{ }; vulkan_layer( ).frame_ends( ).take( end ); )
			m_pacer.finished( { end.m_frame, seconds( end.m_submitted ), seconds( end.m_finished ), seconds( end.m_shown ) } );

		// once a frame: the last one started at m_last_start and left this much of a tick.
		if( m_ready_at > 0.0 )
			return;

		m_ready_at  = steady_seconds( );
		m_next_tick = 0.0;

		if( const sdk::CGlobalVarsBase* globals = m_globals ? *m_globals : nullptr ) {
			const double left = 1.0 - static_cast< double >( globals->interpolation_amount );
			const double ago  = sdk::Plat_FloatTime( ) - m_last_start;
			m_next_tick       = m_ready_at - ago + left * static_cast< double >( globals->interval_per_tick );
		}
	}

	// when Low latency starts the next frame, in tier0's clock; 0: at once.
	double FrameLimiter::paced_start( ) noexcept {
		if( m_forced_interval > 0.0 )
			return m_last_start > 0.0 ? m_last_start + m_forced_interval : 0.0;

		const double now   = steady_seconds( );
		const double start = m_pacer.start( vulkan_layer( ).next_frame( ), now, m_next_tick );

		return start > now ? sdk::Plat_FloatTime( ) + ( start - now ) : 0.0;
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
			const std::uint64_t frame   = vulkan_layer( ).frame_begin( );
			const double        started = steady_seconds( );
			m_vendor_frame              = true;

			m_pacer.started( frame, m_ready_at, started, m_next_tick > 0.0 && started >= m_next_tick );
		}

		m_ready_at = 0.0;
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

		// the pacing's start.
		if( std::isfinite( timing.m_paced_start ) )
			due = std::max( due, timing.m_paced_start );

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
