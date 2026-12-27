#include "game_pictures.h"

#include "files.h"
#include "render/ui_images.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <random>
#include <utility>

namespace p2sr {
	namespace {
		constexpr const char* game_pictures[]{
		    // the menu's own of the fourth act. the others are too dark to see much of behind a menu.
		    "backgrounds/background04",

		    // what the loading screens tell in a few pictures for each act, without the close-ups.
		    "loading_screens/loadingscreen_a1_2",
		    "loading_screens/loadingscreen_a1_3",
		    "loading_screens/loadingscreen_a1_4",
		    "loading_screens/loadingscreen_a2_1",
		    "loading_screens/loadingscreen_a2_3",
		    "loading_screens/loadingscreen_a3_2",
		    "loading_screens/loadingscreen_a3_3",
		    "loading_screens/loadingscreen_a3_4",
		    "loading_screens/loadingscreen_a4_2",
		    "loading_screens/loadingscreen_a4_3",
		    "loading_screens/loadingscreen_a4_4",
		    "loading_screens/loadingscreen_coop_1",
		    "loading_screens/loadingscreen_coop_2",
		    "loading_screens/loadingscreen_coop_3",
		    "loading_screens/loadingscreen_coop_4",
		};

		bool game_picture( const std::string& path ) {
			return std::any_of( std::begin( game_pictures ), std::end( game_pictures ), [ &path ]( const char* name ) {
				return path == std::string{ "materials/vgui/" } + name + "_widescreen.vtf";
			} );
		}
	}

	void GamePictures::start( const std::string& folder, std::uint32_t seed ) {
		m_folder = folder;
		if( !m_worker.start( ) )
			return;

		m_worker.post( [ this, folder, seed ] { find( folder, seed ); } );
		m_worker.post( [ this, folder ] { read( folder ); } );
	}

	void GamePictures::find( const std::string& folder, std::uint32_t seed ) {
		std::string directory;
		if( !read_file( folder + "/pak01_dir.vpk", directory ) )
			return;

		std::vector< modpacks::vpk_file_t > files;
		modpacks::read_vpk_directory( directory, files );

		std::copy_if( files.begin( ), files.end( ), std::back_inserter( m_files ),
		              []( const modpacks::vpk_file_t& file ) { return game_picture( file.m_path ); } );

		std::shuffle( m_files.begin( ), m_files.end( ), std::minstd_rand{ seed } );
	}

	void GamePictures::read( const std::string& folder ) {
		// one that can't be read is passed over.
		for( std::size_t tried = 0; tried < m_files.size( ); ++tried ) {
			const modpacks::vpk_file_t& file = m_files[ m_next++ % m_files.size( ) ];

			char archive[ 24 ];
			std::snprintf( archive, sizeof( archive ), "/pak01_%03u.vpk", static_cast< unsigned >( file.m_archive ) );

			std::string bytes;
			if( !read_file_part( folder + archive, file.m_offset, file.m_size, bytes ) )
				continue;

			if( !decode_vtf( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_picture ) )
				continue;

			// the game keeps its widescreen pictures square.
			m_picture.m_shown_width = m_picture.m_height * 16 / 9;
			m_ready.store( true, std::memory_order_release );
			return;
		}
	}

	const char* GamePictures::next( ) {
		if( !m_ready.load( std::memory_order_acquire ) )
			return "";

		// it takes the oldest one's place.
		name_t& name = m_names[ m_count % m_names.size( ) ];
		remove_ui_image( name );
		std::snprintf( name, sizeof( name ), "menu-picture-%u", static_cast< unsigned >( ++m_count ) );

		if( add_ui_image( name, std::move( m_picture ) ) )
			ui_image_source( name, m_source, sizeof( m_source ) );

		// the worker reads the one after it.
		m_ready.store( false, std::memory_order_relaxed );
		m_worker.post( [ this ] { read( m_folder ); } );

		return m_source;
	}
}
