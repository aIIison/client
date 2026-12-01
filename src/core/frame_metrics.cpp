#include "frame_metrics.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <vector>

namespace p2sr {

	void FrameMetrics::set_tracing( bool tracing_enabled ) {
		if( tracing_enabled ) {
			std::lock_guard< std::mutex > lock( m_samples_mutex );
			if( m_samples.empty( ) )
				m_samples.resize( capacity );
		}

		m_tracing.store( tracing_enabled, std::memory_order_relaxed );
	}

	void FrameMetrics::record_frame( ) noexcept {
		// leave diagnostics completely dormant unless the trace is on.
		// the first collected frame establishes a timestamp and is omitted.
		if( !collecting( ) ) {
			m_last_qpc = 0;
			return;
		}

		const Qpc::tick_t now      = Qpc::now( );
		const Qpc::tick_t previous = m_last_qpc;
		m_last_qpc                 = now;
		if( previous == 0 )
			return;

		sample_t sample;
		sample.m_qpc        = now;
		sample.m_frame_ms   = Qpc::milliseconds( now - previous );
		sample.m_simulating = m_simulating.load( std::memory_order_relaxed );
		sample.m_coop       = m_coop.load( std::memory_order_relaxed );

		// fold shadow work accumulated since the previous rendered frame.
		{
			std::lock_guard< std::mutex > pending_lock( m_pending_mutex );
			sample.m_shadow_ms       = m_pending_shadow_ms;
			sample.m_shadow_updates  = m_pending_shadow_updates;
			sample.m_shadow_hits     = m_pending_shadow_hits;
			m_pending_shadow_ms      = 0.0;
			m_pending_shadow_updates = 0;
			m_pending_shadow_hits    = 0;
		}

		// append in constant time and overwrite only the oldest full-buffer sample.
		std::lock_guard< std::mutex > sample_lock( m_samples_mutex );
		m_samples[ m_cursor ] = sample;
		m_cursor              = ( m_cursor + 1 ) % capacity;
		m_count               = std::min( m_count + 1, capacity );
	}

	void FrameMetrics::record_shadow_update( double milliseconds, bool cache_hit ) noexcept {
		if( !collecting( ) )
			return;

		std::lock_guard< std::mutex > lock( m_pending_mutex );
		m_pending_shadow_ms += milliseconds;
		++m_pending_shadow_updates;
		if( cache_hit )
			++m_pending_shadow_hits;
	}

	bool FrameMetrics::dump( const std::string& path ) const {
		// freeze a chronological copy, then perform slow file I/O after unlocking.
		std::vector< sample_t > samples;
		{
			std::lock_guard< std::mutex > lock( m_samples_mutex );
			samples.reserve( m_count );
			const size_t start = m_count == capacity ? m_cursor : 0;
			for( size_t index = 0; index < m_count; ++index )
				samples.push_back( m_samples[ ( start + index ) % capacity ] );
		}

		// the path is UTF-8, like every path in the client.
		std::ofstream output( std::filesystem::u8path( path ), std::ios::trunc );
		if( !output )
			return false;

		output << "qpc,frame_ms,shadow_ms,shadow_updates,shadow_cache_hits,simulating,coop\n"
		       << std::fixed << std::setprecision( 6 );
		for( const sample_t& sample : samples ) {
			output << sample.m_qpc << ',' << sample.m_frame_ms << ',' << sample.m_shadow_ms << ','
			       << sample.m_shadow_updates << ',' << sample.m_shadow_hits << ',' << ( sample.m_simulating ? 1 : 0 ) << ','
			       << ( sample.m_coop ? 1 : 0 ) << '\n';
		}
		return output.good( );
	}

	size_t FrameMetrics::count( ) const noexcept {
		std::lock_guard< std::mutex > lock( m_samples_mutex );
		return m_count;
	}

}
