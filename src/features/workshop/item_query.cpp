#include "item_query.h"

#include "callback.h"
#include "client.h"
#include "stranger_text.h"

#include <algorithm>
#include <utility>

namespace p2sr::workshop {
	// it takes the last part of Steam's path, and writes spaces as '_'.
	std::string stock_map_name( std::uint64_t number, const std::string& steam_file ) {
		const std::size_t folder = steam_file.find_last_of( "/\\" );
		std::string       file   = folder == std::string::npos ? steam_file : steam_file.substr( folder + 1 );

		file.resize( std::min( file.size( ), file.rfind( '.' ) ) );
		std::replace( file.begin( ), file.end( ), ' ', '_' );

		return "workshop/" + std::to_string( number ) + "/" + file;
	}

	ItemQuery::ItemQuery( ) : SelfAdding{ "workshop_item", stage_t::menus } {
	}

	ItemQuery::~ItemQuery( ) {
		stop( );
	}

	void ItemQuery::remove( ) {
		stop( );
	}

	void ItemQuery::first_frame( ) {
		client( ).require( connect( find_steam_functions( ) ),
		                   "the coop lobby can't ask Steam about workshop maps: its library lacks a function" );
	}

	bool ItemQuery::connect( const steam_functions_t& functions ) {
		stop( );
		m_ready = found_all( functions );
		if( !m_ready )
			return false;

		m_steam   = functions;
		m_details = std::make_unique< sdk::SteamUGCDetails_t >( );
		m_call.connect( m_steam.m_wait, m_steam.m_forget );

		return true;
	}

	void ItemQuery::ask( std::uint64_t item ) {
		stop( );

		sdk::ISteamUGC* const ugc = m_ready && item != 0 ? m_steam.m_ugc( ) : nullptr;
		if( !ugc )
			return;

		m_waited   = 0.0f;
		m_answered = false;
		m_query    = m_steam.m_query_items( ugc, &item, 1 );

		const bool made = m_query != sdk::k_UGCQueryHandleInvalid;

		if( !made || !m_call.wait( m_steam.m_send( ugc, m_query ), member_callback< &ItemQuery::on_answer >, this ) )
			stop( );
	}

	void ItemQuery::stop( ) {
		m_call.cancel( );
		m_item = { };
		drop_query( m_steam, m_query );
	}

	// Steam is in the middle of its own list then, so the answer is only noted.
	void ItemQuery::on_answer( const answer_t* answer ) {
		m_answered = true;
		m_good     = found_item( answer );
	}

	void ItemQuery::tick( float seconds ) {
		if( m_query == sdk::k_UGCQueryHandleInvalid )
			return;

		m_waited += seconds;
		if( m_answered )
			read( );
		else if( m_waited >= answer_seconds )
			stop( );
	}

	void ItemQuery::read( ) {
		sdk::ISteamUGC* const ugc  = m_steam.m_ugc( );
		const bool            read = m_good && ugc && m_steam.m_read( ugc, m_query, 0, m_details.get( ) );
		item_t                item;

		// a map that was taken down has no file any more.
		if( read && m_details->m_eResult == sdk::k_EResultOK && m_details->m_hFile != sdk::k_UGCHandleInvalid ) {
			char picture[ 512 ]{ };
			m_steam.m_read_picture( ugc, m_query, 0, picture, sizeof( picture ) );

			item.m_map.m_id        = m_details->m_hFile;
			item.m_map.m_item      = m_details->m_nPublishedFileId;
			item.m_map.m_author_id = m_details->m_ulSteamIDOwner;
			item.m_map.m_name      = clean_line( m_details->m_rgchTitle, "" );
			item.m_map.m_picture   = picture;
			item.m_map.m_size      = m_details->m_nFileSize;
			item.m_picture         = m_details->m_hPreviewFile;
			item.m_steam_file      = m_details->m_pchFileName;
		}

		stop( );
		m_item = std::move( item );
	}
}
