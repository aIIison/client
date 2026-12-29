#pragma once

#include "component.h"
#include "steam/steam_ugc.h"
#include "steam_call.h"
#include "steam_functions.h"
#include "workshop_maps.h"

#include <cstdint>
#include <memory>
#include <string>

// asks Steam about one map by its page on the Workshop, for the coop lobby. nothing runs while nothing is asked. Game
// thread only.
namespace p2sr::workshop {
	struct item_t {
		map_t         m_map;            // m_id is 0 when Steam has nothing of it
		std::uint64_t m_picture{ };     // its picture's file
		std::string   m_steam_file{ };  // the name its file has on Steam
	};

	// the map as the stock game names it, "workshop/<number>/<file>", for the file name Steam gives.
	std::string stock_map_name( std::uint64_t number, const std::string& steam_file );

	class ItemQuery : public SelfAdding< ItemQuery, Component > {
	public:
		// after this long no answer comes any more.
		static constexpr float answer_seconds{ 10.0f };

		ItemQuery( );
		~ItemQuery( ) override;

		void remove( ) override;

		// Steam's functions are there then.
		void first_frame( ) override;

		// false when a function is missing: then every question ends without an answer.
		bool connect( const steam_functions_t& functions );

		// an earlier question isn't waited for any more.
		void ask( std::uint64_t item );
		void tick( float seconds );
		void stop( );

		// null while Steam is asked.
		const item_t* answer( ) const noexcept {
			return m_query == sdk::k_UGCQueryHandleInvalid ? &m_item : nullptr;
		}

	private:
		using answer_t = sdk::SteamUGCQueryCompleted_t;

		void on_answer( const answer_t* answer );
		void read( );

		steam_functions_t     m_steam{ };
		bool                  m_ready{ };
		std::uint64_t         m_query{ sdk::k_UGCQueryHandleInvalid };
		float                 m_waited{ };
		bool                  m_answered{ };
		bool                  m_good{ };
		item_t                m_item;
		SteamCall< answer_t > m_call;

		// nearly 10 KB, so it stays off the stack.
		std::unique_ptr< sdk::SteamUGCDetails_t > m_details;
	};
}
