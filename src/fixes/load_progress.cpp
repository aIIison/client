#include "load_progress.h"

#include "load_trace.h"

namespace p2sr {

	bool progress_repaint_due( double now_ms, double last_ms, int max_per_second ) noexcept {
		if( max_per_second <= 0 || last_ms < 0.0 )
			return true;

		return now_ms - last_ms >= 1000.0 / max_per_second;
	}

	LoadProgress::~LoadProgress( ) {
		remove( );
	}

	bool LoadProgress::install( LoadHooks* hooks ) {
		if( m_hooks || !hooks || !LoadHooks::supported( ) )
			return false;

		m_hooks = hooks;
		m_hooks->set_progress_filter( &due, this );
		return true;
	}

	void LoadProgress::remove( ) {
		if( m_hooks )
			m_hooks->set_progress_filter( nullptr, nullptr );
		m_hooks = nullptr;
		m_max_fps.store( 0, std::memory_order_relaxed );
	}

	// the load hooks call it on the main thread only, so the last repaint
	// time needs no synchronisation.
	bool LoadProgress::due( void* context, std::int32_t ) {
		auto*     load    = static_cast< LoadProgress* >( context );
		const int max_fps = load->m_max_fps.load( std::memory_order_relaxed );
		if( max_fps <= 0 )
			return true;

		const double now = load_clock_ms( );
		if( !progress_repaint_due( now, load->m_last_ms, max_fps ) ) {
			load->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return false;
		}

		load->m_last_ms = now;
		load->m_painted.fetch_add( 1, std::memory_order_relaxed );
		return true;
	}

}
