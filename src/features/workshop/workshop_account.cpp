#include "workshop_screen.h"

#include "stranger_text.h"

#include <utility>

// what the Workshop page asks Steam about its maps, and what comes back: subscriptions, votes, authors' names, and the
// marked map's facts, description and comments.
namespace p2sr::workshop {
	namespace {
		// Steam is still busy with the press before, or refused this one.
		constexpr const char* not_taken{ "Steam didn't take it. Try again in a moment" };
	}

	// -- the player's own account --

	// false, and says why, when Steam can't be asked about this map.
	bool WorkshopScreen::asks_steam( const map_t* map ) {
		if( !map )
			return false;

		if( offline( ) )
			notify( m_missing, toast_t::info );
		else if( !map->m_item )
			notify( "This map's page on the Workshop isn't known", toast_t::info );

		return !offline( ) && map->m_item != 0;
	}

	void WorkshopScreen::subscribe( ) {
		const map_t* chosen = map( m_marked );

		if( !asks_steam( chosen ) )
			return;

		const bool subscribe = !chosen->m_subscribed;

		if( !m_sources.m_subscribe || !m_sources.m_subscribe( m_sources.m_context, chosen->m_item, subscribe ) )
			warn( not_taken );
	}

	void WorkshopScreen::press_vote( std::int32_t vote ) {
		if( vote == static_cast< std::int32_t >( vote_t::up ) || vote == static_cast< std::int32_t >( vote_t::down ) )
			this->vote( static_cast< vote_t >( vote ) );
	}

	void WorkshopScreen::vote( vote_t vote ) {
		const map_t* chosen = map( m_marked );

		// the same vote again changes nothing: Steam takes none back.
		if( m_card.m_vote == static_cast< std::int32_t >( vote ) || !asks_steam( chosen ) )
			return;

		if( !m_sources.m_vote || !m_sources.m_vote( m_sources.m_context, chosen->m_item, vote ) )
			warn( not_taken );
	}

	// the vote the player gave the marked map before.
	void WorkshopScreen::read_vote( ) {
		const map_t* chosen = map( m_marked );

		if( chosen && chosen->m_item && !offline( ) && m_sources.m_read_vote )
			m_sources.m_read_vote( m_sources.m_context, chosen->m_item );
	}

	void WorkshopScreen::read_details( ) {
		const map_t* chosen = map( m_marked );

		if( chosen && m_about.lacks_answers( ) && m_sources.m_read_details )
			m_sources.m_read_details( m_sources.m_context, chosen->m_item );
	}

	// -- what Steam tells --

	// the row stays in Subscribed until the list is opened again, so a wrong press can be taken back.
	void WorkshopScreen::set_subscribed( std::uint64_t item, bool subscribed ) {
		for( map_t& map : m_maps ) {
			if( map.m_item == item )
				map.m_subscribed = subscribed;
		}

		write_card( );
		publish_all( );
	}

	void WorkshopScreen::set_vote( std::uint64_t item, vote_t vote ) {
		const map_t* chosen = map( m_marked );

		if( !chosen || chosen->m_item != item )
			return;

		m_card.m_vote = static_cast< std::int32_t >( vote );
		publish_all( );
	}

	void WorkshopScreen::set_author( std::uint64_t author, const std::string& name ) {
		for( map_t& map : m_maps ) {
			if( map.m_author_id == author )
				map.m_author = clean_line( name, "" );
		}

		m_about.set_author( author, clean_line( name, "" ) );
		write_rows( );
		write_card( );
		publish_all( );
	}

	void WorkshopScreen::show_details( map_details_t details ) {
		m_about.set_details( std::move( details ) );
		publish_all( );
	}

	void WorkshopScreen::show_comments( map_comments_t comments ) {
		m_about.set_comments( std::move( comments ) );
		publish_all( );
	}

	void WorkshopScreen::fail_details( std::uint64_t item ) {
		m_about.fail( item );
		publish_all( );
	}
}
