#pragma once

#include "steam_functions.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the names of the players the Workshop page shows, by their SteamID. Steam knows some at once and gets the others when
// asked, so those are told later. Game thread only.
namespace p2sr::workshop {
	class LocalMaps;
	class WorkshopScreen;

	class SteamNames {
	public:
		// a name that is on its way is looked for this often, and this many times.
		static constexpr float        look_seconds{ 0.5f };
		static constexpr std::int32_t most_looks{ 20 };

		// the page hears the names, and so do the maps on this PC.
		void install( WorkshopScreen& page, LocalMaps& here, const steam_functions_t& functions );

		// empty while Steam doesn't have it.
		std::string name( std::uint64_t player ) const;

		// local maps wait behind the page the player is reading.
		void await( std::uint64_t player, bool first = false );

		// put a new page of maps or comments first, keeping its order.
		template < typename row_t >
		void await_first( const std::vector< row_t >& rows ) {
			for( auto row = rows.rbegin( ); row != rows.rend( ); ++row ) {
				if( row->m_author.empty( ) )
					await( row->m_author_id, true );
			}
		}

		void tick( float seconds );

		// nothing is waited for any more.
		void stop( );

	private:
		// a full page of names coming back from Steam together can stall a frame.
		static constexpr std::size_t request_limit{ 2 };
		static constexpr float       request_seconds{ 0.3f };

		void ask_batch( );

		struct player_t {
			std::uint64_t m_id;
			std::int32_t  m_looks;
		};

		steam_functions_t m_steam{ };
		WorkshopScreen*   m_page{ };
		LocalMaps*        m_here{ };

		// only names already asked for can time out.
		std::vector< std::uint64_t > m_pending;
		std::vector< player_t >      m_asked;
		float                        m_until_request{ };
		float                        m_rest{ };
	};
}
