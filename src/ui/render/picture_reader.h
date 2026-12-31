#pragma once

#include "job_queue.h"
#include "ui_image.h"

#include <array>
#include <mutex>
#include <string>

// reads a picture's file on a thread of its own before a document shows it: one as large as the screen takes 20 ms to
// decode, which the frame that draws it first would wait for.
namespace p2sr {
	class PictureReader {
	public:
		// whether the file is read, or can't be; until then it is on its way. two are kept, as the main menu goes on
		// through its pictures behind a screen that shows a chamber's: asking for a third drops the oldest. game thread.
		bool ready( const std::string& file );

		// the renderer takes the picture, once. false when it isn't this file's.
		bool take( const std::string& file, image_t& picture );

		// ends the thread.
		void stop( );

	private:
		struct read_t {
			std::string m_file;        // empty for none
			bool        m_ready{ };    // it was read
			image_t     m_picture{ };  // what came of it, empty for a file that can't be read
		};

		// the thread's.
		void read( const std::string& file );

		// the one kept for the file, or null. under the mutex.
		read_t* find( const std::string& file ) noexcept;

		std::mutex              m_mutex;
		std::array< read_t, 2 > m_reads;  // the newest first

		// last, so its thread ends before what it writes to.
		JobQueue m_worker;
	};

	// a picture's file as the renderer draws it. false when there is none, or it is no picture. any thread.
	bool read_picture_file( const std::string& file, image_t& picture );
}
