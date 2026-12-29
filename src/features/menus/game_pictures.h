#pragma once

#include "job_queue.h"
#include "modpacks/vpk.h"
#include "render/ui_image.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the pictures behind the menus: stills the game itself shows in its menu and while it loads. they are read from the
// player's own game while it runs, so none of them is part of the client, and get more light, contrast and colour.
namespace p2sr {
	// the one that shows now, as documents load it, on every screen that isn't about one map (ChamberBackdrop). empty
	// before the first.
	const char* game_picture( ) noexcept;

	class GamePictures {
	public:
		// finds them in the game's pack (pak01_dir.vpk in folder) and reads the first, on a thread of its own. they come
		// in an order shuffled from seed.
		void start( const std::string& folder, std::uint32_t seed );

		// the next one shows from now on, and the one after it is read. while that isn't there yet, the last one stays.
		// a screen keeps the picture it has.
		void next( );

		// until the one being read is there, for the tests and the sandbox.
		void wait( ) {
			m_worker.flush( );
		}

	private:
		// the worker's: the pictures' places in the pack, and the next one's file.
		void find( const std::string& folder, std::uint32_t seed );
		void read( const std::string& folder );

		// drops the pictures no screen has any more. the one a crossfade just replaced goes with the next picture, as a
		// document may still name it.
		void remove_unneeded( );

		std::string                         m_folder;
		std::vector< modpacks::vpk_file_t > m_files;
		std::size_t                         m_next{ };

		// read ahead: the worker's until m_ready, then the game thread's.
		image_t             m_picture;
		std::atomic< bool > m_ready{ };

		// the names of the pictures kept, and how many there have been.
		std::vector< std::string > m_names;
		std::uint32_t              m_count{ };

		// last, so its thread ends before what it writes to.
		JobQueue m_worker;
	};
}
