// the key map's rows for its document: the keys of the picture, and the actions by kind in their columns.
#include "key_map_views.h"

#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <iterator>

namespace p2sr::game_options {
	namespace {
		struct kind_t {
			const char* m_label;
			const char* m_colour;
			std::size_t m_column;  // where its actions stand
		};

		// in job_kind_t's order.
		constexpr kind_t kinds[]{
		    { "Movement", "#5B9DFF", 0 },
		    { "Portal gun", "#43C6AC", 0 },
		    { "Runs", "#F2C14E", 1 },
		    { "Practice", "#B48CFF", 2 },
		    { "Coop", "#7FD16A", 2 },
		    { "Game", "#868C96", 1 },
		    { "Your actions", "#F07FB4", 1 },
		};
		static_assert( std::size( kinds ) == job_kind_count );

		// the kinds from the top of a column down: the player's own come before the game's.
		constexpr job_kind_t kind_order[]{
		    job_kind_t::movement,
		    job_kind_t::portal_gun,
		    job_kind_t::runs,
		    job_kind_t::own,
		    job_kind_t::game,
		    job_kind_t::practice,
		    job_kind_t::coop,
		};
		static_assert( std::size( kind_order ) == job_kind_count );

		const kind_t& kind_of( job_kind_t kind ) noexcept {
			return kinds[ static_cast< std::size_t >( kind ) ];
		}

		bool wheel( std::int32_t code ) noexcept {
			return code == settings::key_wheel_up || code == settings::key_wheel_down;
		}

		// the names of the keys that do an action. both ways of the wheel are one.
		std::vector< std::string > key_names( const std::vector< std::int32_t >& codes ) {
			const bool both = std::count_if( codes.begin( ), codes.end( ), wheel ) == 2;

			std::vector< std::string > names;
			for( const std::int32_t code : codes ) {
				if( !both || !wheel( code ) )
					names.push_back( short_key_name( code ) );
			}

			if( both )
				names.push_back( "Wheel" );

			return names;
		}

		action_view_t action_view( const map_action_t& action, std::size_t index, std::int32_t chosen ) {
			const std::vector< std::int32_t >& codes = action.m_keys;

			action_view_t view{ };
			view.m_index = static_cast< std::int32_t >( index );
			view.m_lit   = std::find( codes.begin( ), codes.end( ), chosen ) != codes.end( );
			copy_text( view.m_label, action.m_name.m_label );
			copy_text( view.m_colour, kind_colour( action.m_name.m_kind ) );

			// two of its keys, then how many more.
			const std::vector< std::string > names = key_names( codes );

			if( !names.empty( ) )
				copy_text( view.m_key, names[ 0 ] );
			if( names.size( ) > 1 )
				copy_text( view.m_second_key, names[ 1 ] );
			if( names.size( ) > 2 )
				copy_text( view.m_more, "+" + std::to_string( names.size( ) - 2 ) );

			return view;
		}
	}

	const char* kind_colour( job_kind_t kind ) noexcept {
		return kind_of( kind ).m_colour;
	}

	const char* kind_label( job_kind_t kind ) noexcept {
		return kind_of( kind ).m_label;
	}

	std::string in_place( map_place_t place ) {
		std::string label = map_place_label( place );
		label[ 0 ]        = lowercase( label[ 0 ] );

		return "in " + label;
	}

	std::string short_key_name( std::int32_t code ) {
		if( code >= settings::key_mouse_1 && code <= settings::key_mouse_5 )
			return "M" + std::to_string( code - settings::key_mouse_1 + 1 );

		if( wheel( code ) )
			return code == settings::key_wheel_up ? "Wheel up" : "Wheel down";

		const char* const name = settings::key_display_name( code );

		return name ? name : "";
	}

	// -- the picture --

	key_view_t place_key( const board_key_t& key, std::size_t index ) {
		key_view_t view{ };
		view.m_index = static_cast< std::int32_t >( index );
		view.m_part  = static_cast< std::int32_t >( key.m_part );
		view.m_known = key.m_code != settings::key_none;

		// the mouse's two big buttons.
		if( key.m_code == settings::key_mouse_1 || key.m_code == settings::key_mouse_1 + 1 )
			view.m_shape = key.m_code - settings::key_mouse_1 + 1;

		view.m_left   = key.m_left / board_width * 100.0f;
		view.m_top    = key.m_top / board_height * 100.0f;
		view.m_width  = key.m_width / board_width * 100.0f;
		view.m_height = key.m_height / board_height * 100.0f;

		copy_text( view.m_label, key.m_label );
		copy_text( view.m_colour, kind_colour( job_kind_t::game ) );

		return view;
	}

	namespace {
		// a key as wide as one and a quarter has room for a long word.
		constexpr float whole_word_width{ 70.0f };

		// a long word breaks at its line end on a narrow key only.
		std::string fitted( const std::string& job, const board_key_t& key ) {
			const std::size_t split = job.find( "-\n" );
			if( split == std::string::npos || key.m_width < whole_word_width )
				return job;

			return job.substr( 0, split ) + job.substr( split + 2 );
		}
	}

	void show_face( const KeyMap& map, const board_key_t& key, map_place_t place, key_view_t& view ) {
		key_face_t face = map.face( key.m_code, place );

		// the game keeps Esc for its menu.
		if( key.m_code == settings::key_escape ) {
			face.m_job  = "Menu";
			face.m_kind = job_kind_t::game;
		}

		face.m_job         = fitted( face.m_job, key );
		const bool changed = face.m_job != view.m_job;
		view.m_turned      = view.m_turned != changed;

		// what it does.
		view.m_bound = !face.m_job.empty( );
		copy_text( view.m_job, face.m_job );
		copy_text( view.m_colour, kind_colour( face.m_kind ) );

		// its tag, and whether the place picked changes it.
		view.m_warning = face.m_warning;
		view.m_lit     = face.m_lit && place != map_place_t::everywhere;
		view.m_faded   = !face.m_lit && place != map_place_t::everywhere;
		copy_text( view.m_tag, face.m_tag );
	}

	// -- the actions --

	std::vector< action_view_t > action_column( const std::vector< map_action_t >& actions, std::size_t column,
	                                            std::int32_t chosen, bool searching ) {
		std::vector< action_view_t > rows;

		for( const job_kind_t kind : kind_order ) {
			if( kind_of( kind ).m_column != column )
				continue;

			action_view_t heading{ };
			heading.m_index   = -1;
			heading.m_heading = true;
			copy_text( heading.m_label, kind_label( kind ) );
			copy_text( heading.m_colour, kind_colour( kind ) );
			rows.push_back( heading );

			for( std::size_t index = 0; index < actions.size( ); ++index ) {
				if( actions[ index ].m_name.m_kind == kind )
					rows.push_back( action_view( actions[ index ], index, chosen ) );
			}

			// the way to a new one, after the player's own.
			if( kind == job_kind_t::own && !searching ) {
				action_view_t added{ };
				added.m_index = static_cast< std::int32_t >( actions.size( ) );
				added.m_new   = true;
				copy_text( added.m_label, "New action" );
				copy_text( added.m_colour, kind_colour( kind ) );
				rows.push_back( added );
			}

			// a kind that a filter or a search leaves nothing of has no heading.
			if( rows.back( ).m_heading )
				rows.pop_back( );
		}

		return rows;
	}
}
