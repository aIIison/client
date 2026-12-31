#pragma once

#include "job_queue.h"
#include "ui_image.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

// reads a picture's file on a thread of its own before a document shows it: one as large as the screen takes 20 ms to
// decode, which the frame that draws it first would wait for. PictureUpload then hands it to the graphics card.
namespace p2sr {
	class PictureReader {
	public:
		// whether the picture of a file or a run-time source (ui_images.h) is on the graphics card, or can't be; until then
		// it is on its way. two are kept, as the main menu goes on through its pictures behind a screen that shows a
		// chamber's: asking for a third drops the oldest. game thread.
		bool ready( const std::string& file );

		// the presenting thread's: a picture that is read and not on the graphics card yet, once. false for none, which
		// costs one look at a flag.
		bool next( std::string& file, image_t& picture );

		// it is on the graphics card now, or can't be.
		void sent( const std::string& file );

		// a document has it: the next time it is wanted, it is read again. forget_all: the graphics card lost them.
		void forget( const std::string& file );
		void forget_all( );

		// ends the thread.
		void stop( );

	private:
		enum class state_t : std::uint8_t {
			asked,
			read,
			ready
		};

		struct read_t {
			std::string m_file;  // empty for none
			state_t     m_state{ };
			image_t     m_picture{ };  // while it is read and nobody took it
		};

		// the thread's.
		void read( const std::string& file );

		// the one kept for the file, or null. under the mutex.
		read_t* find( const std::string& file ) noexcept;

		std::mutex              m_mutex;
		std::array< read_t, 2 > m_reads;       // the newest first
		std::atomic< bool >     m_waiting{ };  // one may be there for next( )

		// last, so its thread ends before what it writes to.
		JobQueue m_worker;
	};

	// a picture's file as the renderer draws it. false when there is none, or it is no picture. any thread.
	bool read_picture_file( const std::string& file, image_t& picture );
}
