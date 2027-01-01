#include "coop_lobby_screen.h"

#include "cm_maps.h"
#include "display_format.h"
#include "find_or_add.h"
#include "text.h"
#include "render/ui_fonts.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

// the coop lobby's lists: the friends to invite with their stars, the courses and their chambers.
namespace p2sr::coop_lobby {
	namespace {
		// the coop chapters of cm_chapters, in order: the course pills.
		const cm_chapter_t* coop_course( std::int32_t course ) noexcept {
			std::int32_t at = 0;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode != cm_mode_t::coop )
					continue;

				if( at++ == course )
					return &chapter;
			}

			return nullptr;
		}

		// the course pill a chamber belongs to.
		std::int32_t course_of( const cm_map_t& map ) noexcept {
			std::int32_t at = 0;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode != cm_mode_t::coop )
					continue;

				if( chapter.m_number == map.m_chapter )
					return at;

				++at;
			}

			return 0;
		}

		// starred friends first, those in the game before the rest, then by name.
		bool friend_before( const lobby_friend_t* friends, const bool* starred, std::size_t left,
		                    std::size_t right ) noexcept {
			if( starred[ left ] != starred[ right ] )
				return starred[ left ];

			// the others keep Steam's order.
			if( !starred[ left ] )
				return false;

			if( friends[ left ].m_in_game != friends[ right ].m_in_game )
				return friends[ left ].m_in_game;

			return compare_without_case( friends[ left ].m_name, friends[ right ].m_name ) < 0;
		}
	}

	std::int32_t coop_map_index( const char* map ) noexcept {
		const cm_map_t* found = map ? find_cm_map( map ) : nullptr;
		return found && found->m_mode == cm_mode_t::coop ? static_cast< std::int32_t >( found - cm_maps ) : -1;
	}

	void order_friends( const lobby_friend_t* friends, const bool* starred, std::size_t count,
	                    std::int32_t* places ) noexcept {
		std::array< std::size_t, CoopLobbyScreen::friend_capacity > rows{ };
		count = std::min( count, rows.size( ) );

		for( std::size_t row = 0; row < count; ++row )
			rows[ row ] = row;

		// sort the rows, then say where each one went.
		std::stable_sort(
		    rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( count ),
		    [ & ]( std::size_t left, std::size_t right ) { return friend_before( friends, starred, left, right ); } );

		for( std::size_t place = 0; place < count; ++place )
			places[ rows[ place ] ] = static_cast< std::int32_t >( place );
	}

	// asks Steam who is there. nothing is published unless the list differs from the one shown.
	void CoopLobbyScreen::refresh_friends( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		m_friend_age                        = 0.0f;

		std::array< lobby_friend_t, friend_capacity > now{ };
		std::size_t                                   count = 0;
		if( actions.m_friends )
			count = std::min( actions.m_friends( actions.m_context, now.data( ), friend_capacity ), friend_capacity );

		if( same_friends( now.data( ), count ) )
			return;

		// the friend the keys are on, before the places change.
		const std::size_t   focused_at = focused_row( );
		const std::uint64_t focused    = focused_at < m_friend_count ? m_friend_ids[ focused_at ].m_id : 0;

		place_friends( now.data( ), count );
		order( );

		// the keys stay on that friend; one who went offline leaves them on the nearest place.
		if( m_friend_focus >= 0 ) {
			const std::size_t row = row_of( focused );
			m_friend_focus        = row < m_friend_count && !m_friends[ row ].m_gone
			                            ? m_friends[ row ].m_place
			                            : std::min( m_friend_focus, m_listed - 1 );
		}

		// a name in a script the theme's fonts lack gets an OS font first.
		std::uint32_t                                scripts = 0;
		std::array< std::uint64_t, friend_capacity > ids{ };
		for( std::size_t at = 0; at < count; ++at ) {
			scripts |= missing_font_scripts( now[ at ].m_name );
			ids[ at ] = now[ at ].m_id;
		}

		load_fallback_fonts( scripts );

		// Steam is asked for new friends' pictures now; the rest are kept.
		m_avatars.request( ids.data( ), count );
		show_avatars( );
		publish( );
	}

	bool CoopLobbyScreen::same_friends( const lobby_friend_t* now, std::size_t count ) const noexcept {
		if( count != static_cast< std::size_t >( m_listed ) )
			return false;

		for( std::size_t at = 0; at < count; ++at ) {
			const lobby_friend_t& shown = m_friend_ids[ m_listed_rows[ at ] ];
			if( shown.m_id != now[ at ].m_id || shown.m_in_game != now[ at ].m_in_game ||
			    std::strcmp( shown.m_name, now[ at ].m_name ) != 0 )
				return false;
		}

		return true;
	}

	// a friend keeps their row, so that it only moves. a new one takes a row that faded out before, never
	// one that is fading now, or a new row.
	void CoopLobbyScreen::place_friends( const lobby_friend_t* now, std::size_t count ) {
		std::array< bool, row_capacity > faded{ };
		for( std::size_t row = 0; row < m_friend_count; ++row ) {
			faded[ row ]            = m_friends[ row ].m_gone;
			m_friends[ row ].m_gone = true;
		}

		// those who stayed or came back keep theirs; row_capacity marks a new one.
		std::array< std::size_t, friend_capacity > rows{ };
		for( std::size_t at = 0; at < count; ++at ) {
			const std::size_t found = row_of( now[ at ].m_id );
			rows[ at ]              = found < m_friend_count ? found : row_capacity;
			if( found < m_friend_count )
				m_friends[ found ].m_gone = false;
		}

		// the new ones.
		for( std::size_t at = 0; at < count; ++at ) {
			std::size_t& row = rows[ at ];
			if( row < row_capacity )
				continue;

			row = 0;
			while( row < m_friend_count && !( faded[ row ] && m_friends[ row ].m_gone ) )
				++row;

			// no row left: one that is fading has to do.
			if( row == row_capacity ) {
				row = 0;
				while( !m_friends[ row ].m_gone )
					++row;
			}

			m_friend_count          = std::max( m_friend_count, row + 1 );
			m_friends[ row ].m_gone = false;
		}

		for( std::size_t at = 0; at < count; ++at ) {
			const std::size_t row   = rows[ at ];
			friend_row_t&     shown = m_friends[ row ];

			m_friend_ids[ row ] = now[ at ];
			m_listed_rows[ at ] = row;

			copy_text( shown.m_name, now[ at ].m_name );
			copy_text( shown.m_detail, now[ at ].m_in_game ? "In Portal 2" : "Online" );
			shown.m_index   = static_cast< std::int32_t >( row );
			shown.m_in_game = now[ at ].m_in_game;
		}

		m_listed = static_cast< std::int32_t >( count );
		m_depth  = std::max( m_depth, m_listed );

		// a row that is gone matches no name, so nobody is invited through it.
		for( std::size_t row = 0; row < m_friend_count; ++row ) {
			if( m_friends[ row ].m_gone )
				m_friend_ids[ row ].m_name[ 0 ] = '\0';
		}
	}

	// the row of a friend; m_friend_count: none.
	std::size_t CoopLobbyScreen::row_of( std::uint64_t id ) const noexcept {
		std::size_t row = 0;
		while( row < m_friend_count && m_friend_ids[ row ].m_id != id )
			++row;

		return row;
	}

	// the row the keys are on; m_friend_count: none.
	std::size_t CoopLobbyScreen::focused_row( ) const noexcept {
		std::size_t row = 0;
		while( row < m_friend_count && ( m_friends[ row ].m_gone || m_friends[ row ].m_place != m_friend_focus ) )
			++row;

		return row;
	}

	// the listed rows' stars and places; only when the list or a star changes.
	void CoopLobbyScreen::order( ) {
		const auto count = static_cast< std::size_t >( m_listed );

		std::array< lobby_friend_t, friend_capacity > listed{ };
		std::array< bool, friend_capacity >           starred_rows{ };
		std::array< std::int32_t, friend_capacity >   places{ };

		for( std::size_t at = 0; at < count; ++at ) {
			listed[ at ]       = m_friend_ids[ m_listed_rows[ at ] ];
			starred_rows[ at ] = starred( listed[ at ].m_id );
		}

		order_friends( listed.data( ), starred_rows.data( ), count, places.data( ) );
		for( std::size_t at = 0; at < count; ++at ) {
			friend_row_t& row = m_friends[ m_listed_rows[ at ] ];
			row.m_starred     = starred_rows[ at ];
			row.m_place       = places[ at ];
		}
	}

	void CoopLobbyScreen::load_stars( ) {
		m_stars.clear( );
		Config* config = m_sources.m_config;
		if( !config )
			return;

		// the setting that keeps them.
		setting_info_t info{ };
		info.m_name         = starred_setting;
		info.m_owner        = "client";
		info.m_section      = "Menu";
		info.m_label        = "Starred friends";
		info.m_description  = "The Steam friends starred in the coop lobby's invite list; they're listed first.";
		info.m_type         = setting_type_t::text;
		info.m_default_text = "";
		info.m_store        = setting_store_t::state;

		m_star_setting = find_or_add( *config, info );

		// "<id>,<id>,...".
		const char* text = m_star_setting != invalid_setting ? config->text( m_star_setting ) : nullptr;
		while( text && *text ) {
			char*               end = nullptr;
			const std::uint64_t id  = std::strtoull( text, &end, 10 );
			if( end == text )
				break;

			if( id != 0 )
				m_stars.push_back( id );

			text = *end == ',' ? end + 1 : end;
		}
	}

	void CoopLobbyScreen::save_stars( ) {
		Config* config = m_sources.m_config;
		if( !config || m_star_setting == invalid_setting )
			return;

		std::string text;
		for( const std::uint64_t id : m_stars ) {
			if( !text.empty( ) )
				text += ',';

			text += std::to_string( id );
		}

		config->set_text( m_star_setting, text.c_str( ) );
	}

	bool CoopLobbyScreen::starred( std::uint64_t id ) const noexcept {
		return std::find( m_stars.begin( ), m_stars.end( ), id ) != m_stars.end( );
	}

	bool CoopLobbyScreen::toggle_star( std::size_t row ) {
		if( row >= m_friend_count || m_friends[ row ].m_gone )
			return false;

		// one press stars, the next takes it back.
		const std::uint64_t id    = m_friend_ids[ row ].m_id;
		const auto          found = std::find( m_stars.begin( ), m_stars.end( ), id );
		if( found != m_stars.end( ) )
			m_stars.erase( found );
		else
			m_stars.push_back( id );

		save_stars( );

		// the list orders again, and the focus follows the friend.
		const bool focused = m_friend_focus >= 0 && m_friend_focus == m_friends[ row ].m_place;
		order( );
		if( focused )
			m_friend_focus = m_friends[ row ].m_place;

		publish( );
		return true;
	}

	void CoopLobbyScreen::move_friend_focus( std::int32_t step ) {
		if( m_listed == 0 )
			return;

		m_friend_focus = std::clamp( m_friend_focus + step, 0, m_listed - 1 );
		publish( );
	}

	void CoopLobbyScreen::show_avatars( ) {
		for( std::size_t row = 0; row < m_friend_count; ++row )
			copy_text( m_friends[ row ].m_avatar, m_avatars.source( m_friend_ids[ row ].m_id ) );
	}

	// the courses' pills.
	void CoopLobbyScreen::build_courses( ) {
		m_course_count = 0;
		for( std::int32_t course = 0; coop_course( course ); ++course ) {
			if( m_course_count == course_capacity )
				break;

			course_row_t& row = m_courses[ m_course_count++ ];
			std::snprintf( row.m_label, sizeof( row.m_label ), "%u", static_cast< unsigned >( course + 1 ) );
			row.m_index = course;
		}
	}

	// the course's name and its chambers.
	void CoopLobbyScreen::build_chambers( ) {
		m_chamber_count             = 0;
		m_course_name[ 0 ]          = '\0';
		const cm_chapter_t* chapter = coop_course( m_course );

		if( !chapter )
			return;

		copy_text( m_course_name, chapter->m_name );

		// every coop map of the course, numbered from 01.
		std::size_t number = 0;
		for( std::size_t index = 0; index < cm_map_count && m_chamber_count < chamber_capacity; ++index ) {
			const cm_map_t& map = cm_maps[ index ];
			if( map.m_mode != cm_mode_t::coop || map.m_chapter != chapter->m_number )
				continue;

			chamber_row_t& row = m_chambers[ m_chamber_count++ ];
			copy_text( row.m_name, map.m_name );
			display::format_chamber_number( ++number, row.m_number, sizeof( row.m_number ) );
			row.m_index = static_cast< std::int32_t >( index );
		}
	}

	// picks map, on its own course's page.
	void CoopLobbyScreen::select_map( const char* map ) {
		const std::int32_t index = coop_map_index( map );
		if( index < 0 || index == m_selected )
			return;

		const std::int32_t course = course_of( cm_maps[ index ] );
		if( course != m_course ) {
			m_course = course;
			build_chambers( );
		}

		m_selected = index;
	}

	bool CoopLobbyScreen::select_course( std::int32_t course ) {
		if( course < 0 || static_cast< std::size_t >( course ) >= m_course_count || !m_view.m_can_pick )
			return false;

		m_course = course;
		build_chambers( );
		publish( );

		return true;
	}
}
