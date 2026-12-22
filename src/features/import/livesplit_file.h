#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// a LiveSplit splits file (.lss), read for the import (#1244, #1255): the
// game and category names, the speedrun.com metadata, the start offset, every
// attempt and each segment's PB split, best segment, other comparisons and
// time in each attempt. Times are in ticks (1/60 s, rounded to the nearest,
// as the client's timer counts), in Game Time when the file has any and else
// in Real Time. Also LiveSplit's own settings file, for its recent splits.
// Nothing here touches the store or the UI.
namespace p2sr::livesplit_import {
	// one attempt of the file's history.
	struct lss_attempt_t {
		std::int32_t m_id;
		std::int32_t m_ticks;       // the final time; no_time for an attempt that was reset
		std::int64_t m_ended_at;    // UTC unix seconds; 0 when the file doesn't say
		std::int64_t m_started_at;  // the same for its start
	};

	// a segment's time in one attempt (its SegmentHistory): no_time for a
	// split the attempt skipped. an attempt has one for every segment it
	// finished, so the segments it has tell where it reset.
	struct lss_time_t {
		std::int32_t m_attempt;
		std::int32_t m_ticks;
	};

	// one segment: the PB's time at its end (from the run's start) and its
	// best segment, each no_time when the file has none.
	struct lss_segment_t {
		std::string               m_name;
		std::int32_t              m_pb_ticks;
		std::int32_t              m_gold_ticks;
		std::vector< lss_time_t > m_history;  // by attempt, in the file's order
	};

	// one speedrun.com variable of the run's metadata: "Chapter" = "Chapter 3".
	struct lss_variable_t {
		std::string m_name;
		std::string m_value;
	};

	struct lss_run_t {
		std::string                  m_game;
		std::string                  m_category;
		std::int32_t                 m_offset_ticks{ };  // the time the timer starts at; negative for a delay
		std::uint32_t                m_attempt_count{ };
		bool                         m_game_time{ };  // the times are Game Time; else Real Time
		std::vector< lss_attempt_t > m_attempts;      // in the file's order (oldest first)
		std::vector< lss_segment_t > m_segments;

		// what the import can't bring over but names on the review: the
		// comparisons besides Personal Best ("Best Split Times", a runner's
		// own), and the speedrun.com metadata, which helps guess the category.
		std::vector< std::string >    m_comparisons;
		std::string                   m_platform;
		std::string                   m_region;
		std::vector< lss_variable_t > m_variables;
	};

	// one file of LiveSplit's recent splits list.
	struct recent_splits_t {
		std::string m_path;  // as LiveSplit keeps it
		std::string m_game;
		std::string m_category;
	};

	// the file's text into run; false, with why in problem, for text that
	// isn't a LiveSplit splits file (no Run with Segments) or isn't XML.
	bool parse_lss( std::string_view text, lss_run_t& run, std::string& problem );

	// reads and parses the file at path (UTF-8).
	bool read_lss( const std::string& path, lss_run_t& run, std::string& problem );

	// LiveSplit's settings file (settings.cfg in its folder): its recent
	// splits, newest first; false for text that isn't one (no RecentSplits).
	bool parse_recent_splits( std::string_view text, std::vector< recent_splits_t >& recent );

	// a LiveSplit time ("1:02:03.4560000", "-00:00:01.5", "1.02:03:04", a
	// day before the dot) in ticks, rounded to the nearest; false for
	// anything else.
	bool parse_time( std::string_view text, std::int32_t& ticks ) noexcept;

	// a LiveSplit date ("12/31/2025 18:04:05", UTC) as unix seconds; false
	// for anything else.
	bool parse_date( std::string_view text, std::int64_t& seconds ) noexcept;
}
