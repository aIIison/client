#include "workshop_screen.h"

#include "display_format.h"
#include "map_picture.h"
#include "render/ui_fonts.h"
#include "stranger_text.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <vector>

// what the Workshop page shows: its rows, the marked map's card, the download and the texts around them.
namespace p2sr::workshop {
	namespace {
		// a map without a picture keeps the source of the last one, which is drawn until it has faded out.
		void show_picture( const char* source, char ( &shown )[ 48 ], bool& pictured ) {
			pictured = source[ 0 ] != '\0';

			if( pictured )
				copy_text( shown, source );
		}
	}

	void WorkshopScreen::write_rows( ) {
		const std::int32_t end = std::min( m_first + row_capacity, m_total );
		m_row_count            = static_cast< std::size_t >( end - m_first );

		// the alphabets the names are in.
		std::uint32_t scripts{ };

		for( std::int32_t index = m_first; index < end; ++index ) {
			const map_t& shown = *map( index );
			row_t&       row   = m_rows[ row_window_slot( index, row_capacity ) ];

			row.m_row = index;
			write_row( shown, row );
			scripts |= missing_font_scripts( row.m_name ) | missing_font_scripts( row.m_author );
		}

		load_fallback_fonts( scripts );
	}

	void WorkshopScreen::write_row( const map_t& map, row_t& row ) const {
		copy_text( row.m_name, map.m_name );
		copy_text( row.m_author, map.m_author );
		row.m_coop = map.m_coop;
		show_picture( m_pictures.for_row( map.m_id ), row.m_picture, row.m_pictured );

		const std::int32_t pb = m_sources.m_pb ? m_sources.m_pb( m_sources.m_context, map ) : no_time;
		display::format_time( pb, row.m_pb, sizeof( row.m_pb ) );

		if( downloading( ) && m_download.m_id == map.m_id )
			std::snprintf( row.m_state, sizeof( row.m_state ), "%d%%", static_cast< int >( m_progress.m_percent ) );
		else
			copy_text( row.m_state, map.m_file.empty( ) ? "" : "On this PC" );
	}

	// without a marked map it keeps the last one's texts while it fades out.
	void WorkshopScreen::write_card( ) {
		const map_t* chosen = map( m_marked );

		if( !chosen )
			return;

		copy_text( m_card.m_name, chosen->m_name );
		copy_text( m_card.m_author, chosen->m_author );
		show_picture( m_pictures.for_card( chosen->m_id ), m_card.m_picture, m_card.m_pictured );
		m_card.m_known      = chosen->m_item != 0;
		m_card.m_coop       = chosen->m_coop;
		m_card.m_here       = !chosen->m_file.empty( );
		m_card.m_ours       = m_sources.m_ours && m_sources.m_ours( m_sources.m_context, chosen->m_id );
		m_card.m_subscribed = chosen->m_subscribed;
		m_confirm           = m_confirm && m_card.m_here;

		const std::int32_t pb = m_sources.m_pb ? m_sources.m_pb( m_sources.m_context, *chosen ) : no_time;
		display::format_time( pb, m_card.m_pb, sizeof( m_card.m_pb ) );

		if( chosen->m_size > 0 )
			display::format_size( chosen->m_size, m_card.m_size, sizeof( m_card.m_size ) );
		else
			copy_text( m_card.m_size, display::missing_text );

		// another map, or its page became known: Steam is asked about it once the player rests.
		if( m_about.show( chosen->m_item, offline( ) ) )
			m_card_rest = rest_seconds;
	}

	// the marked map's picture, or a chamber's when none will come. while either may still come, what shows stays.
	void WorkshopScreen::write_backdrop( ) {
		if( !m_open )
			return;

		const map_t* chosen = map( m_marked );

		if( !chosen ) {
			if( !m_asking )
				m_backdrop.select( plain_chamber );

			return;
		}

		const char* picture = m_pictures.behind( chosen->m_id );

		if( picture[ 0 ] )
			m_backdrop.select( picture );
		else if( m_pictures.missing( { chosen->m_id, chosen->m_picture } ) )
			m_backdrop.select( plain_chamber );
		else
			m_backdrop.select( m_backdrop.shown( ) );
	}

