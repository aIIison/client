#include "menu_sound.h"

#include "files.h"
#include "modpacks/vpk.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace p2sr::splash {
	namespace {
		// what a WAV file's "fmt " part has to say.
		struct wave_format_t {
			std::uint16_t m_kind;
			std::uint16_t m_channels;
			std::uint32_t m_rate;
			std::uint32_t m_bytes_per_second;
			std::uint16_t m_frame_bytes;
			std::uint16_t m_bits;
		};

		constexpr std::size_t file_header{ 12 };  // "RIFF", a size, "WAVE"
		constexpr std::size_t part_header{ 8 };   // a name and a size

		bool known_format( const std::string& part ) {
			wave_format_t format{ };
			if( part.size( ) < sizeof( format ) )
				return false;

			std::memcpy( &format, part.data( ), sizeof( format ) );
			return format.m_kind == 1 && format.m_channels == 2 && format.m_rate == menu_samples_per_second && format.m_bits == 16;
		}

		// the samples, once the format was the one we know.
		std::string samples_of( const std::string& file ) {
			bool        known = false;
			std::size_t at    = file_header;

			while( at + part_header <= file.size( ) ) {
				std::uint32_t size{ };
				std::memcpy( &size, &file[ at + 4 ], sizeof( size ) );

				const std::string name = file.substr( at, 4 );
				const std::string part = file.substr( at + part_header, size );
				if( name == "data" )
					return known ? part : std::string{ };

				if( name == "fmt " )
					known = known_format( part );

				// a part of an odd size has a byte behind it. the last one may say more than the file has.
				at += part_header + part.size( ) + part.size( ) % 2;
			}

			return { };
		}
	}

	std::vector< std::int16_t > read_menu_sound( const menu_sounds_t& menu, const std::string& sound ) {
		if( menu.m_volume <= 0.0f )
			return { };

		std::string                         tree;
		modpacks::vpk_header_t              header{ };
		std::vector< modpacks::vpk_file_t > files;

		const std::string archive = menu.m_game_folder + "/portal2/pak01_";
		if( !modpacks::read_vpk_tree( archive + "dir.vpk", tree, header ) || !modpacks::read_vpk_directory( tree, files ) )
			return { };

		const std::string path  = "sound/" + sound;
		const auto        found = std::find_if( files.begin( ), files.end( ),
		                                        [ &path ]( const modpacks::vpk_file_t& file ) { return file.m_path == path; } );
		if( found == files.end( ) )
			return { };

		char number[ 16 ];
		std::snprintf( number, sizeof( number ), "%03u.vpk", static_cast< unsigned >( found->m_archive ) );

		std::string file;
		if( !read_file_part( archive + number, found->m_offset, found->m_size, file ) )
			return { };

		const std::string           bytes = samples_of( file );
		std::vector< std::int16_t > samples( bytes.size( ) / sizeof( std::int16_t ) );
		std::memcpy( samples.data( ), bytes.data( ), samples.size( ) * sizeof( std::int16_t ) );

		for( std::int16_t& sample : samples )
			sample = static_cast< std::int16_t >( static_cast< float >( sample ) * menu.m_volume );

		return samples;
	}
}
