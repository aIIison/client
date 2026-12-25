// reads and hashes a content mod's folder.
#include "content_files.h"

#include "blake3.h"
#include "files.h"
#include "folders.h"
#include "modpacks/modpack_approval.h"

#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::mods {
	namespace {
		namespace fs = std::filesystem;

		std::string hash_of( const std::string& bytes ) {
			Blake3 hash;
			hash.update( bytes.data( ), bytes.size( ) );

			return blake3_hex( hash.finish( ) );
		}

		// one file into files; why it couldn't, empty when it did. left: how many more bytes fit.
		std::string read_one( const fs::directory_entry& entry, const std::string& path, std::uintmax_t& left,
		                      held_files_t& files ) {
			std::error_code      error;
			const std::uintmax_t size = entry.file_size( error );
			std::string          bytes;

			if( error )
				return path + " can't be read";

			if( size > left )
				return "its files are larger than the client checks";

			if( !read_file( entry.path( ).u8string( ), bytes, static_cast< std::size_t >( left ) ) )
				return path + " can't be read";

			left -= bytes.size( );
			files.emplace( path, std::move( bytes ) );

			return { };
		}

		// every file in the folder and the ones in it, mod.json aside.
		std::string read_folder( const std::string& folder, std::uintmax_t left, held_files_t& files ) {
			const fs::path                   root = fs::u8path( folder );
			std::error_code                  error;
			fs::recursive_directory_iterator entry{ root, error };

			for( const fs::recursive_directory_iterator end; !error && entry != end; entry.increment( error ) ) {
				const std::string path = path_text( entry->path( ).lexically_relative( root ) );
				std::error_code   not_known;

				if( path.empty( ) )
					return "the name of one of its files can't be read";

				if( path == "mod.json" || entry->is_directory( not_known ) )
					continue;

				const std::string problem = read_one( *entry, path, left, files );

				if( !problem.empty( ) )
					return problem;
			}

			return error ? "its folder can't be read" : std::string{ };
		}
	}

	content_files_t read_content( const std::string& folder, const std::string& manifest, std::uintmax_t max_bytes ) {
		content_files_t content;
		content.m_files.emplace( "mod.json", manifest );
		content.m_problem = read_folder( folder, max_bytes, content.m_files );

		// one file missing, and nothing can be said about the mod.
		if( !content.m_problem.empty( ) ) {
			content.m_files.clear( );
			return content;
		}

		// the map has them in path order already.
		modpacks::manifest_t lines;

		for( const auto& [ path, bytes ] : content.m_files )
			lines.push_back( { path, hash_of( bytes ) } );

		content.m_hash = modpacks::manifest_hash( lines );

		return content;
	}
}
