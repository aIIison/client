#pragma once

#include "steam_functions.h"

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

		// asks for it once, and tells it when it comes.
		void await( std::uint64_t player );

		void tick( float seconds );

		// nothing is waited for any more.
		void stop( );

	private:
		struct player_t {
			std::uint64_t m_id;
			std::int32_t  m_looks;
		};

		steam_functions_t m_steam{ };
		WorkshopScreen*   m_page{ };
		LocalMaps*        m_here{ };

		std::vector< player_t > m_waiting;
		float                   m_rest{ };
	};
}
