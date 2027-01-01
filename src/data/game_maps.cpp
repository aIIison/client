#include "game_maps.h"

#include <array>
#include <cstring>

// the list of every official map, built from the chambers and the maps between them.

namespace p2sr {
	namespace {
		struct game_map_list_t {
			game_map_list_t( ) noexcept {
				for( const cm_mode_t mode : { cm_mode_t::single_player, cm_mode_t::coop } ) {
					// the maps before the first chamber.
					add_following( nullptr, mode );

					// every chamber, with the maps that come after it.
					for( const cm_map_t& chamber : cm_maps ) {
						if( chamber.m_mode != mode )
							continue;

						add( chamber );
						add_following( chamber.m_file, mode );
					}
				}
			}

			void add( cm_map_t map ) noexcept {
				// a map without a chapter sits in the chapter before it.
				if( map.m_chapter == 0 ) {
					const cm_map_t* before = m_count > 0 ? &m_maps[ m_count - 1 ] : nullptr;
					map.m_chapter          = before && before->m_mode == map.m_mode ? before->m_chapter : 1;
				}

				if( m_count < m_maps.size( ) )
					m_maps[ m_count++ ] = map;
			}

			// the transition maps that follow after (null: those that open the mode), each followed by its own.
			void add_following( const char* after, cm_mode_t mode ) noexcept {
				for( const transition_map_t& map : transition_maps ) {
					const bool opens_mode = !map.m_after && map.m_mode == mode;
					const bool follows    = after && map.m_after && std::strcmp( map.m_after, after ) == 0;
					if( after ? !follows : !opens_mode )
						continue;

					add( { map.m_file, map.m_name, map.m_mode, map.m_chapter } );
					add_following( map.m_file, mode );
				}
			}

			std::array< cm_map_t, game_map_count > m_maps{ };
			std::size_t                            m_count{ };
		};
	}

	const transition_map_t* find_transition_map( const char* file ) noexcept {
		if( !file )
			return nullptr;

		for( const transition_map_t& map : transition_maps )
			if( std::strcmp( map.m_file, file ) == 0 )
				return &map;

		return nullptr;
	}

	bool coop_hub( const char* file ) noexcept {
		return file && ( std::strcmp( file, "mp_coop_lobby_3" ) == 0 || std::strcmp( file, "mp_coop_lobby_2" ) == 0 );
	}

	const cm_map_t* game_maps( ) noexcept {
		static const game_map_list_t list;
		return list.m_maps.data( );
	}
}
