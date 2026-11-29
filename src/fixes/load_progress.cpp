#include "load_progress.h"

#include "address.h"
#include "fixes_signatures.h"
#include "load_trace.h"

namespace p2sr {

	LoadProgress* LoadProgress::m_instance{ };

	bool progress_repaint_due( double now_ms, double last_ms, int max_per_second ) noexcept {
		if( max_per_second <= 0 || last_ms < 0.0 )
			return true;

		return now_ms - last_ms >= 1000.0 / max_per_second;
	}

	LoadProgress::~LoadProgress( ) {
		remove( );
	}

	bool LoadProgress::install( const portal2_modules_t& modules ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || m_update.installed( ) || !modules.m_engine || !game || !game->engine_vgui_update_progress )
			return false;

		// the method has exactly one vtable entry: CEngineVGui's.
		const Address update = modules.m_engine.find( game->engine_vgui_update_progress );
		void**        slot   = modules.m_engine.unique_slot( update );
		if( !slot )
			return false;

		m_instance = this;
		if( !m_update.install( slot, reinterpret_cast< void* >( &UpdateProgressBar ) ) ) {
			m_instance = nullptr;
			return false;
		}
		return true;
	}

	void LoadProgress::remove( ) {
		m_update.remove( );
		m_max_fps.store( 0, std::memory_order_relaxed );
		if( m_instance == this )
			m_instance = nullptr;
	}

	// the engine calls it on the main thread only (it checks first), so the
	// last repaint time needs no synchronisation.
	void P2SR_THISCALL_HOOK LoadProgress::UpdateProgressBar( void* self P2SR_EDX, int progress ) {
		LoadProgress* load     = m_instance;
		const auto    original = load ? load->m_update.previous< update_fn_t >( ) : nullptr;
		if( !original )
			return;

		const int max_fps = load->m_max_fps.load( std::memory_order_relaxed );
		if( max_fps <= 0 ) {
			original( self, progress );
			return;
		}

		const double now = load_clock_ms( );
		if( !progress_repaint_due( now, load->m_last_ms, max_fps ) ) {
			load->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return;
		}

		load->m_last_ms = now;
		load->m_painted.fetch_add( 1, std::memory_order_relaxed );
		original( self, progress );
	}

}
