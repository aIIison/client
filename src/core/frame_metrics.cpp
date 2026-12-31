#include "frame_metrics.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <utility>
#include <vector>

namespace p2sr {

	// -- switching it on and off --

	void FrameMetrics::set_tracing( bool tracing_enabled ) {
		if( tracing_enabled ) {
			const std::lock_guard lock{ m_samples_mutex };

			if( m_samples.empty( ) )
				m_samples.resize( capacity );

			m_trace_frame = m_next_frame;
			start_timing( );
		}

		m_tracing.store( tracing_enabled, std::memory_order_relaxed );
	}

	void FrameMetrics::set_live( bool live ) noexcept {
		if( live == m_live.load( std::memory_order_relaxed ) )
			return;

		if( live ) {
			// a trace that runs keeps its own start.
			if( !collecting( ) )
				start_timing( );

			m_live_frames = { };
			m_live_count  = 0;
		}

		m_live.store( live, std::memory_order_relaxed );
	}

	// timing starts with the next full frame.
	void FrameMetrics::start_timing( ) noexcept {
		m_current.m_start_qpc = 0;
		m_last_input          = 0;
		m_trace_start.store( Qpc::now( ), std::memory_order_release );
	}

	// -- the game thread's moments --

	void FrameMetrics::record_frame( ) noexcept {
		// dormant unless a trace or a live reader is on.
		if( !collecting( ) ) {
			m_current.m_start_qpc = 0;
			return;
		}

		const Qpc::tick_t now = Qpc::now( );

		// the first collected frame only says when the next one started.
		if( m_current.m_start_qpc )
			finish_frame( now );

		m_current             = sample_t{ };
		m_current.m_frame     = m_next_frame++;
		m_current.m_start_qpc = now;
	}

	void FrameMetrics::finish_frame( Qpc::tick_t now ) noexcept {
		// a live reader's frame waits for its present and display.
		if( m_live.load( std::memory_order_relaxed ) )
			m_live_frames[ m_current.m_frame % live_frames ] = { m_current.m_frame, m_current.m_input_qpc };

		if( !tracing( ) ) {
			attach_presents( false );
			return;
		}

		// what the frame was like.
		sample_t sample         = m_current;
		sample.m_qpc            = now;
		sample.m_frame_ms       = Qpc::milliseconds( now - m_current.m_start_qpc );
		sample.m_simulating     = m_simulating.load( std::memory_order_relaxed );
		sample.m_coop           = m_coop.load( std::memory_order_relaxed );
		sample.m_mouse_messages = m_counting_mouse ? m_current.m_mouse_messages : -1;

		take_shadow_work( sample );

		// a full buffer loses its oldest sample.
		const std::lock_guard lock{ m_samples_mutex };
		m_samples[ m_cursor ] = sample;
		m_cursor              = ( m_cursor + 1 ) % capacity;
		m_count               = std::min( m_count + 1, capacity );
		m_last_frame          = sample.m_frame;

		attach_presents( true );
	}

	// the shadow work done since the previous rendered frame.
	void FrameMetrics::take_shadow_work( sample_t& sample ) noexcept {
		const std::lock_guard lock{ m_pending_mutex };

		sample.m_shadow_ms      = m_pending_shadow_ms;
		sample.m_shadow_updates = m_pending_shadow_updates;
		sample.m_shadow_hits    = m_pending_shadow_hits;

		m_pending_shadow_ms      = 0.0;
		m_pending_shadow_updates = 0;
		m_pending_shadow_hits    = 0;
	}

	void FrameMetrics::record_input( ) noexcept {
		if( collecting( ) )
			m_last_input = Qpc::now( );
	}

	void FrameMetrics::record_render_start( ) noexcept {
		if( collecting( ) )
			m_current.m_input_qpc = m_last_input;
	}

	void FrameMetrics::record_render_end( ) noexcept {
		if( !collecting( ) || !m_current.m_start_qpc )
			return;

		m_current.m_render_end_qpc = Qpc::now( );

		// full only while nothing presents; the frame then has no present.
		m_handoffs.push( handoff_t{ m_current.m_frame, m_current.m_render_end_qpc } );
	}

