#pragma once

#include "job_queue.h"
#include "modpacks/vpk.h"
#include "render/ui_image.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the pictures behind the main menu: stills the game itself shows in its menu and while it loads. they are read from
// the player's own game while it runs, so none of them is part of the client.
namespace p2sr {
	class GamePictures {
	public:
		// finds them in the game's pack (pak01_dir.vpk in folder) and reads the first, on a thread of its own. they come
		// in an order shuffled from seed.
		void start( const std::string& folder, std::uint32_t seed );

		// the next picture's source for documents (ui_images.h), and the one after it is read. empty while it isn't read
		// yet, or when the game has none of them.
		const char* next( );

		// the last one next gave; empty before the first.
		const char* shown( ) const noexcept {
			return m_source;
		}

		// until the one being read is there, for the tests and the sandbox.
		void wait( ) {
			m_worker.flush( );
		}

	private:
		// the worker's: the pictures' places in the pack, and the next one's file.
		void find( const std::string& folder, std::uint32_t seed );
		void read( const std::string& folder );

		std::string                         m_folder;
		std::vector< modpacks::vpk_file_t > m_files;
		std::size_t                         m_next{ };

		// read ahead: the worker's until m_ready, then the game thread's.
		image_t             m_picture;
		std::atomic< bool > m_ready{ };

		// the names of the pictures kept: a crossfade shows two, and a document may still name the one before them.
		using name_t = char[ 32 ];
		std::array< name_t, 3 > m_names{ };
		std::uint32_t           m_count{ };
		char                    m_source[ 48 ]{ };

		// last, so its thread ends before what it writes to.
		JobQueue m_worker;
	};
}
