#pragma once

#include "job_queue.h"
#include "ui_image.h"

#include <mutex>
#include <string>

// reads a picture's file on a thread of its own before a document shows it: one as large as the screen takes 20 ms to
// decode, which the frame that draws it first would wait for.
namespace p2sr {
	class PictureReader {
	public:
		// whether the file is read, or can't be; until then it is on its way. asking for another drops the one before.
		// game thread.
		bool ready( const std::string& file );

		// the renderer takes the picture, once. false when it isn't this file's.
		bool take( const std::string& file, image_t& picture );

		// ends the thread.
		void stop( );

	private:
		// the thread's.
		void read( const std::string& file );

		std::mutex  m_mutex;
		std::string m_file;        // the one asked for last
		bool        m_ready{ };    // it was read
		image_t     m_picture{ };  // what came of it, empty for a file that can't be read, and once it is taken

		// last, so its thread ends before what it writes to.
		JobQueue m_worker;
	};

	// a picture's file as the renderer draws it. false when there is none, or it is no picture. any thread.
	bool read_picture_file( const std::string& file, image_t& picture );
}
