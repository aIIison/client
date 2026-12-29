#include "fullgame_categories.h"

#include "cm_maps.h"
#include "game_maps.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// finding a fullgame category, how its runs start, which maps are theirs and what its splits are called.
namespace p2sr::fullgame {
	const category_t* find_category( const char* id, bool experimental ) noexcept {
		for( const category_t& category : categories ) {
			if( !equal_without_case( category.m_id, id ) )
				continue;

			const bool offered = !category.m_experimental || experimental;

			return offered ? &category : nullptr;
		}

		return nullptr;
	}

	// -- how a run starts --

	const start_choice_t* find_start_choice( const char* id ) noexcept {
		for( const start_choice_t& choice : start_choices ) {
			if( equal_without_case( choice.m_id, id ) )
				return &choice;
		}

		return nullptr;
	}

	const rule_t& start_rule( const category_t& category, const start_choice_t& choice ) noexcept {
		return category.m_start_choice ? choice.m_rule : category.m_start;
	}

	std::int32_t start_ticks( const category_t& category, const start_choice_t& choice ) noexcept {
		return category.m_start_choice ? choice.m_ticks : category.m_start_ticks;
	}

	start_plan_t start_plan( const category_t& category, const start_choice_t& choice ) noexcept {
		const char* save = category.m_start_choice ? choice.m_save : nullptr;
		const char* map  = save ? nullptr : category.m_first_map;

		return { map, save, category.m_session };
	}