	void FrameMetrics::record_mouse_message( ) noexcept {
		if( collecting( ) )
			++m_current.m_mouse_messages;
	}

	void FrameMetrics::record_shadow_update( double milliseconds, bool cache_hit ) noexcept {
		if( !tracing( ) )
			return;

		const std::lock_guard lock{ m_pending_mutex };
		m_pending_shadow_ms += milliseconds;
		++m_pending_shadow_updates;

		if( cache_hit )
			++m_pending_shadow_hits;
	}

	// -- the presenting and display threads' moments --

	std::uint32_t FrameMetrics::present_frame( Qpc::tick_t called ) noexcept {
		if( !collecting( ) )
			return 0;

		// let go of frames handed over before this trace, whose presents weren't timed.
		const Qpc::tick_t trace_start = m_trace_start.load( std::memory_order_acquire );
		handoff_t*        handoff     = m_handoffs.front( );

		while( handoff && handoff->m_render_end < trace_start ) {
			m_handoffs.pop( );
			handoff = m_handoffs.front( );
		}

		// a present no rendered frame asked for (a load's): it keeps no frame.
		if( !handoff || handoff->m_render_end > called )
			return 0;

		const std::uint32_t frame = handoff->m_frame;
		m_handoffs.pop( );

		return frame;
	}

	void FrameMetrics::record_present( std::uint32_t frame, Qpc::tick_t called, Qpc::tick_t returned ) noexcept {
		if( frame )
			m_presents.push( present_t{ frame, called, returned } );
	}

	void FrameMetrics::record_displayed( std::uint32_t frame, Qpc::tick_t displayed ) noexcept {
		if( frame )
			m_displays.push( present_t{ frame, 0, displayed } );
	}

	// -- back on the game thread --

	void FrameMetrics::attach_presents( bool tracing ) noexcept {
		while( const present_t* present = m_presents.front( ) ) {
			attach( *present, tracing );
			m_presents.pop( );
		}

		while( const present_t* displayed = m_displays.front( ) ) {
			attach( *displayed, tracing );
			m_displays.pop( );
		}
	}

	void FrameMetrics::attach( const present_t& present, bool tracing ) noexcept {
		if( m_live.load( std::memory_order_relaxed ) )
			attach_live( present );

		// a trace keeps it with its frame.
		if( !tracing )
			return;

		// samples hold consecutive frames, the newest just before m_cursor.
		const std::uint32_t age = m_last_frame - present.m_frame;

		if( age >= m_count )
			return;

		sample_t& sample = m_samples[ ( m_cursor + capacity - 1 - age ) % capacity ];

		if( sample.m_frame != present.m_frame )
			return;

		// a present, or the time its frame was shown.
		if( present.m_called ) {
			sample.m_present_qpc   = present.m_called;
			sample.m_presented_qpc = present.m_returned;
		}
		else
			sample.m_displayed_qpc = present.m_returned;
	}

	Qpc::tick_t FrameMetrics::live_input( std::uint32_t frame ) const noexcept {
		// a newer frame may have its place.
		const live_frame_t& kept = m_live_frames[ frame % live_frames ];
		return kept.m_frame == frame ? kept.m_input : 0;
	}

	void FrameMetrics::attach_live( const present_t& present ) noexcept {
		const Qpc::tick_t before = live_input( present.m_frame - 1 );
		const Qpc::tick_t input  = live_input( present.m_frame );
		if( !before || !input )
			return;

		if( present.m_returned < input || m_live_count >= live_readings )
			return;

		// a click comes at any moment between two reads and waits for the second: half the time between them on average.
		const Qpc::tick_t made = before + ( input - before ) / 2;

		latency_reading_t& reading = m_live_readings[ m_live_count++ ];
		reading.m_ms               = static_cast< float >( Qpc::milliseconds( present.m_returned - made ) );
		reading.m_kind             = present.m_called ? latency_kind_t::to_present : latency_kind_t::to_screen;
	}

	// -- what was recorded --

