#include "map_about.h"

#include "clock.h"
#include "display_format.h"
#include "render/ui_fonts.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace p2sr::workshop {
	namespace {
		using row_t = MapAbout::row_t;

		const ui_field_t row_fields[]{
		    { "author", ui_value_t::text, offsetof( row_t, m_author ), sizeof( row_t::m_author ) },
		    { "written", ui_value_t::text, offsetof( row_t, m_written ), sizeof( row_t::m_written ) },
		    { "text", ui_value_t::text, offsetof( row_t, m_text ), sizeof( row_t::m_text ) },
		};
	}

	void MapAbout::bind( model_binder_t& bind ) {
		bind.value( "rating", m_shown.m_rating );
		bind.value( "votes", m_shown.m_votes );
		bind.value( "subscribers", m_shown.m_subscribers );
		bind.value( "updated", m_shown.m_updated );
		bind.value( "description", m_shown.m_description );
		bind.value( "described", m_shown.m_described );
		bind.value( "description_waiting", m_shown.m_waiting );
		bind.value( "commented", m_shown.m_commented );
		bind.value( "comment_count", m_shown.m_comments );
		bind.list( "comments", row_fields, m_shown.m_rows.data( ), m_shown.m_row_count );
		bind.value( "about_turn", m_shown.m_turn );
	}

	// -- the answers --

	const MapAbout::answers_t* MapAbout::find( std::uint64_t item ) const noexcept {
		for( const answers_t& answers : m_answers ) {
			if( answers.m_item == item )
				return &answers;
		}

		return nullptr;
	}

	MapAbout::answers_t& MapAbout::keep( std::uint64_t item ) {
		for( answers_t& answers : m_answers ) {
			if( answers.m_item == item )
				return answers;
		}

		// the oldest one makes room.
		if( m_answers.size( ) == kept_maps )
			m_answers.erase( m_answers.begin( ) );

		m_answers.emplace_back( );
		m_answers.back( ).m_item = item;

		return m_answers.back( );
	}

	void MapAbout::set_details( map_details_t details ) {
		answers_t& answers = keep( details.m_item );
		const bool news    = details.m_item == m_item && !answers.m_detailed;
		answers.m_details  = std::move( details );
		answers.m_detailed = true;

		if( news )
			write( );
	}

	void MapAbout::set_comments( map_comments_t comments ) {
		answers_t& answers  = keep( comments.m_item );
		answers.m_comments  = std::move( comments );
		answers.m_commented = true;

		// they come under a description that stays.
		if( answers.m_item == m_item && answers.m_detailed )
			write_comments( answers.m_comments );
	}

	void MapAbout::set_author( std::uint64_t author, const std::string& name ) {
		for( answers_t& answers : m_answers ) {
			bool wrote{ };

			for( comment_t& comment : answers.m_comments.m_newest ) {
				if( comment.m_author_id != author )
					continue;

				comment.m_author = name;
				wrote            = true;
			}

			if( wrote && answers.m_item == m_item && m_shown.m_commented )
				write_comments( answers.m_comments );
		}
	}

	void MapAbout::fail( std::uint64_t item ) {
		const answers_t* const answers = find( item );
		if( item != m_item || ( answers && answers->m_detailed ) )
			return;

		m_failed = true;
		write( );
	}

	void MapAbout::clear( ) {
		m_answers.clear( );
		m_any = false;
	}

	// -- the map shown --

	bool MapAbout::show( std::uint64_t item, bool offline ) {
		if( m_any && item == m_item && offline == m_offline )
			return false;

		m_any     = true;
		m_item    = item;
		m_offline = offline;
		m_failed  = false;
		write( );

		return lacks_answers( );
	}

	bool MapAbout::lacks_answers( ) const noexcept {
		if( !m_any || m_item == 0 || m_offline )
			return false;

		const answers_t* const answers = find( m_item );

		return !answers || !answers->m_detailed || !answers->m_commented;
	}

	// all of it anew, as another page. nothing of the map before is left.
	void MapAbout::write( ) {
		const answers_t* const answers = find( m_item );
		const bool             known   = answers && answers->m_detailed;

		write_details( known ? answers->m_details : map_details_t{ } );
		m_shown.m_waiting   = !known && !m_failed && !m_offline && m_item != 0;
		m_shown.m_commented = false;
		m_shown.m_row_count = 0;
		++m_shown.m_turn;

		if( known && answers->m_commented )
			write_comments( answers->m_comments );

		if( known )
			return;

		if( m_offline )
			write_note( "The description and the comments show here once Steam can be reached." );
		else if( m_item == 0 )
			write_note( "This map's page on the Workshop isn't known, so there is no description." );
		else if( m_failed )
			write_note( "Steam didn't give the description." );
		else
			write_note( "Getting the description\xE2\x80\xA6" );
	}

	void MapAbout::write_note( const char* note ) {
		m_shown.m_described = false;
		copy_text( m_shown.m_description, note );
	}

	void MapAbout::write_details( const map_details_t& details ) {
		const bool          known = details.m_item != 0;
		const std::uint64_t votes = static_cast< std::uint64_t >( details.m_votes_up ) + details.m_votes_down;

		copy_text( m_shown.m_rating, display::missing_text );
		copy_text( m_shown.m_votes, display::missing_text );
		copy_text( m_shown.m_subscribers, display::missing_text );
		copy_text( m_shown.m_updated, display::missing_text );

		if( known )
			display::format_number( static_cast< std::int64_t >( votes ), m_shown.m_votes, sizeof( m_shown.m_votes ) );

		if( votes > 0 )
			display::format_share( details.m_votes_up, votes, m_shown.m_rating, sizeof( m_shown.m_rating ) );

		if( details.m_subscribers >= 0 )
			display::format_number( details.m_subscribers, m_shown.m_subscribers, sizeof( m_shown.m_subscribers ) );

		if( details.m_updated > 0 )
			display::format_when( details.m_updated, unix_time( ), m_shown.m_updated, sizeof( m_shown.m_updated ) );

		if( details.m_description.empty( ) ) {
			write_note( "This map has no description." );
			return;
		}

		m_shown.m_described = true;
		copy_text( m_shown.m_description, details.m_description );
		load_fallback_fonts( missing_font_scripts( m_shown.m_description ) );
	}

	void MapAbout::write_comments( const map_comments_t& comments ) {
		const std::int64_t now = unix_time( );
		std::uint32_t      scripts{ };  // the alphabets the comments are in
		m_shown.m_commented = true;
		m_shown.m_row_count = std::min( comments.m_newest.size( ), m_shown.m_rows.size( ) );

		for( std::size_t index = 0; index < m_shown.m_row_count; ++index ) {
			const comment_t& comment = comments.m_newest[ index ];
			row_t&           row     = m_shown.m_rows[ index ];

			copy_text( row.m_author, comment.m_author );
			copy_text( row.m_text, comment.m_text );
			display::format_when( comment.m_written, now, row.m_written, sizeof( row.m_written ) );
			scripts |= missing_font_scripts( row.m_author ) | missing_font_scripts( row.m_text );
		}

		load_fallback_fonts( scripts );

		// how many there are, and that these aren't all.
		char total[ 24 ];
		display::format_number( comments.m_total, total, sizeof( total ) );

		if( comments.m_total == 0 )
			copy_text( m_shown.m_comments, "None yet" );
		else if( comments.m_total > static_cast< std::int64_t >( m_shown.m_row_count ) )
			std::snprintf( m_shown.m_comments, sizeof( m_shown.m_comments ), "The newest %u of %s",
			               static_cast< unsigned >( m_shown.m_row_count ), total );
		else
			copy_text( m_shown.m_comments, total );
	}
}
