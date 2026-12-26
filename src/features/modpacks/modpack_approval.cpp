// a modpack's manifest compared with the approved list.
#include "modpack_approval.h"

#include "blake3.h"

#include <cctype>

namespace p2sr::modpacks {
	namespace {
		// what an approved modpack's file is, as a manifest file.
		bool same_file( const approved_file_t& approved, const manifest_file_t& file ) noexcept {
			return !file.m_hash.empty( ) && file.m_path == approved.m_path && file.m_hash == approved.m_hash;
		}

		bool same_files( const approved_pack_t& pack, const manifest_t& manifest ) noexcept {
			if( pack.m_count != manifest.size( ) )
				return false;

			for( std::size_t index = 0; index < pack.m_count; ++index ) {
				if( !same_file( pack.m_files[ index ], manifest[ index ] ) )
					return false;
			}

			return true;
		}

		// the first file an approved modpack and a manifest disagree on, both
		// in path order, as the reason the manifest isn't approved.
		std::string first_difference( const approved_pack_t& pack, const manifest_t& manifest ) {
			std::size_t approved{ };
			std::size_t found{ };

			for( ; approved < pack.m_count && found < manifest.size( ); ++approved, ++found ) {
				const std::string      want = pack.m_files[ approved ].m_path;
				const manifest_file_t& file = manifest[ found ];
				if( file.m_path > want )
					return want + " is missing from the approved version";

				if( file.m_path < want )
					return file.m_path + " isn't in the approved version";

				const char* why = file.m_hash.empty( ) ? " couldn't be read" : " differs from the approved version";
				if( !same_file( pack.m_files[ approved ], file ) )
					return file.m_path + why;
			}

			if( approved < pack.m_count )
				return std::string{ pack.m_files[ approved ].m_path } + " is missing from the approved version";

			if( found < manifest.size( ) )
				return manifest[ found ].m_path + " isn't in the approved version";

			return { };
		}

		// a C++ name made of a modpack's name: letters and digits, the rest '_'.
		std::string identifier( const std::string& name ) {
			std::string out = "pack_";
			for( const char letter : name ) {
				const auto code = static_cast< unsigned char >( letter );
				out += std::isalnum( code ) ? static_cast< char >( std::tolower( code ) ) : '_';
			}

			return out;
		}
	}

	std::string manifest_hash( const manifest_t& manifest ) {
		Blake3 hash;
		for( const manifest_file_t& file : manifest ) {
			hash.update( file.m_path.data( ), file.m_path.size( ) );
			hash.update( " ", 1 );
			hash.update( file.m_hash.data( ), file.m_hash.size( ) );
			hash.update( "\n", 1 );
		}

		return blake3_hex( hash.finish( ) );
	}

	bool approved( const approved_pack_t* list, const std::string& name, const manifest_t& manifest,
	               std::string& why ) {
		why.clear( );
		const approved_pack_t* named{ };

		for( const approved_pack_t* pack = list; pack && pack->m_name; ++pack ) {
			if( same_files( *pack, manifest ) )
				return true;

			if( name == pack->m_name )
				named = pack;
		}

		why = named ? first_difference( *named, manifest ) : "it isn't on the approved list";
		if( why.empty( ) )
			why = "it isn't on the approved list";

		return false;
	}

	std::vector< std::string > approved_entry( const std::string& name, const manifest_t& manifest ) {
		const std::string          array = identifier( name ) + "_files";
		std::vector< std::string > lines;
		lines.push_back( "// " + name + ", manifest " + manifest_hash( manifest ) );
		lines.push_back( "constexpr approved_file_t " + array + "[]{" );

		for( const manifest_file_t& file : manifest )
			lines.push_back( "    { \"" + file.m_path + "\", \"" + file.m_hash + "\" }," );

		lines.push_back( "};" );
		lines.push_back( "// in approved_list:" );
		lines.push_back( "{ \"" + name + "\", " + array + ", std::size( " + array + " ) }," );

		return lines;
	}
}