	std::size_t FrameMetrics::take_latencies( latency_reading_t* out, std::size_t max ) noexcept {
		const std::size_t count = std::min< std::size_t >( m_live_count, max );
		std::copy_n( m_live_readings.begin( ), count, out );
		m_live_count = 0;

		return count;
	}

	double FrameMetrics::sample_t::input_to_present_ms( ) const noexcept {
		if( !m_input_qpc || !m_presented_qpc || m_presented_qpc < m_input_qpc )
			return -1.0;

		return Qpc::milliseconds( m_presented_qpc - m_input_qpc );
	}

	double FrameMetrics::sample_t::input_to_display_ms( ) const noexcept {
		if( !m_input_qpc || !m_displayed_qpc || m_displayed_qpc < m_input_qpc )
			return -1.0;

		return Qpc::milliseconds( m_displayed_qpc - m_input_qpc );
	}

	std::size_t FrameMetrics::count( ) const noexcept {
		const std::lock_guard lock{ m_samples_mutex };
		return m_count;
	}

	std::vector< FrameMetrics::sample_t > FrameMetrics::kept_samples( ) const {
		const std::lock_guard lock{ m_samples_mutex };

		std::vector< sample_t > samples;
		samples.reserve( m_count );

		// a full buffer's oldest sample is the next one overwritten.
		const std::size_t start = m_count == capacity ? m_cursor : 0;

		for( std::size_t index = 0; index < m_count; ++index )
			samples.push_back( m_samples[ ( start + index ) % capacity ] );

		return samples;
	}

	bool FrameMetrics::dump( const std::string& path ) const {
		// a copy, so nothing waits on the disk.
		const std::vector< sample_t > samples = kept_samples( );

		// the path is UTF-8, like every path in the client.
		std::ofstream output( std::filesystem::u8path( path ), std::ios::trunc );

		if( !output )
			return false;

		// the columns' names, then a row for each frame.
		output << "qpc,frame_ms,shadow_ms,shadow_updates,shadow_cache_hits,simulating,coop,frame,frame_start_qpc,input_"
		          "qpc,render_end_qpc,present_qpc,presented_qpc,input_to_present_ms,"
		          "mouse_messages,displayed_qpc,input_to_display_ms\n"
		       << std::fixed << std::setprecision( 6 );

		for( const sample_t& sample : samples ) {
			output << sample.m_qpc << ',' << sample.m_frame_ms << ',' << sample.m_shadow_ms << ','
			       << sample.m_shadow_updates << ',' << sample.m_shadow_hits << ',' << ( sample.m_simulating ? 1 : 0 )
			       << ',' << ( sample.m_coop ? 1 : 0 ) << ',' << sample.m_frame << ',' << sample.m_start_qpc << ','
			       << sample.m_input_qpc << ',' << sample.m_render_end_qpc << ',' << sample.m_present_qpc << ','
			       << sample.m_presented_qpc << ',' << sample.input_to_present_ms( ) << ',' << sample.m_mouse_messages
			       << ',' << sample.m_displayed_qpc << ',' << sample.input_to_display_ms( ) << '\n';
		}

		return output.good( );
	}

	frame_summary_t FrameMetrics::summary( ) const {
		std::vector< double >   frame_ms;
		std::vector< double >   latency_ms;
		std::vector< double >   display_ms;
		std::vector< unsigned > mouse_messages;

		for( const sample_t& sample : kept_samples( ) ) {
			// an older trace's.
			if( sample.m_frame < m_trace_frame )
				continue;

			frame_ms.push_back( sample.m_frame_ms );

			// what this frame has: its input's age when presented and when shown, and its mouse messages.
			const double latency = sample.input_to_present_ms( );
			const double display = sample.input_to_display_ms( );

			if( latency >= 0.0 )
				latency_ms.push_back( latency );

			if( display >= 0.0 )
				display_ms.push_back( display );

			if( sample.m_mouse_messages >= 0 )
				mouse_messages.push_back( static_cast< unsigned >( sample.m_mouse_messages ) );
		}

		return summarize_frames( std::move( frame_ms ), std::move( latency_ms ), std::move( display_ms ),
		                         mouse_messages );
	}

}
