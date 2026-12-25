#include "map_details.h"

#include "json.h"
#include "stranger_text.h"

#include <algorithm>
#include <utility>

namespace p2sr::workshop {
	bool parse_comments( const std::string& answer, map_comments_t& comments ) {
		json::value_t document;
		if( !json::parse( answer.data( ), answer.size( ), document ) )
			return false;

		const json::value_t* const response = json::member( document, "response" );
		if( !response || response->m_type != json::type_t::object )
			return false;

		// a map nobody commented on has an empty response.
		comments.m_total = 0;
		comments.m_newest.clear( );

		if( response->m_items.empty( ) )
			return true;

		const json::value_t* const list = json::member( *response, "comments" );
		if( !list || list->m_type != json::type_t::array )
			return false;

		for( const json::value_t& entry : list->m_items ) {
			comment_t comment;
			comment.m_author_id = static_cast< std::uint64_t >( json::integer( entry, "steamid" ) );
			comment.m_written   = json::integer( entry, "timestamp" );
			comment.m_text      = plain_text( json::text( entry, "text" ) );

			// one of only pictures has nothing left to show.
			if( comment.m_author_id != 0 && !comment.m_text.empty( ) && comments.m_newest.size( ) < shown_comments )
				comments.m_newest.push_back( std::move( comment ) );
		}

		const auto shown = static_cast< std::int64_t >( comments.m_newest.size( ) );
		comments.m_total = std::max( shown, json::integer( *response, "total_count" ) );

		return true;
	}
}
