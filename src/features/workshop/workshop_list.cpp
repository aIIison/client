#include "workshop_screen.h"

#include "local_maps.h"
#include "steam_details.h"
#include "steam_lists.h"
#include "stranger_text.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <utility>

// the Workshop page's list: asking for one, what its answer and this PC change of it, and the search.
namespace p2sr::workshop {
	namespace {
		bool holds( const std::vector< map_t >& maps, std::uint64_t id ) {
			return std::any_of( maps.begin( ), maps.end( ), [ id ]( const map_t& map ) { return map.m_id == id; } );
		}
	}

	// -- asking for a list --

	void WorkshopScreen::pick_list( std::int32_t list ) {
		if( list >= 0 && list < static_cast< std::int32_t >( list_t::count ) )
			show_list( static_cast< list_t >( list ) );
	}

	void WorkshopScreen::show_list( list_t list ) {
		if( list == this->list( ) )
			return;

		m_list = static_cast< std::int32_t >( list );
		ask_list( );
	}

	void WorkshopScreen::pick_players( std::int32_t players ) {
		// over a map the session says for how many.
		if( !m_over_map && players >= 0 && players < static_cast< std::int32_t >( players_t::count ) )
			show_players( static_cast< players_t >( players ) );
	}

	// Steam picks from its own lists; a whole one is here already.
	void WorkshopScreen::show_players( players_t players ) {
		if( players == this->players( ) )
			return;

		m_players = static_cast< std::int32_t >( players );

		if( !whole_list( list( ) ) ) {
			ask_list( );
			return;
		}

		++m_turn;
		find( );
		write_note( nullptr );
		publish_all( );
	}

	// from its first page on, with nothing of the last list left.
	void WorkshopScreen::ask_list( ) {
		m_search_rest = 0.0f;
		m_more        = false;
		m_more_failed = false;
		m_maps.clear( );
		find( );

		++m_turn;
		ask_page( 1 );
		publish_all( );
	}

	void WorkshopScreen::ask_page( std::int32_t page ) {
		m_page = page;
		++m_request;

		// only the maps on this PC are there without Steam.
		m_failed = offline( );

		if( offline( ) && list( ) != list_t::on_this_pc ) {
			m_asking = false;
			write_note( m_missing );
			return;
		}

		m_asking = true;
		write_note( nullptr );

		request_t request{ };
		request.m_number  = m_request;
		request.m_list    = list( );
		request.m_search  = whole_list( list( ) ) ? "" : m_search;
		request.m_page    = page;
		request.m_players = whole_list( list( ) ) ? players_t::any : players( );

		if( send( request ) )
			return;

		// nobody will answer.
		answer_t none;
		none.m_number  = m_request;
		none.m_problem = "The maps couldn't be loaded.";
		show_answer( std::move( none ) );
	}

	// false when it can't be asked for.
	bool WorkshopScreen::send( const request_t& request ) {
		LocalMaps& here = get< LocalMaps >( );

		if( request.m_list == list_t::on_this_pc )
			return here.ask( request );

		// which of Steam's maps are here may have changed too.
		if( request.m_page == 1 )
			here.refresh( );

		return get< SteamLists >( ).ask( request );
	}

	// each frame: what came in since the last one. the maps on this PC first: they tell Steam's part which names are missing.
	void WorkshopScreen::tick_lists( float seconds ) {
		get< LocalMaps >( ).tick( );
		get< SteamLists >( ).tick( seconds );
		get< SteamDetails >( ).tick( seconds );
	}

	// closed: no answer is wanted any more.
	void WorkshopScreen::stop_lists( ) {
		get< SteamLists >( ).stop( );
		get< SteamDetails >( ).stop( );
		get< LocalMaps >( ).stop( );
	}

	void WorkshopScreen::show_answer( answer_t answer ) {
		if( !showing( ) || !m_asking || answer.m_number != m_request )
			return;

		m_asking = false;

		// later maps only make the list longer. when they don't come, the next scroll or arrow key asks again.
		const bool failed = !answer.m_problem.empty( );

		if( failed && m_page > 1 ) {
			--m_page;
			m_more_failed = true;
			notify( "More maps couldn't be loaded", toast_t::warning );
			return;
		}

		// the first ones come as a new page.
		if( m_page == 1 )
			++m_turn;

		m_more   = answer.m_more;
		m_failed = m_failed || failed;

		complete( answer.m_maps );
		add_maps( m_maps, std::move( answer.m_maps ) );
		find( );

		// nobody scrolls in a new page yet.
		if( m_page == 1 )
			m_picture_rest = at_once;

		write_note( answer.m_problem.c_str( ) );
		publish_all( );
	}

