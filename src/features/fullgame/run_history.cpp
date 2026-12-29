#include "run_history.h"

#include "fullgame.h"

#include <cstring>

// adds a run's visits up, and says its rules in words.
namespace p2sr::fullgame {
	void add_visit( run_history_t& history, visit_t visit, std::int32_t paused ) {
		visit.m_time_here = 1;

		for( const visit_t& before : history.m_visits )
			visit.m_time_here += std::strcmp( before.m_map, visit.m_map ) == 0 ? 1 : 0;

		// what the run has more than before and isn't the level's own.
		const bool         first  = history.m_visits.empty( );
		const std::int32_t before = first ? history.m_offset : history.m_visits.back( ).m_total;
		const std::int32_t extra  = visit.m_total - before - visit.m_ticks;

		visit.m_paused   = paused - history.m_paused;
		visit.m_adjusted = extra - visit.m_paused;
		history.m_paused = paused;

		history.m_visits.push_back( visit );
	}

	// -- the rules --

	bool run_rules_t::operator==( const run_rules_t& other ) const noexcept {
		const bool same_run = m_category == other.m_category && m_start == other.m_start &&
		                      m_setup.m_betsrighter == other.m_setup.m_betsrighter && m_setup.m_fly == other.m_setup.m_fly;

		return same_run && m_chapter_splits == other.m_chapter_splits && m_loads_count == other.m_loads_count &&
		       m_coop_levels == other.m_coop_levels && m_followed == other.m_followed;
	}

	namespace {
		// "@glados RunScriptCode BBPortalPlaced() on sp_a4_finale4", or what the map does.
		std::string rule_text( const rule_t& rule ) {
			const std::string map = rule.m_map;

			if( rule.m_kind == rule_kind_t::load )
				return "the start of " + map;

			if( rule.m_kind == rule_kind_t::end )
				return "the end of " + map + " once the next map loads";

			const std::string parameter = rule.m_parameter ? std::string{ " " } + rule.m_parameter : "";

			return std::string{ rule.m_target_name } + " " + rule.m_input_name + parameter + " on " + map;
		}

		std::string start_text( const category_t& category, const start_choice_t& start ) {
			const std::string choice = category.m_start_choice ? std::string{ "start " } + start.m_id : "start";
			const std::string ticks  = std::to_string( start_ticks( category, start ) );

			return choice + " at " + rule_text( start_rule( category, start ) ) + ", with " + ticks + " ticks";
		}

		std::string end_text( const category_t& category ) {
			std::string text = category.m_every_end ? "end at the last of " : "end at ";

			for( std::size_t index = 0; index < category.m_end_count; ++index )
				text += ( index ? " and " : "" ) + rule_text( category.m_ends[ index ] );

			return text;
		}

		const char* session_text( session_t session ) noexcept {
			switch( session ) {
			case session_t::coop:
				return "coop with a partner";

			case session_t::splitscreen:
				return "coop alone in splitscreen";

			case session_t::single_player:
				break;
			}

			return "single player";
		}

		std::string route_text( const category_t& category ) {
			if( category.m_required_courses )
				return "every map of courses 1 to " + std::to_string( category.m_required_courses );

			return category.m_allow_skips ? "a level's own end may skip maps" : "no map skipped";
		}

		// what counts apart from the levels.
		std::string counted_text( const run_rules_t& rules ) {
			const category_t& category = *rules.m_category;
			std::string       text     = rules.m_coop_levels ? "levels count from their resume to their transition"
			                                                 : "levels count from their start to their end";

			text += rules.m_loads_count ? "; loads count" : "; loads don't count";
			text += category.m_menu_timed ? "; the menu counts" : "; the menu doesn't count";
			text += category.m_coop ? "; pauses don't count"
			                        : std::string{ "; pauses count on " } + wakeup_map + " only";

			return text;
		}
	}

	std::string rules_text( const run_rules_t& rules ) {
		const category_t& category = *rules.m_category;

		// what is run, from where to where.
		std::string text = std::string{ "category " } + category.m_id + ", " + category.m_name;
		text += "; revision " + std::to_string( category_revision );
		text += std::string{ "; " } + session_text( category.m_session );
		text += "; " + start_text( category, *rules.m_start );
		text += "; " + end_text( category );
		text += "; " + route_text( category );

		if( rules.m_setup.m_betsrighter )
			text += "; starts with betsrighter";

		if( rules.m_setup.m_fly )
			text += "; starts with the crouch fly";

		// a guest doesn't know the host's settings.
		if( rules.m_followed )
			return text + "; timed by the coop host's client, whose demos say what counts";

		text += rules.m_chapter_splits ? "; splits per chapter" : "; splits per map";

		return text + "; " + counted_text( rules );
	}
}
