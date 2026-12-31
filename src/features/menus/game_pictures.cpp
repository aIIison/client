#include "game_pictures.h"

#include "chamber_backdrop.h"
#include "text.h"
#include "ui_backend.h"

#include <algorithm>
#include <cstdio>
#include <random>

namespace p2sr {
	namespace {
		struct game_picture_t {
			const char*    m_name;
			picture_kind_t m_kind;
		};

		constexpr std::array< game_picture_t, GamePictures::count > game_pictures{ {
		    // the menu's own of the fourth act. the others are too dark to see much of behind a menu.
		    { "background04", picture_kind_t::single_player },

		    // what the loading screens tell in a few pictures for each act, without the close-ups.
		    { "loadingscreen_a1_3", picture_kind_t::single_player },
		    { "loadingscreen_a1_4", picture_kind_t::single_player },
		    { "loadingscreen_a2_3", picture_kind_t::single_player },
		    { "loadingscreen_a3_3", picture_kind_t::single_player },
		    { "loadingscreen_a3_4", picture_kind_t::single_player },
		    { "loadingscreen_a4_3", picture_kind_t::single_player },
		    { "loadingscreen_coop_1", picture_kind_t::coop },
		    { "loadingscreen_coop_2", picture_kind_t::coop },
		    { "loadingscreen_coop_3", picture_kind_t::coop },
		    { "loadingscreen_coop_4", picture_kind_t::coop },
		} };

		// game thread: the one that shows, by its place in the list and its file.
		std::size_t shown_place{ GamePictures::count };
		char        shown_file[ 48 ]{ };
	}

	const char* game_picture( ) noexcept {
		return shown_file;
	}

	void GamePictures::start( std::uint32_t seed ) {
		std::shuffle( m_order.begin( ), m_order.end( ), std::minstd_rand{ seed } );
	}

	bool GamePictures::skips( std::size_t place ) const noexcept {
		const bool other_game = m_wanted != picture_kind_t::any && m_wanted != game_pictures[ place ].m_kind;
		return other_game || place == shown_place;
	}

	bool GamePictures::next( ) {
		while( skips( m_order[ m_next % count ] ) )
			++m_next;

		const std::size_t     place   = m_order[ m_next % count ];
		const game_picture_t& picture = game_pictures[ place ];

		char file[ sizeof( shown_file ) ];
		std::snprintf( file, sizeof( file ), "/p2sr/theme/game/%s.jpg", picture.m_name );

		// one that a screen still has is loaded already.
		if( !ChamberBackdrop::held_by_any( file ) && !UiBackend::instance( ).picture_ready( file ) )
			return false;

		copy_text( shown_file, file );
		shown_place = place;
		m_shown     = picture.m_kind;
		++m_next;

		return true;
	}
}