	// what this PC knows of the maps of an answer: their files, and for its own list the subscriptions.
	void WorkshopScreen::complete( std::vector< map_t >& maps ) const {
		const LocalMaps& here  = get< LocalMaps >( );
		SteamLists&      steam = get< SteamLists >( );

		for( map_t& map : maps ) {
			if( map.m_file.empty( ) )
				map.m_file = here.file( map.m_id );

			if( list( ) == list_t::on_this_pc && map.m_item != 0 )
				map.m_subscribed = steam.subscribed( map.m_item );
		}
	}

	void WorkshopScreen::update_maps( std::vector< map_t > here ) {
		if( !showing( ) || m_asking )
			return;

		complete( here );

		// one that isn't here any more goes from this PC's list, and the mark to the one after it, or before it.
		if( list( ) == list_t::on_this_pc ) {
			if( m_total > 1 && !holds( here, m_marked_id ) )
				set_mark( m_marked + 1 < m_total ? m_marked + 1 : m_marked - 1 );

			const auto gone = [ &here ]( const map_t& shown ) { return !holds( here, shown.m_id ); };
			m_maps.erase( std::remove_if( m_maps.begin( ), m_maps.end( ), gone ), m_maps.end( ) );
		}

		// the others stay in their places.
		const LocalMaps& local = get< LocalMaps >( );

		for( map_t& shown : m_maps ) {
			shown.m_file = local.file( shown.m_id );

			for( const map_t& map : here ) {
				if( map.m_id != shown.m_id )
					continue;

				shown.m_file = map.m_file;
				shown.m_coop = map.m_coop;

				if( list( ) != list_t::on_this_pc )
					break;

				shown.m_item      = map.m_item;
				shown.m_author_id = map.m_author_id;
				shown.m_name      = clean_line( map.m_name, "Unnamed map" );
				shown.m_author    = clean_line( map.m_author, "" );
				shown.m_picture   = map.m_picture;
				break;
			}
		}

		if( list( ) == list_t::on_this_pc ) {
			add_maps( m_maps, std::move( here ) );
			write_note( nullptr );
		}

		find( );
		publish_all( );
	}

	// the next page, once the rows bound reach the end of what is there.
	void WorkshopScreen::ask_more( ) {
		if( m_more && !m_more_failed && !m_asking && m_first + row_capacity >= m_total )
			ask_page( m_page + 1 );
	}

	void WorkshopScreen::retry( ) {
		if( !m_failed )
			return;

		read_missing( );
		ask_list( );
	}

	// -- the search --

	void WorkshopScreen::search( const char* text ) {
		if( std::strcmp( m_search, text ) == 0 )
			return;

		copy_text( m_search, text );

		// Steam searches its own lists, once the player stops typing.
		if( !whole_list( list( ) ) ) {
			m_search_rest = typing_seconds;
			return;
		}

		find( );
		write_note( nullptr );
		publish_all( );
	}

	void WorkshopScreen::focus_search( std::int32_t focused ) {
		m_searching = focused != 0;
	}

	// the maps the search leaves. the marked one stays marked while it is among them, else the first one is.
	void WorkshopScreen::find( ) {
		// Steam's own lists come filtered.
		const bool whole = whole_list( list( ) );
		find_maps( m_maps, whole ? m_search : "", whole ? players( ) : players_t::any, m_found );

		m_total = static_cast< std::int32_t >( m_found.size( ) );
		m_empty = m_found.empty( );

		const auto         same  = [ this ]( std::size_t index ) { return m_maps[ index ].m_id == m_marked_id; };
		const auto         kept  = std::find_if( m_found.begin( ), m_found.end( ), same );
		const bool         gone  = kept == m_found.end( );
		const std::int32_t row   = gone ? 0 : static_cast< std::int32_t >( kept - m_found.begin( ) );
		const bool         moved = row != m_marked;

		set_mark( m_empty ? -1 : row );

		// the rows bound, and the view: it stays when more maps only came after it.
		m_first = std::clamp( m_first, 0, std::max( 0, m_total - row_capacity ) );

		if( moved )
			show_mark( );

		write_rows( );
		write_subtitle( );
		m_picture_rest = rest_seconds;
	}
}
