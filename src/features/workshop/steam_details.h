#pragma once

#include "comments.h"
#include "component.h"
#include "steam/steam_ugc.h"
#include "steam_call.h"
#include "steam_functions.h"

#include <cstdint>
#include <memory>

// asks Steam for what the Workshop page's card says about one map: its facts and its description first, then its
// comments. only for the map the player rests on, while the page is open. Game thread only.
namespace p2sr::workshop {
	class SteamLists;
	class WorkshopScreen;

	class SteamDetails : public SelfAdding< SteamDetails, Component > {
	public:
		SteamDetails( );

		void first_frame( ) override;

		// stop( ), and ends the comments' worker.
		void remove( ) override;

		// the lists know whether Steam can be reached, and the names of who commented. they are connected before it.
		void connect( WorkshopScreen& page, SteamLists& lists, const steam_functions_t& functions );

		// for the comments; tests replace it. before the first read( ).
		void set_transport( Comments::transport_fn_t transport, void* context ) noexcept {
			m_comments.set_transport( transport, context );
		}

		// the page is told the details, then the comments. an earlier item's aren't wanted any more.
		void read( std::uint64_t item );

		void tick( float seconds );

		// nothing is waited for any more.
		void stop( );

	private:
		using answer_t = sdk::SteamUGCQueryCompleted_t;

		bool send( std::uint64_t item );
		void on_answer( const answer_t* answer );
		bool read_details( );
		void drop_query( );
		void show_comments( map_comments_t comments );

		steam_functions_t m_steam{ };
		WorkshopScreen*   m_page{ };
		SteamLists*       m_lists{ };

		// the question that is out, and how it was answered.
		std::uint64_t         m_item{ };
		std::uint64_t         m_query{ sdk::k_UGCQueryHandleInvalid };
		float                 m_waited{ };
		bool                  m_answered{ };
		bool                  m_good{ };
		SteamCall< answer_t > m_call;

		// nearly 10 KB, so it stays off the stack.
		std::unique_ptr< sdk::SteamUGCDetails_t > m_details;

		Comments m_comments;
	};
}
