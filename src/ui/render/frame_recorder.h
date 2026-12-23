#pragma once

#include "d3d9_api.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// p2sr_test_record (test mode only): a recording of the game as the player
// sees it that doesn't slow the game down, for the showcase's footage of the
// performance overlay. p2sr_test_capture saves every frame it's asked
// for at once, stalling the frame on the read back and the disk, so an
// uncapped game drops to the capture's pace. This instead copies the back
// buffer only when the next 1/fps s of wall time is due, starts the copy into
// system memory without waiting for it, maps it a few frames later when the
// GPU is long done, and leaves the file to worker threads, which write it as a
// QOI image (about a quarter of the bytes of a BMP of a game frame, at a speed
// a disk keeps up with). The game runs at its own rate, and the frames play
// back in real time at fps.
//
// Frame n of a recording is <prefix>_<n>.qoi (five digits), n counting 1/fps
// s steps from the start. A step without a frame leaves a gap in the numbers:
// dropped when no copy was free, skipped when no frame was presented in it
// (the game was slower than fps). <prefix>.txt sums it up once the last frame
// is written: the fps, the frames saved, dropped and skipped, how many frames
// the game presented in how many seconds, and its longest frame.
namespace p2sr {
	// rows of 32-bit BGRX pixels (a back buffer's X8R8G8B8, pitch bytes apart)
	// as a QOI image (qoiformat.org, RGB, alpha ignored), appended to out.
	void encode_qoi( const void* pixels, std::uint32_t width, std::uint32_t height, std::int32_t pitch,
	                 std::vector< std::uint8_t >& out );

	// the step of a recording due at elapsed seconds after its start.
	inline std::int64_t record_step( double elapsed, double fps ) noexcept {
		return elapsed <= 0.0 ? 0 : static_cast< std::int64_t >( elapsed * fps );
	}

	class FrameRecorder {
	public:
		// copies in flight or waiting for the disk.
		static constexpr std::size_t slot_count{ 10 };

		// frames between starting a copy and mapping it.
		static constexpr std::uint32_t map_after{ 3 };

		// threads encoding and writing the frames.
		static constexpr std::size_t writer_count{ 3 };

		FrameRecorder( )                                 = default;
		FrameRecorder( const FrameRecorder& )            = delete;
		FrameRecorder& operator=( const FrameRecorder& ) = delete;

		// any thread: record to prefix (a UTF-8 path without the suffix) at
		// fps for seconds (0: until stop). false while the last recording's
		// frames are still being written.
		bool start( const std::string& prefix, double fps, double seconds );
		void stop( ) noexcept;
		bool busy( ) const noexcept;

		// the presenting thread, once a frame after everything is drawn. one
		// atomic load while nothing records.
		void frame( IDirect3DDevice9* device );

		// the presenting thread, before the device resets: lets go of the
		// video memory it holds (the copies in system memory survive a reset).
		void release( ) noexcept;

	private:
		enum class slot_state_t : std::uint8_t {
			free,
			copying,  // the copy was started on m_frame
			ready,    // mapped: a writer may take it
			writing,  // a writer took it
			written,  // the writer is done: unmap it
		};

		struct slot_t {
			IDirect3DSurface9*          m_surface{ };
			std::atomic< slot_state_t > m_state{ slot_state_t::free };
			std::uint64_t               m_frame{ };
			std::int64_t                m_step{ };
			const void*                 m_bits{ };
			std::int32_t                m_pitch{ };
		};

		// what the writer thread shares with the recorder.
		struct shared_t {
			std::array< slot_t, slot_count > m_slots;
			std::string                      m_prefix;
			std::uint32_t                    m_width{ };
			std::uint32_t                    m_height{ };
			std::string                      m_summary;                  // written last, then the writers end
			std::atomic_bool                 m_done{ };                  // set with the summary
			std::atomic< std::size_t >       m_writers{ writer_count };  // the last one out writes the summary
		};

		static void write_frames( std::shared_ptr< shared_t > shared );
		void        begin( IDirect3DDevice9* device );
		void        capture( IDirect3DDevice9* device, std::int64_t step );
		void        service( );
		void        finish( );

		// start/stop requests, guarded by m_mutex; m_requested says one waits.
		mutable std::mutex m_mutex;
		std::atomic_bool   m_requested{ };
		std::atomic_bool   m_active{ };  // recording or still writing
		std::string        m_next_prefix;
		double             m_next_fps{ };
		double             m_next_seconds{ };
		bool               m_stop{ };

		// the presenting thread's. shared with the detached writer thread, which takes its own
		// reference (write_frames), so whichever side lets go last frees the frames.
		std::shared_ptr< shared_t > m_shared;
		IDirect3DSurface9*          m_resolve{ };  // a plain target for a multisampled back buffer
		bool                        m_recording{ };
		double                      m_fps{ };
		double                      m_seconds{ };
		double                      m_started{ };
		std::int64_t                m_last_step{ -1 };
		std::uint64_t               m_frame{ };
		std::uint64_t               m_frames_recorded{ };
		std::uint64_t               m_saved{ };
		std::uint64_t               m_dropped{ };  // steps without a free copy
		std::uint64_t               m_skipped{ };  // steps no frame came in (the game was slower than fps)
		double                      m_longest{ };  // the longest gap between two frames, seconds
		double                      m_last_frame{ };
		double                      m_ended{ };
	};
}