	// one that ended keeps its texts while they fade out.
	void WorkshopScreen::write_progress( ) {
		m_progress.m_running = downloading( );

		if( !m_progress.m_running )
			return;

		char received[ 24 ];
		char total[ 24 ];
		display::format_size( m_download.m_received, received, sizeof( received ) );
		display::format_size( m_download.m_total, total, sizeof( total ) );

		copy_text( m_progress.m_name, clean_line( m_download.m_name, "Unnamed map" ) );
		m_progress.m_percent = download_percent( m_download );

		// Steam may not have said the size yet.
		const char* then = m_play_after == m_download.m_id ? ", then it starts" : "";

		// or how far it is.
		if( m_download.m_total > 0 && m_download.m_received == 0 )
			std::snprintf( m_progress.m_text, sizeof( m_progress.m_text ), "%s%s", total, then );
		else if( m_download.m_total > 0 )
			std::snprintf( m_progress.m_text, sizeof( m_progress.m_text ), "%s of %s%s", received, total, then );
		else
			std::snprintf( m_progress.m_text, sizeof( m_progress.m_text ), "%s%s", received, then );
	}

	void WorkshopScreen::write_subtitle( ) {
		const auto  count  = static_cast< unsigned >( m_maps.size( ) );
		const char* plural = count == 1 ? "" : "s";

		// Steam orders what it finds by how well it fits, in Popular as in New.
		if( !whole_list( list( ) ) && m_search[ 0 ] ) {
			copy_text( m_subtitle, "Search results" );
			return;
		}

		switch( list( ) ) {
		case list_t::subscribed:
			copy_text( m_subtitle, "Your subscribed maps" );

			// Steam gives them 50 at a time.
			if( count > 0 && !m_more )
				std::snprintf( m_subtitle, sizeof( m_subtitle ), "%u subscribed map%s", count, plural );

			break;
		case list_t::on_this_pc:
			copy_text( m_subtitle, "Your maps on this PC" );

			if( count > 0 )
				std::snprintf( m_subtitle, sizeof( m_subtitle ), "%u map%s on this PC", count, plural );

			break;
		case list_t::popular:
			copy_text( m_subtitle, "Popular in the last 7 days" );
			break;
		default:
			copy_text( m_subtitle, "The newest maps first" );
			break;
		}
	}

	// what the list says while it is empty.
	void WorkshopScreen::write_note( const char* problem ) {
		// a list with maps keeps the last text while it fades out.
		if( !m_empty )
			return;

		const bool on_this_pc = list( ) == list_t::on_this_pc;

		if( m_asking )
			copy_text( m_note, on_this_pc ? "Looking for your maps\xE2\x80\xA6" : "Getting the maps from Steam\xE2\x80\xA6" );
		else if( problem && problem[ 0 ] )
			copy_text( m_note, problem );
		else if( m_search[ 0 ] )
			copy_text( m_note, "No map matches the search." );
		else if( players( ) != players_t::any && !m_maps.empty( ) )
			copy_text( m_note, players( ) == players_t::two ? "No maps for two players here." : "No maps for one player here." );
		else if( on_this_pc )
			copy_text( m_note, "No workshop maps on this PC yet. Download one in Popular or New and it shows up here." );
		else if( list( ) == list_t::subscribed )
			copy_text( m_note, "No subscribed maps yet. Subscribe to one in Popular or New and it shows up here." );
		else
			copy_text( m_note, "Steam has no maps here right now." );
	}

	// the marked map's first, then the other rows'.
	void WorkshopScreen::want_pictures( ) {
		std::vector< Pictures::wanted_t > wanted;

		if( const map_t* chosen = map( m_marked ) )
			wanted.push_back( { chosen->m_id, chosen->m_picture } );

		for( std::int32_t row = m_first; row < m_first + static_cast< std::int32_t >( m_row_count ); ++row ) {
			if( row != m_marked )
				wanted.push_back( { map( row )->m_id, map( row )->m_picture } );
		}

		m_pictures.request( wanted );
	}

	void WorkshopScreen::publish( ) {
		write_backdrop( );

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// a scroll changes nothing else.
	void WorkshopScreen::publish_rows( ) {
		m_sources.m_ui->dirty( m_model, "rows" );
		m_sources.m_ui->dirty( m_model, "first" );
	}

	void WorkshopScreen::notify( const char* text, toast_t kind ) {
		m_sources.m_ui->toast( text, kind );
	}
}
