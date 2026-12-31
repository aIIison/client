#include "game_pictures.h"

#include "chamber_backdrop.h"
#include "files.h"
#include "render/ui_images.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <random>
#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		constexpr const char* game_pictures[]{
		    // the menu's own of the fourth act. the others are too dark to see much of behind a menu.
		    "backgrounds/background04",

		    // what the loading screens tell in a few pictures for each act, without the close-ups.
		    "loading_screens/loadingscreen_a1_3",
		    "loading_screens/loadingscreen_a1_4",
		    "loading_screens/loadingscreen_a2_3",
		    "loading_screens/loadingscreen_a3_3",
		    "loading_screens/loadingscreen_a3_4",
		    "loading_screens/loadingscreen_a4_3",
		    "loading_screens/loadingscreen_coop_1",
		    "loading_screens/loadingscreen_coop_2",
		    "loading_screens/loadingscreen_coop_3",
		    "loading_screens/loadingscreen_coop_4",
		};

		bool shows( const std::string& path ) {
			return std::any_of( std::begin( game_pictures ), std::end( game_pictures ), [ &path ]( const char* name ) {
				return path == std::string{ "materials/vgui/" } + name + "_widescreen.vtf";
			} );
		}

		picture_kind_t kind_of( const std::string& path ) {
			const bool coop = path.find( "loadingscreen_coop" ) != std::string::npos;
			return coop ? picture_kind_t::coop : picture_kind_t::single_player;
		}

		// -- more light, contrast and colour, so they aren't bland behind a menu --

		constexpr float lift{ 0.78f };         // below 1 brings up what is dark
		constexpr float strength{ 1.5f };      // how far each channel gets from grey, against the game's
		constexpr float highlights{ 0.002f };  // the share of a picture that may reach the most
		constexpr float most_light{ 0.93f };   // below white, so what is bright keeps its detail
		constexpr float dimmest{ 0.62f };      // one darker than this isn't brightened further, so night stays night

		struct colour_t {
			float m_red;
			float m_green;
			float m_blue;

			float grey( ) const noexcept {
				return 0.299f * m_red + 0.587f * m_green + 0.114f * m_blue;
			}
		};

		// 5 bits of red, 6 of green and 5 of blue.
		colour_t unpacked( std::uint16_t packed ) noexcept {
			return { static_cast< float >( packed >> 11 ) / 31.0f, static_cast< float >( packed >> 5 & 63 ) / 63.0f,
			         static_cast< float >( packed & 31 ) / 31.0f };
		}

		// a smoothstep over the picture's own range, up to its brightest.
		float toned( float value, float brightest ) {
			const float lifted = std::pow( std::min( value / brightest, 1.0f ), lift );
			return lifted * lifted * ( 3.0f - 2.0f * lifted ) * most_light;
		}

		// further from grey, as one of the channel's levels, 0 to most.
		std::uint32_t coloured( float value, float grey, float most ) {
			const float stronger = std::clamp( grey + ( value - grey ) * strength, 0.0f, 1.0f );
			return static_cast< std::uint32_t >( std::lround( stronger * most ) );
		}

		std::uint16_t boosted( std::uint16_t packed, float brightest ) {
			const colour_t game = unpacked( packed );
			const colour_t light{ toned( game.m_red, brightest ), toned( game.m_green, brightest ),
			                      toned( game.m_blue, brightest ) };
			const float    grey = light.grey( );

			return static_cast< std::uint16_t >( coloured( light.m_red, grey, 31.0f ) << 11 |
			                                     coloured( light.m_green, grey, 63.0f ) << 5 |
			                                     coloured( light.m_blue, grey, 31.0f ) );
		}

		// a DXT1 block keeps two colours for its 16 pixels, and each pixel's place between them in 2 bits: 0 is the first,
		// 1 the second. only the two colours change.
		struct block_t {
			std::uint16_t m_first;
			std::uint16_t m_second;
			std::uint32_t m_places;
		};

		void boost( block_t& block, float brightest ) {
			// the larger one first: 2 and 3 lie between them. otherwise 2 is the middle, and 3 is see-through.
			const bool two_between = block.m_first > block.m_second;

			block.m_first  = boosted( block.m_first, brightest );
			block.m_second = boosted( block.m_second, brightest );

			// the order stays, so the places keep their meaning.
			const bool turned = two_between ? block.m_first < block.m_second : block.m_first > block.m_second;

			if( turned ) {
				std::swap( block.m_first, block.m_second );
				block.m_places ^= two_between ? 0x55555555u : ~( block.m_places >> 1 ) & 0x55555555u;
			}
			else if( two_between && block.m_first == block.m_second )
				block.m_places = 0;
		}

		// what all but the highlights stay below, 0 to 1.
		float brightest_of( const std::vector< block_t >& blocks ) {
			std::array< std::size_t, 64 > counts{ };

			for( const block_t& block : blocks ) {
				for( const std::uint16_t colour : { block.m_first, block.m_second } )
					++counts[ static_cast< std::size_t >( unpacked( colour ).grey( ) * 63.0f ) ];
			}

			auto        left  = static_cast< std::size_t >( highlights * 2.0f * static_cast< float >( blocks.size( ) ) );
			std::size_t level = counts.size( ) - 1;

			for( ; level > 0 && counts[ level ] <= left; --level )
				left -= counts[ level ];

			return std::max( static_cast< float >( level ) / 63.0f, dimmest );
		}

		void boost( std::vector< std::uint8_t >& pixels ) {
			std::vector< block_t > blocks( pixels.size( ) / sizeof( block_t ) );
			std::memcpy( blocks.data( ), pixels.data( ), pixels.size( ) );

			const float brightest = brightest_of( blocks );

			for( block_t& block : blocks )
				boost( block, brightest );

			std::memcpy( pixels.data( ), blocks.data( ), pixels.size( ) );
		}

		// game thread.
		char shown_source[ 48 ]{ };

		// the one that shows now, or one a screen still has, behind another screen or closed.
		bool needed( const std::string& name ) noexcept {
			char source[ sizeof( shown_source ) ];
			ui_image_source( name.c_str( ), source, sizeof( source ) );

			return std::strcmp( source, shown_source ) == 0 || ChamberBackdrop::held_by_any( source );
		}
	}

	const char* game_picture( ) noexcept {
		return shown_source;
	}

	void GamePictures::start( const std::string& folder, std::uint32_t seed ) {
		m_folder = folder;
		if( !m_worker.start( ) )
			return;

		m_worker.post( [ this, folder, seed ] { find( folder, seed ); } );
		read_ahead( );
	}

	void GamePictures::find( const std::string& folder, std::uint32_t seed ) {
		std::string directory;
		if( !read_file( folder + "/pak01_dir.vpk", directory ) )
			return;

		std::vector< modpacks::vpk_file_t > files;
		modpacks::read_vpk_directory( directory, files );

		std::copy_if( files.begin( ), files.end( ), std::back_inserter( m_files ),
		              []( const modpacks::vpk_file_t& file ) { return shows( file.m_path ); } );

		std::shuffle( m_files.begin( ), m_files.end( ), std::minstd_rand{ seed } );
	}

	void GamePictures::read_ahead( ) {
		m_ready.store( false, std::memory_order_relaxed );
		m_worker.post( [ this, wanted = m_wanted ] { read( m_folder, wanted ); } );
	}

	void GamePictures::read( const std::string& folder, picture_kind_t wanted ) {
		// one that can't be read is passed over.
		for( std::size_t tried = 0; tried < m_files.size( ); ++tried ) {
			const modpacks::vpk_file_t& file = m_files[ m_next++ % m_files.size( ) ];

			m_kind = kind_of( file.m_path );
			if( wanted != picture_kind_t::any && wanted != m_kind )
				continue;

			char archive[ 24 ];
			std::snprintf( archive, sizeof( archive ), "/pak01_%03u.vpk", static_cast< unsigned >( file.m_archive ) );

			std::string bytes;
			if( !read_file_part( folder + archive, file.m_offset, file.m_size, bytes ) )
				continue;

			if( !decode_vtf( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), m_picture ) )
				continue;

			boost( m_picture.m_pixels );

			// the game keeps its widescreen pictures square.
			m_picture.m_shown_width = m_picture.m_height * 16 / 9;
			m_ready.store( true, std::memory_order_release );
			return;
		}
	}

	void GamePictures::next( ) {
		if( !m_ready.load( std::memory_order_acquire ) )
			return;

		// it was read before a screen asked for the other kind.
		if( m_wanted != picture_kind_t::any && m_wanted != m_kind ) {
			read_ahead( );
			return;
		}

		char name[ 32 ];
		std::snprintf( name, sizeof( name ), "menu-picture-%u", static_cast< unsigned >( ++m_count ) );

		if( add_ui_image( name, std::move( m_picture ) ) ) {
			ui_image_source( name, shown_source, sizeof( shown_source ) );
			m_names.push_back( name );
			m_shown = m_kind;
		}

		remove_unneeded( );
		read_ahead( );
	}

	void GamePictures::remove_unneeded( ) {
		const auto unneeded = std::partition( m_names.begin( ), m_names.end( ), &needed );

		for( auto name = unneeded; name != m_names.end( ); ++name )
			remove_ui_image( name->c_str( ) );

		m_names.erase( unneeded, m_names.end( ) );
	}
}