	bool load_line( const char* save, char* out, std::size_t size ) noexcept {
		const bool named = save && save[ 0 ];
		if( !named || !out || size == 0 )
			return false;

		// a name that could end the command early is refused.
		if( std::strpbrk( save, ";\"\r\n" ) )
			return false;

		const int written = std::snprintf( out, size, "sv_bonus_challenge 0; load %s", save );

		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	// -- a chapter run's setups --

	chapter_setup_t chapter_setup( const category_t& category, bool betsrighter, bool fly ) noexcept {
		// a chapter category starts on its chapter's first map; a full game starts in chapter 1, and coop
		// has neither.
		const std::uint8_t chapter = category.m_coop ? 0 : map_chapter( category.m_first_map );

		chapter_setup_t setup{ };
		setup.m_betsrighter = betsrighter && chapter >= 2 && chapter <= 9;
		setup.m_fly         = fly && chapter == 9;

		return setup;
	}

	void store_category( const category_t& category, char* out, std::size_t size,
	                     const chapter_setup_t& setup ) noexcept {
		if( !out || size == 0 )
			return;

		std::snprintf( out, size, "fullgame:%s%s%s", category.m_id, setup.m_betsrighter ? "_bets" : "",
		               setup.m_fly ? "_fly" : "" );
	}

	// -- a run's maps --

	bool run_map( const category_t& category, const char* map ) noexcept {
		const cm_mode_t mode = category.m_coop ? cm_mode_t::coop : cm_mode_t::single_player;

		if( const cm_map_t* chamber = find_cm_map( map ) )
			return chamber->m_mode == mode;

		const transition_map_t* transition = find_transition_map( map );

		return transition && transition->m_mode == mode;
	}

	namespace {
		// a map's place in play order; game_map_count for a map that has none.
		std::size_t play_place( const char* map ) noexcept {
			const cm_map_t* maps  = game_maps( );
			std::size_t     place = 0;

			while( place < game_map_count && std::strcmp( maps[ place ].m_file, map ) != 0 )
				++place;

			return place;
		}

		// a coop map outside every course: the calibration course, the hubs and the credits.
		bool outside_courses( const char* map ) noexcept {
			const transition_map_t* transition = find_transition_map( map );

			return transition && transition->m_mode == cm_mode_t::coop;
		}
	}

	bool leads_to( const category_t& category, const char* map, const char* next ) noexcept {
		// the hub, or the one from before Art Therapy.
		if( category.m_coop )
			return std::strcmp( next, "mp_coop_lobby_3" ) == 0 || std::strcmp( next, "mp_coop_lobby_2" ) == 0;

		// the map after it in play order.
		const std::size_t place = play_place( next );

		return place > 0 && place < game_map_count && std::strcmp( game_maps( )[ place - 1 ].m_file, map ) == 0;
	}

	bool skips_to( const char* furthest, const char* map ) noexcept {
		if( !furthest[ 0 ] || outside_courses( furthest ) || outside_courses( map ) )
			return false;

		return play_place( map ) > play_place( furthest ) + 1;
	}

	const char* furthest_map( const category_t& category, const char* furthest, const char* map ) noexcept {
		if( outside_courses( map ) ) {
			// a course run starts on its course's first level.
			const bool course = !outside_courses( category.m_first_map );

			return course ? furthest : map;
		}

		const bool further = !furthest[ 0 ] || outside_courses( furthest ) || play_place( map ) > play_place( furthest );

		return further ? map : furthest;
	}

	// -- a run's splits and rules --

	std::uint8_t map_chapter( const char* map ) noexcept {
		if( const cm_map_t* chamber = find_cm_map( map ) )
			return chamber->m_chapter;

		const transition_map_t* transition = find_transition_map( map );

		return transition ? transition->m_chapter : 0;
	}

	void map_split_name( const char* map, char* out, std::size_t size ) noexcept {
		const char* name = map;

		if( const cm_map_t* chamber = find_cm_map( map ) )
			name = chamber->m_name;
		else if( const transition_map_t* transition = find_transition_map( map ) )
			name = transition->m_name;

		copy_text( out, size, name );
	}

	void chapter_split_name( std::uint8_t chapter, bool coop, const char* first_map, char* out,
	                         std::size_t size ) noexcept {
		const char* name = cm_chapter_name( coop ? cm_mode_t::coop : cm_mode_t::single_player, chapter );
		if( name )
			copy_text( out, size, name );
		else
			map_split_name( first_map, out, size );
	}

	namespace {
		// does one of the splits have this name already?
		bool name_taken( const timer::live_split_t* splits, std::size_t count, const char* name ) noexcept {
			for( std::size_t index = 0; index < count; ++index ) {
				if( std::strncmp( splits[ index ].m_split.m_name, name, max_store_split_name ) == 0 )
					return true;
			}

			return false;
		}
	}

	void unique_split_name( const timer::live_split_t* splits, std::size_t count, const char* name, char* out,
	                        std::size_t size ) noexcept {
		constexpr int last_number = static_cast< int >( max_store_splits ) + 1;

		copy_text( out, size, name );

		for( int number = 2; name_taken( splits, count, out ) && number <= last_number; ++number )
			std::snprintf( out, size, "%s (%d)", name, number );
	}

	triggers::trigger_set_t rule_set( const rule_t& rule ) {
		// the rule in the matcher's own terms.
		triggers::rule_t matched;
		matched.m_name = "rule";

		// what the rule waits for.
		switch( rule.m_kind ) {
		case rule_kind_t::entity:
			matched.m_kind          = triggers::rule_kind_t::entity;
			matched.m_target_name   = rule.m_target_name;
			matched.m_input_name    = rule.m_input_name;
			matched.m_has_parameter = rule.m_parameter != nullptr;

			// any parameter does, unless the rule names one.
			if( rule.m_parameter )
				matched.m_parameter = rule.m_parameter;

			break;
		case rule_kind_t::load:
			// the map alone says it.
			matched.m_kind = triggers::rule_kind_t::load;
			break;
		case rule_kind_t::end:
			matched.m_kind = triggers::rule_kind_t::end;
			break;
		}

		// the only rule of a set for its map.
		triggers::trigger_set_t set;
		set.m_name           = "fullgame";
		set.m_maps           = { rule.m_map };
		set.m_default_action = triggers::action_t::start;
		set.m_rules.push_back( matched );

		return set;
	}
}
