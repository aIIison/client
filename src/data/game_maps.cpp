#include "game_maps.h"

#include <array>
#include <cstring>

namespace p2sr {
	namespace {
		struct game_map_list_t {
			std::array< cm_map_t, game_map_count > m_maps{ };
			std::size_t                            m_count{ };

			void add( const char* file, const char* name, cm_mode_t mode, std::uint8_t chapter ) noexcept {
				// a map without a chapter sits in the chapter before it.
				if( chapter == 0 )
					chapter = m_count > 0 && m_maps[ m_count - 1 ].m_mode == mode ? m_maps[ m_count - 1 ].m_chapter : 1;

				if( m_count < m_maps.size( ) )
					m_maps[ m_count++ ] = { file, name, mode, chapter };
			}

			// the transition maps that follow after (null: those that open
			// the mode), each followed by its own.
			void add_following( const char* after, cm_mode_t mode ) noexcept {
				for( const transition_map_t& map : transition_maps ) {
					const bool follows = after ? map.m_after && std::strcmp( map.m_after, after ) == 0
					                           : !map.m_after && map.m_mode == mode;
					if( !follows )
						continue;

					add( map.m_file, map.m_name, map.m_mode, map.m_chapter );
					add_following( map.m_file, mode );
				}
			}

			game_map_list_t( ) noexcept {
				for( const cm_mode_t mode : { cm_mode_t::single_player, cm_mode_t::coop } ) {
					add_following( nullptr, mode );

					for( const cm_map_t& chamber : cm_maps ) {
						if( chamber.m_mode != mode )
							continue;

						add( chamber.m_file, chamber.m_name, chamber.m_mode, chamber.m_chapter );
						add_following( chamber.m_file, mode );
					}
				}
			}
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

	const cm_map_t* game_maps( ) noexcept {
		static const game_map_list_t list;
		return list.m_maps.data( );
	}
}
