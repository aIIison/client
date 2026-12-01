#pragma once

#include "qpc.h"

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

namespace p2sr {

	// lightweight frame metrics: one sample per rendered frame (the engine
	// bridge records them) plus the shadow cache's work, kept only while
	// p2sr_trace collects. dormant otherwise: the sample buffer is allocated
	// when tracing first starts.
	class FrameMetrics {
	public:
		static constexpr size_t capacity{ 1u << 16 };

		void set_tracing( bool tracing );

		bool tracing( ) const noexcept {
			return m_tracing.load( std::memory_order_relaxed );
		}

		bool collecting( ) const noexcept {
			return tracing( );
		}

		void set_simulating( bool simulating ) noexcept {
			m_simulating.store( simulating, std::memory_order_relaxed );
		}

		void set_coop( bool coop ) noexcept {
			m_coop.store( coop, std::memory_order_relaxed );
		}

		void record_frame( ) noexcept;
		void record_shadow_update( double milliseconds, bool cache_hit ) noexcept;

		bool   dump( const std::string& path ) const;
		size_t count( ) const noexcept;

	private:
		struct sample_t {
			Qpc::tick_t  m_qpc{ };
			double       m_frame_ms{ };
			double       m_shadow_ms{ };
			unsigned int m_shadow_updates{ };
			unsigned int m_shadow_hits{ };
			bool         m_simulating{ };
			bool         m_coop{ };
		};

		mutable std::mutex      m_samples_mutex;
		std::vector< sample_t > m_samples;
		size_t                  m_cursor{ };
		size_t                  m_count{ };
		Qpc::tick_t             m_last_qpc{ };

		mutable std::mutex m_pending_mutex;
		double             m_pending_shadow_ms{ };
		unsigned int       m_pending_shadow_updates{ };
		unsigned int       m_pending_shadow_hits{ };

		std::atomic_bool m_tracing{ };
		std::atomic_bool m_simulating{ };
		std::atomic_bool m_coop{ };
	};

}
