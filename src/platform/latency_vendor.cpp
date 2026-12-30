#include "latency_vendor.h"

namespace p2sr {
	const char* latency_path_name( latency_path_t path ) noexcept {
		switch( path ) {
		case latency_path_t::reflex:
			return "Reflex";
		case latency_path_t::anti_lag:
			return "Anti-Lag 2";
		case latency_path_t::client:
			break;
		}

		return "client pacing";
	}

	latency_choice_t choose_latency_path( const latency_device_t& device ) noexcept {
		if( device.m_low_latency2 && device.m_present_id && device.m_timeline )
			return { latency_path_t::reflex, "" };

		if( device.m_anti_lag )
			return { latency_path_t::anti_lag, "" };

		switch( device.m_vendor ) {
		case vendor_nvidia:
			if( !device.m_low_latency2 )
				return { latency_path_t::client, "the NVIDIA driver has no VK_NV_low_latency2; update it for Reflex" };

			return { latency_path_t::client, device.m_present_id
			                                     ? "the renderer has no timeline semaphores for Reflex"
			                                     : "the NVIDIA driver has no VK_KHR_present_id for Reflex" };
		case vendor_amd:
			return {
			    latency_path_t::client,
			    "the AMD driver has no VK_AMD_anti_lag; Anti-Lag 2 needs Adrenalin 24.9.1 or later, or Mesa 26.3" };
		case vendor_intel:
			return { latency_path_t::client, "Intel GPUs have no Vulkan low-latency extension yet" };
		default:
			break;
		}

		return { latency_path_t::client, "this GPU has no Vulkan low-latency extension" };
	}

	std::uint64_t next_present_id( std::uint64_t last, std::uint64_t frame ) noexcept {
		const std::uint64_t own = frame ? frame_present_id( frame ) : 0;
		return own > last ? own : last + 1;
	}

	std::uint64_t LatencyFrames::begin( ) noexcept {
		m_running           = ++m_last;
		m_running_presented = false;

		return m_running;
	}

	void LatencyFrames::recorded( std::int64_t now ) noexcept {
		// a frame its own thread presented is done; the render thread gets
		// the rest. a full ring means no Present takes them: drop this one.
		if( m_running && !m_running_presented )
			m_recorded.push( { m_running, now } );
	}

	void LatencyFrames::end( ) noexcept {
		m_running = 0;
	}

	std::uint64_t LatencyFrames::present( bool game_thread, std::int64_t now ) noexcept {
		if( game_thread ) {
			if( !m_running || m_running_presented )
				return 0;

			// no other thread presents now: nobody else takes what recorded( ) left.
			while( m_recorded.front( ) )
				m_recorded.pop( );

			m_running_presented = true;
			return m_running;
		}

		// the oldest frame that was recorded recently enough to still be waiting.
		while( const recorded_t* recorded = m_recorded.front( ) ) {
			const recorded_t frame = *recorded;
			m_recorded.pop( );

			if( now - frame.m_at <= stale_ns )
				return frame.m_frame;
		}

		return 0;
	}

	std::uint64_t PresentHandoff::hand( handed_frames_t frames ) noexcept {
		const std::uint64_t sequence = m_handed.load( std::memory_order_relaxed ) + 1;
		m_handed.store( sequence, std::memory_order_relaxed );

		// nobody takes them (a full ring): start over from this one.
		if( !m_ring.push( { sequence, frames } ) )
			resync( sequence + 1 );

		return sequence;
	}

	void PresentHandoff::resync( std::uint64_t first_valid ) noexcept {
		m_first_valid.store( first_valid, std::memory_order_release );
	}

	std::uint64_t PresentHandoff::next_frame( ) noexcept {
		const std::uint64_t first_valid = m_first_valid.load( std::memory_order_acquire );
		const handed_t*     handed      = m_ring.front( );

		return handed && handed->m_sequence >= first_valid ? handed->m_frames.m_frame : 0;
	}

	handed_frames_t PresentHandoff::take( ) noexcept {
		const std::uint64_t first_valid = m_first_valid.load( std::memory_order_acquire );
		while( const handed_t* handed = m_ring.front( ) ) {
			const handed_t present = *handed;
			m_ring.pop( );

			if( present.m_sequence >= first_valid )
				return present.m_frames;
		}

		return { };
	}
}
