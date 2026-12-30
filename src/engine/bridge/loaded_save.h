#pragma once

#include "blake3.h"

#include <mutex>
#include <string>

namespace p2sr {

	// which run save the level that runs was loaded from, by the file's hash as the game opened it: the file may be
	// replaced under the same name at any time.
	class LoadedSave {
	public:
		// the game opened the run save at this path to read it.
		void opened( const char* path );

		// a level is loaded: from the save opened since the one before it, or from none.
		void level_loaded( );

		// the hash of the save the level came from; zeros when it came from another one, or its file couldn't be read.
		blake3_digest_t hash_of( const std::string& path ) const;

	private:
		struct save_t {
			std::string     m_path;
			blake3_digest_t m_hash{ };
		};

		// the file system's hooks run on any thread.
		mutable std::mutex m_mutex;

		save_t m_opened;
		save_t m_loaded;
	};

}
