#include "steam_details.h"

#include "callback.h"
#include "steam_lists.h"
#include "stranger_text.h"
#include "workshop_screen.h"

#include <utility>

namespace p2sr::workshop {
	SteamDetails::SteamDetails( ) : SelfAdding{ "workshop_details", stage_t::menus } {
		after< SteamLists >( );
	}

	void SteamDetails::first_frame( ) {
		SteamLists& lists = get< SteamLists >( );

		if( lists.connected( ) )
			connect( get< WorkshopScreen >( ), lists, find_steam_functions( ) );
	}

	void SteamDetails::connect( WorkshopScreen& page, SteamLists& lists, const steam_functions_t& functions ) {
		stop( );
		m_steam   = functions;
		m_page    = &page;
		m_lists   = &lists;
		m_details = std::make_unique< sdk::SteamUGCDetails_t >( );
		m_call.connect( m_steam.m_wait, m_steam.m_forget );
	}

	void SteamDetails::stop( ) {
		drop_query( );
		m_comments.stop( );
	}

	void SteamDetails::remove( ) {
		stop( );
		m_comments.remove( );
	}

	// -- asking --

	void SteamDetails::read( std::uint64_t item ) {
		if( !m_page )
			return;

		stop( );

		if( m_lists->missing( ) || !send( item ) )
			m_page->fail_details( item );
	}

	bool SteamDetails::send( std::uint64_t item ) {
		sdk::ISteamUGC* const ugc = m_steam.m_ugc( );
		m_item                    = item;
		m_waited                  = 0.0f;
		m_answered                = false;
		m_query                   = m_steam.m_query_items( ugc, &item, 1 );

		if( m_query == sdk::k_UGCQueryHandleInvalid )
			return false;

		// without it only the description's first words come.
		if( m_steam.m_long_description )
			m_steam.m_long_description( ugc, m_query, true );

		const std::uint64_t call = m_steam.m_send( ugc, m_query );
		const bool          sent = m_call.wait( call, member_callback< &SteamDetails::on_answer >, this );

		if( !sent )
			drop_query( );

		return sent;
	}

	void SteamDetails::drop_query( ) {
		m_call.cancel( );
		workshop::drop_query( m_steam, m_query );
	}

	// -- the answers --

	// Steam is in the middle of its own list then, so the answer is only noted.
	void SteamDetails::on_answer( const answer_t* answer ) {
		m_answered = true;
		m_good     = found_item( answer );
	}

	void SteamDetails::tick( float seconds ) {
		map_comments_t comments;
		if( m_comments.take( comments ) )
			show_comments( std::move( comments ) );

		if( m_query == sdk::k_UGCQueryHandleInvalid )
			return;

		m_waited += seconds;
		if( !m_answered && m_waited < SteamLists::answer_seconds )
			return;

		const bool read = m_answered && m_good && read_details( );
		drop_query( );

		if( !read )
			m_page->fail_details( m_item );
	}

	// false when Steam has nothing of the item any more.
	bool SteamDetails::read_details( ) {
		sdk::ISteamUGC* const ugc = m_steam.m_ugc( );
		if( !ugc || !m_steam.m_read( ugc, m_query, 0, m_details.get( ) ) || m_details->m_eResult != sdk::k_EResultOK )
			return false;

		map_details_t details;
		details.m_item        = m_item;
		details.m_author_id   = m_details->m_ulSteamIDOwner;
		details.m_description = plain_text( m_details->m_rgchDescription );
		details.m_updated     = m_details->m_rtimeUpdated ? m_details->m_rtimeUpdated : m_details->m_rtimeCreated;
		details.m_votes_up    = m_details->m_unVotesUp;
		details.m_votes_down  = m_details->m_unVotesDown;

		std::uint64_t subscribers{ };
		if( m_steam.m_statistic && m_steam.m_statistic( ugc, m_query, 0, sdk::k_EItemStatistic_NumSubscriptions, &subscribers ) )
			details.m_subscribers = static_cast< std::int64_t >( subscribers );

		m_comments.ask( m_item, details.m_author_id );
		m_page->show_details( std::move( details ) );

		return true;
	}

	void SteamDetails::show_comments( map_comments_t comments ) {
		SteamNames& names = m_lists->names( );

		for( comment_t& comment : comments.m_newest ) {
			comment.m_author = clean_line( names.name( comment.m_author_id ), "" );

			if( comment.m_author.empty( ) )
				names.await( comment.m_author_id );
		}

		m_page->show_comments( std::move( comments ) );
	}
}
