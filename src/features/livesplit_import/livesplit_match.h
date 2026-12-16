#pragma once

#include "fullgame/fullgame.h"
#include "livesplit_import/livesplit_file.h"
#include "store.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// how a LiveSplit file's segments become a fullgame category's splits
// (#1244): the category's route as the fullgame timer names its splits (per
// map or per chapter), a guess of the category from the file's category name
// and segments, the segments matched to the route by name and order, and
// what the store is given. Fullgame and chapter categories only; challenge
// mode comes from the boards.
namespace p2sr::livesplit_import {
	// the import's source in the store.
	inline constexpr const char* store_source{ "livesplit" };

	// the most splits a route has: the single player full game per map (62)
	// with room to spare.
	inline constexpr std::size_t max_route{ max_store_splits };

	// a segment no split takes: it is left out, and its time counts in the
	// next matched segment's.
	inline constexpr std::int32_t skipped{ -1 };

	// one split of a category's route.
	struct route_split_t {
		char         m_name[ max_store_split_name ];  // as the fullgame timer names it ("Container Ride", "Hub (2)", "The Cold Boot")
		const char*  m_map;                           // the map it ends on; a chapter split: the chapter's first map
		std::uint8_t m_chapter;                       // the chapter (single player 1 to 9, coop courses 1 to 6); 0 outside one
	};

	struct route_t {
		route_split_t m_splits[ max_route ]{ };
		std::size_t   m_count{ };
	};

	// the splits a run of the category makes, in order: one per map, or one
	// per chapter with chapters (the fullgame_chapter_splits setting). A
	// coop full game goes through the hub before each course, courses in
	// order (Art Therapy last for All Courses).
	void category_route( const fullgame::category_t& category, bool chapters, route_t& route ) noexcept;

	// a segment's name without LiveSplit's subsplit marks: "-Name" and
	// "{Section}Name" are "Name". section, when given, gets "Section" for
	// a section's last segment and stays empty otherwise.
	std::string_view segment_name( std::string_view name, std::string_view* section = nullptr ) noexcept;

	// the section label to show above a segment: the name of the section
	// it opens (the one its run of subsplits ends in), empty when it opens
	// none.
	std::string section_opened( const lss_run_t& run, std::size_t index );

	// whether a segment's name stands for the split: its map's name or file
	// name, a common short name, or its chapter's name or number. LiveSplit's
	// subsplit marks ("-Name", "{Section}Name") and case, spaces and
	// punctuation don't count.
	bool name_matches( const char* segment, const route_split_t& split ) noexcept;

	// the route split each segment goes to (an index, or skipped): by name,
	// in order, each split at most once; when the file has exactly as many
	// segments as the route, the ones no name placed go by their position.
	// match has one entry per segment.
	void match_segments( const lss_run_t& run, const route_t& route, std::vector< std::int32_t >& match );

	// the category the file is most likely for and whether its segments are
	// chapters: from the category name first ("Single Player", "Coop AMC",
	// "Chapter 3", "Solo Course 2", "SLA"), then the name with its
	// speedrun.com variables ("Chapter" = "Chapter 3"), else the route its
	// segment names match best. null when none says.
	const fullgame::category_t* guess_category( const lss_run_t& run, bool& chapters );

	// the chapter setup (fullgame::chapter_setup_t) the file's category
	// name and variables ask for: a word for betsrighter ("Betsrighter",
	// "Bets") or the fly ("Fly", "Crouch fly") turns it on, with "No" in
	// front off; each stays as given when the file doesn't say.
	void guess_setup( const lss_run_t& run, bool& betsrighter, bool& fly );

	// how many segments match counts the route by name (the guess's score).
	std::size_t name_score( const lss_run_t& run, const route_t& route ) noexcept;

	// what the store is given for one category.
	struct import_plan_t {
		splits_import_t        m_import{ };
		std::vector< split_t > m_pb_splits;  // the PB's time at each matched split
		std::vector< split_t > m_golds;      // best segments of the matched splits whose segment starts where the route's does
		std::vector< pb_t >    m_history;    // the PB history from the finished attempts, newest first
	};

	// the import of the file into the category under the store key (a
	// fullgame::store_category). A gold is kept only where a segment is the
	// whole of its split: the segment before it went to the split before.
	// The attempt counts leave out the attempts build_attempts brings as
	// attempts of their own, so the two together count each once.
	void build_import( const lss_run_t& run, const fullgame::category_t& category, const char* store_key, const route_t& route, const std::vector< std::int32_t >& match,
	                   import_plan_t& plan );

	// ---- every attempt (#1255) ----------------------------------------------------

	// attempts further apart than this (from one's end to the next one's
	// start) are in different sessions: the client starts one per game
	// start, and LiveSplit keeps none, so a long break stands for one.
	inline constexpr std::int64_t session_gap_seconds{ 60 * 60 };

	// whether an attempt of the file becomes one of the client's: it has a
	// start or an end time to place it. the rest count only in the totals.
	bool dated( const lss_attempt_t& attempt ) noexcept;

	// what the file's history brings, for the review.
	struct history_summary_t {
		std::uint32_t m_attempts{ };  // dated attempts
		std::uint32_t m_finished{ };
		std::uint32_t m_resets{ };
		std::uint32_t m_sessions{ };
		std::int64_t  m_first_at{ };  // the first attempt's start, the last one's; 0 without attempts
		std::int64_t  m_last_at{ };
	};

	history_summary_t summarize_history( const lss_run_t& run );

	// the file's dated attempts as the client's, oldest first, appended to
	// attempts and splits: each with its result, its final time (a reset's:
	// the time it ran for, at least its last split's), its start and the
	// cumulative time at each route split it reached by the match (no_time
	// for one it skipped). a reset attempt reached the segments it has a
	// time for, so where it ended counts in reset_segments. sessions are
	// left for group_sessions.
	void build_attempts( const lss_run_t& run, const fullgame::category_t& category, const char* store_key, const route_t& route, const std::vector< std::int32_t >& match,
	                     std::vector< imported_attempt_t >& attempts, std::vector< split_t >& splits );

	// sorts attempts by their start and numbers their sessions from 0, a new
	// one after a break of more than session_gap_seconds; how many there are.
	std::uint32_t group_sessions( std::vector< imported_attempt_t >& attempts );

	// the file starts its timer at another time than the category's runs
	// start here (a Vault save start against a new game): more than a second apart.
	bool offset_differs( const lss_run_t& run, std::int32_t start_ticks ) noexcept;
}
