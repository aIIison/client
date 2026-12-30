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

		// asks for it once, and tells it when it comes.
		void await( std::uint64_t player, bool list_only = false );

		// Drop unsent requests for the list being replaced. Local maps can still need the same names.
		void leave_list( );

		void tick( float seconds );

		// nothing is waited for any more.
		void stop( );

	private:
		// Steam delivers replies together. A page of replies can stall the game for 200 ms (#2236).
		static constexpr int   request_limit{ 2 };
		static constexpr float request_seconds{ 0.3f };

		void ask_batch( );

		struct player_t {
			std::uint64_t m_id;
			std::int32_t  m_looks;
			bool          m_list_only;
		};

		steam_functions_t m_steam{ };
		WorkshopScreen*   m_page{ };
		LocalMaps*        m_here{ };

		// The first m_asked players are waiting for replies. The rest are still in line to be asked.
		std::vector< player_t > m_waiting;
		std::size_t             m_asked{ };
		int                     m_available{ request_limit };
		float                   m_until_request{ };
		float                   m_rest{ };
	};
}
