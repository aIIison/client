#include "demo_stamps.h"

#include "files.h"
#include "os.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <thread>

// the demo stamps' loaded-plugin record, and the worker that hashes the files the demo names.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		// the loaded libraries a record lists.
		struct module_scan_t {
			classify_t m_where;
			bool ( *m_server_plugin )( std::uintptr_t base );
			std::vector< stamp_module_t > m_modules;
		};

		// os::for_each_module's callbacks: always true, for every module is looked at.
		bool scan_module( const os::module_info_t& module, void* context ) {
			auto&          scan          = *static_cast< module_scan_t* >( context );
			const bool     server_plugin = scan.m_server_plugin && scan.m_server_plugin( module.m_base );
			stamp_module_t found{ };

			if( classify( scan.m_where, module.m_path, server_plugin, found ) )
				scan.m_modules.push_back( std::move( found ) );

			return true;
		}

		bool add_path( const os::module_info_t& module, void* context ) {
			static_cast< std::vector< std::string >* >( context )->emplace_back( module.m_path );
			return true;
		}
	}

	// -- the record --

	void DemoStamps::write_record( bool always ) {
		std::vector< stamp::plugin_entry_t > entries = scan( );

		if( !always && entries == m_record )
			return;

		m_record = std::move( entries );

		for( const stamp::MessageWriter& message : stamp::record( m_record ) )
			write( message, stream_t::libraries );

		// why some of them have no hash.
		for( const auto& [ file, reason ] : m_missing )
			write( stamp::hash_missing( file.c_str( ), reason ), stream_t::libraries );
	}

	std::vector< stamp::plugin_entry_t > DemoStamps::scan( ) {
		module_scan_t loaded{ known_libraries( ), m_sources.m_server_plugin, {} };
		os::for_each_module( &scan_module, &loaded );

		// the client's own entry first: its messages come under its name.
		std::stable_partition( loaded.m_modules.begin( ), loaded.m_modules.end( ),
		                       []( const stamp_module_t& module ) { return module.m_name == stamp::client_name; } );

		std::vector< stamp::plugin_entry_t > entries;
		m_missing.clear( );

		for( const stamp_module_t& module : loaded.m_modules ) {
			stamp::plugin_entry_t entry{ module.m_kind, module.m_name, module.m_file, {} };

			// one that can't be hashed stays listed, its hash zeros.
			if( const char* reason = hash( module.m_path, entry.m_hash ) )
				m_missing.emplace_back( module.m_file, reason );

			// the signature lists every library the file has seen.
			if( std::find( m_seen.begin( ), m_seen.end( ), entry ) == m_seen.end( ) )
				m_seen.push_back( entry );

			entries.push_back( std::move( entry ) );
		}

		return entries;
	}

	// the folders and libraries that say where a loaded one belongs.
	classify_t DemoStamps::known_libraries( ) {
		classify_t where;
		where.m_client_library = fold_path( m_sources.m_client_library );

		if( m_sources.m_game_root )
			where.m_game_root = fold_path( m_sources.m_game_root( ) );

		// the native mods' libraries.
		if( m_sources.m_native_mods ) {
			std::vector< stamp_mod_t > mods;
			m_sources.m_native_mods( m_sources.m_context, mods );

			for( const stamp_mod_t& mod : mods )
				where.m_mods.push_back( fold_path( mod.m_library ) );
		}

		// and the names they registered.
		for( const auto& [ library, binding ] : m_bindings )
			where.m_names[ library ] = binding.m_name;

		return where;
	}

	// -- hashing --

	const char* DemoStamps::hash( const std::string& path, blake3_digest_t& digest ) {
		const std::string folded = fold_path( path );

		if( hashed_before( folded, digest ) )
			return nullptr;

		if( !file_blake3( path, digest ) ) {
			std::error_code error;
			return fs::exists( fs::u8path( path ), error ) ? "the file couldn't be read" : "the file isn't on disk";
		}

		const std::lock_guard lock{ m_hash_mutex };
		m_hashes[ folded ] = digest;

		return nullptr;
	}

	bool DemoStamps::hashed_before( const std::string& folded, blake3_digest_t& digest ) {
		const std::lock_guard lock{ m_hash_mutex };
		const auto            found = m_hashes.find( folded );

		if( found == m_hashes.end( ) )
			return false;

		digest = found->second;

		return true;
	}

	// the libraries loaded now, hashed on the worker so the next file's record doesn't wait for them.
	void DemoStamps::prefetch( ) {
		std::vector< std::string > paths;
		os::for_each_module( &add_path, &paths );

		// the chosen run save too: a run's start reads its hash from the cache.
		stamp_run_save_t save{ };

		if( m_sources.m_run_save && m_sources.m_run_save( m_sources.m_context, save ) )
			paths.push_back( std::move( save.m_path ) );

		m_hashing.post( [ this, paths = std::move( paths ) ] { hash_paths( paths ); } );
	}

	// -- the worker --

	void DemoStamps::hash_paths( const std::vector< std::string >& paths ) {
		for( const std::string& path : paths ) {
			if( m_stop )
				return;

			blake3_digest_t digest{ };
			hash( path, digest );
		}
	}

	void DemoStamps::hash_files( ) {
		// the binaries first: every demo's signature carries them.
		checksum_binaries( );

		// the game files after, a few hundred at most.
		const std::string root = wait_for_game( );

		if( !root.empty( ) ) {
			for( std::string& path : run_files( root ) ) {
				if( m_stop )
					return;

				const std::string full = ( fs::u8path( root ) / fs::u8path( path ) ).u8string( );
				std::uint32_t     sum{ };

				if( file_crc32( full, sum ) )
					m_files.push_back( { std::move( path ), sum } );
			}
		}

		m_files_ready.store( true, std::memory_order_release );
	}

	void DemoStamps::checksum_binaries( ) {
		std::uint32_t crc{ };

		for( const std::string& binary : m_sources.m_binaries ) {
			std::string bytes;

			if( p2sr::read_file( binary, bytes, 256 * 1024 * 1024 ) )
				crc = crc32( bytes.data( ), bytes.size( ), crc );
		}

		m_binaries_crc.store( crc, std::memory_order_release );
	}

	// the client starts before the engine: the game folder is known once the engine is loaded.
	std::string DemoStamps::wait_for_game( ) {
		std::string root;

		while( m_sources.m_game_root && !m_stop ) {
			root = m_sources.m_game_root( );

			if( !root.empty( ) )
				break;

			std::this_thread::sleep_for( std::chrono::milliseconds( 250 ) );
		}

		return root;
	}
}
