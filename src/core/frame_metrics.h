#pragma once

#include "frame_latency.h"
#include "frame_summary.h"
#include "qpc.h"
#include "spsc_ring.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace p2sr {

	// lightweight frame metrics: one sample per rendered frame (the engine
	// bridge records them) plus the shadow cache's work, kept only while
	// p2sr_trace collects or a live reader (the HUD's latency readouts,
	// #1207) is on. dormant otherwise: the sample buffer is allocated when
	// tracing first starts, and every record_* call is one relaxed load.
	//
	// each sample is one frame of the game thread, from its first frame
	// stage to the next frame's, with the moments latency is made of
	// (#1161, docs/re/latency.md): the last read of the input before the
	// frame renders, the end of its rendering, its Present on the
	// presenting thread (the render worker with mat_queue_mode 2), and when
	// the driver showed it (#1176, the client's Vulkan layer). a frame hands
	// its number to the presenting thread when it finishes rendering, and
	// the next Present takes the oldest one: frames are presented once each
	// and in order.
	class FrameMetrics {
	public:
		static constexpr size_t capacity{ 1u << 16 };

		void set_tracing( bool tracing );

		bool tracing( ) const noexcept {
			return m_tracing.load( std::memory_order_relaxed );
		}

		bool collecting( ) const noexcept {
			return tracing( ) || m_live.load( std::memory_order_relaxed );
		}

		// the live readers (the HUD's latency readouts, #1207), game thread:
		// while on, frames are timed as for a trace, without its buffer, and
		// each frame's input to present and input to display, the same as a
		// trace's, waits for take_latencies. the newest live_readings are
		// kept between two calls.
		static constexpr std::size_t live_readings{ 32 };

		void        set_live( bool live ) noexcept;
		std::size_t take_latencies( latency_reading_t* out, std::size_t max ) noexcept;

		void set_simulating( bool simulating ) noexcept {
			m_simulating.store( simulating, std::memory_order_relaxed );
		}

		void set_coop( bool coop ) noexcept {
			m_coop.store( coop, std::memory_order_relaxed );
		}

		// whether this trace counts the game thread's mouse messages
		// (platform/mouse_message_count.h); the samples say -1 otherwise.
		// game thread.
		void set_counting_mouse( bool counting ) noexcept {
			m_counting_mouse = counting;
		}

		// game thread: a frame starts (its first frame stage), the game read
		// its input (IInputSystem::PollInputState, several times a frame),
		// the frame starts and ends rendering (FRAME_RENDER_START / _END),
		// and the game thread took one mouse message from its queue.
		void record_frame( ) noexcept;
		void record_input( ) noexcept;
		void record_render_start( ) noexcept;
		void record_render_end( ) noexcept;
		void record_mouse_message( ) noexcept;

		// the presenting thread: the game calls the device's Present (the
		// frame it shows, 0 for none: before the original Present, so the
		// Vulkan layer can carry it to the display), and it returned (DXVK
		// took the frame).
		std::uint32_t present_frame( Qpc::tick_t called ) noexcept;
		void          record_present( std::uint32_t frame, Qpc::tick_t called, Qpc::tick_t returned ) noexcept;

		// the Vulkan layer's display thread (platform/vulkan_layer.h): the
		// driver showed a frame's present (vkWaitForPresentKHR returned).
		void record_displayed( std::uint32_t frame, Qpc::tick_t displayed ) noexcept;

		void record_shadow_update( double milliseconds, bool cache_hit ) noexcept;

		bool   dump( const std::string& path ) const;
		size_t count( ) const noexcept;

		// the frames of the latest trace (since the last set_tracing( true )).
		frame_summary_t summary( ) const;

	private:
		struct sample_t {
			Qpc::tick_t   m_qpc{ };  // the next frame's start: this one's end
			double        m_frame_ms{ };
			double        m_shadow_ms{ };
			unsigned int  m_shadow_updates{ };
			unsigned int  m_shadow_hits{ };
			bool          m_simulating{ };
			bool          m_coop{ };
			std::uint32_t m_frame{ };  // a running number; 0 is none
			Qpc::tick_t   m_start_qpc{ };
			Qpc::tick_t   m_input_qpc{ };       // the last input read before rendering; 0 if none
			Qpc::tick_t   m_render_end_qpc{ };  // 0 if the frame didn't render
			Qpc::tick_t   m_present_qpc{ };     // Present called; 0 if none was paired
			Qpc::tick_t   m_presented_qpc{ };   // Present returned
			Qpc::tick_t   m_displayed_qpc{ };   // the driver showed it; 0 if not known
			std::int32_t  m_mouse_messages{ };  // -1 while not counted

			// from the input read to the present returning, and to the
			// display, in ms; < 0 if either end is missing.
			double input_to_present_ms( ) const noexcept;
			double input_to_display_ms( ) const noexcept;
		};

		// a frame that finished rendering, to the presenting thread.
		struct handoff_t {
			std::uint32_t m_frame{ };
			Qpc::tick_t   m_render_end{ };
		};

		// its present, back to the game thread; m_called 0 for a display time
		// (m_returned).
		struct present_t {
			std::uint32_t m_frame{ };
			Qpc::tick_t   m_called{ };
			Qpc::tick_t   m_returned{ };
		};

		// game thread, under m_samples_mutex: the presents and display times
		// that came back go into their frames' samples.
		void attach_presents( bool tracing ) noexcept;
		void attach( const present_t& present, bool tracing ) noexcept;
		void attach_live( const present_t& present ) noexcept;

		mutable std::mutex      m_samples_mutex;
		std::vector< sample_t > m_samples;
		size_t                  m_cursor{ };
		size_t                  m_count{ };

		// game thread only.
		sample_t      m_current{ };  // the frame running now; m_start_qpc 0 while none
		Qpc::tick_t   m_last_input{ };
		std::uint32_t m_next_frame{ 1 };
		std::uint32_t m_last_frame{ };   // the newest sample's
		std::uint32_t m_trace_frame{ };  // the latest trace's first
		bool          m_counting_mouse{ };

		// game thread to the presenting thread and back; a present before
		// m_trace_start belongs to no frame of this trace.
		SpscRing< handoff_t, 8 >   m_handoffs;
		SpscRing< present_t, 16 >  m_presents;
		SpscRing< present_t, 64 >  m_displays;  // from the layer's display thread
		std::atomic< Qpc::tick_t > m_trace_start{ };

		mutable std::mutex m_pending_mutex;
		double             m_pending_shadow_ms{ };
		unsigned int       m_pending_shadow_updates{ };
		unsigned int       m_pending_shadow_hits{ };

		// the live readers' frames, by number, and their readings; game thread.
		struct live_frame_t {
			std::uint32_t m_frame{ };
			Qpc::tick_t   m_input{ };
		};
		static constexpr std::size_t                   live_frames{ 16 };
		std::array< live_frame_t, live_frames >        m_live_frames{ };
		std::array< latency_reading_t, live_readings > m_live_readings{ };
		std::size_t                                    m_live_count{ };

		std::atomic_bool m_live{ };
		std::atomic_bool m_tracing{ };
		std::atomic_bool m_simulating{ };
		std::atomic_bool m_coop{ };
	};

}
