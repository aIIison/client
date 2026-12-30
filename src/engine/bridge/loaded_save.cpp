#include "loaded_save.h"

#include "text.h"

#include <utility>

namespace p2sr {
	void LoadedSave::opened( const char* path ) {
		save_t save{ path };

		if( !file_blake3( save.m_path, save.m_hash ) )
			save.m_hash = { };

		const std::lock_guard lock{ m_mutex };
		m_opened = std::move( save );
	}

	void LoadedSave::forget( ) {
		const std::lock_guard lock{ m_mutex };
		m_opened = { };
	}

	void LoadedSave::level_loaded( bool from_save ) {
		const std::lock_guard lock{ m_mutex };
		m_loaded = from_save ? std::move( m_opened ) : save_t{ };
		m_opened = { };
	}

	blake3_digest_t LoadedSave::hash_of( const std::string& path ) const {
		const std::lock_guard lock{ m_mutex };
		return equal_without_case( m_loaded.m_path, path.c_str( ) ) ? m_loaded.m_hash : blake3_digest_t{ };
	}
}
