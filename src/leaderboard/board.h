#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr::leaderboard {
	// fixed text sizes, terminating zero included; longer text is cut at a UTF-8 boundary.
	inline constexpr std::size_t max_name{ 64 };
	inline constexpr std::size_t max_profile{ 24 };    // a SteamID64 as text
	inline constexpr std::size_t max_map_id{ 16 };     // a Steam map id as text, e.g. "47458"
	inline constexpr std::size_t max_video_id{ 48 };   // youtube ids may carry "?start=23"
	inline constexpr std::size_t max_timestamp{ 24 };  // "2026-06-12T17:42:44"

	// which board an answer came from.
	enum class source_t : std::uint8_t {
		new_boards,  // preview.portal2.sr (api/v1), the default
		old_boards,  // board.portal2.sr, the fallback
	};

	// a chapter of single player or coop challenge mode. with map_t and parse_chapters/parse_maps, only
	// tests/test_boards.cpp reads these, to check the chamber table against the boards' own lists.
	struct chapter_t {
		std::int32_t m_id;
		std::int32_t m_game_id;
		bool         m_multiplayer;
		char         m_name[ max_name ];
	};

	// a challenge mode map. m_steam_id is the id every board endpoint takes.
	struct map_t {
		std::int32_t m_id;  // the board's own id
		std::int32_t m_chapter_id;
		std::int32_t m_default_category;
		bool         m_public;  // the board lists it publicly
		char         m_steam_id[ max_map_id ];
		char         m_lp_id[ max_map_id ];  // the least-portals board's map id; empty when none
		char         m_name[ max_name ];
	};

	// one player of a board entry.
	struct runner_t {
		char         m_profile[ max_profile ];  // SteamID64
		char         m_name[ max_name ];
		std::int64_t m_demo_id;       // as the board the run came from knows its demo; 0 when none
		std::int64_t m_changelog_id;  // the run's changelog id
		char         m_youtube_id[ max_video_id ];
		char         m_autorender_id[ max_video_id ];
	};

	// one place on a map's board: a single player run, or a coop run with two runners.
	struct board_entry_t {
		std::int32_t m_score;         // centiseconds
		std::int32_t m_rank;          // 1 is the world record; ties share a rank
		float        m_points;        // board points for this place; 0 from the old boards
		std::int32_t m_portals;       // portals placed; -1 when unknown
		std::int32_t m_runner_count;  // 1 or 2
		runner_t     m_runners[ 2 ];
		bool         m_roles;                       // coop: the first runner hosted, as Atlas (blue), and the second was P-body (orange)
		char         m_timestamp[ max_timestamp ];  // UTC, ISO 8601 without zone
	};

	// the player's PB on one map, from their scores.
	struct score_t {
		char         m_map[ max_map_id ];
		std::int32_t m_score;  // centiseconds
		std::int32_t m_rank;
		bool         m_coop;
		char         m_timestamp[ max_timestamp ];
	};

	// the player's points on a board and their place by them.
	struct board_points_t {
		float        m_points;
		std::int32_t m_place;  // 0 without one
	};

	// the most points the player ever had on each board; 0 where that isn't known.
	struct peak_points_t {
		float m_overall;
		float m_single_player;
		float m_coop;
	};

	// where the player stands on the boards, from their profile there.
	struct standing_t {
		char           m_name[ max_name ];  // empty for a player without a time
		board_points_t m_overall;
		board_points_t m_single_player;
		board_points_t m_coop;

		// their places on the maps' boards.
		std::int32_t m_world_records;
		std::int32_t m_top_ten;
		std::int32_t m_maps;  // the maps they have a time on

		peak_points_t m_peak;  // an answer of its own: parse_peak_points
	};

	// one of the player's runs from the changelog: every time they improved on a map, as the board accepted it.
	struct change_t {
		std::int64_t m_id;
		char         m_map[ max_map_id ];
		std::int32_t m_score;  // centiseconds
		char         m_timestamp[ max_timestamp ];
	};

	// the most changelog entries asked for per map.
	inline constexpr std::int32_t max_changes{ 64 };

	// one segment of a run's mtrigger splits as the new boards read them from its demo: "<category> - <rule>",
	// e.g. "Ricochet - Door Trigger", and the ticks from the split before (60 per second; they add up to the
	// run's time).
	struct segment_t {
		char         m_name[ max_name ];
		std::int32_t m_ticks;
	};

	// -- URLs --

	// base is the board's address without a trailing slash, e.g. "https://preview.portal2.sr". map and profile
	// ids are passed as they come from the board (digits only); anything else gives an empty URL.
	std::string sp_board_url( const char* base, const char* map );
	std::string coop_board_url( const char* base, const char* map );
	std::string demo_url( const char* base, std::int64_t demo_id );

	// the player's standing and their peak points, their PB on every map, and their changelog on one map (the newest
	// max_changes).
	std::string standing_url( const char* base, const char* profile );
	std::string peak_points_url( const char* base, const char* profile );
	std::string scores_url( const char* base, const char* profile );
	std::string changelog_url( const char* base, const char* profile, const char* map );

	// the player's page on the boards' website.
	std::string profile_page_url( const char* base, const char* profile );

	// a run's segments by its changelog id (the new boards only).
	std::string segments_url( const char* base, std::int64_t changelog_id );

	// the old boards; base is e.g. "https://board.portal2.sr".
	std::string old_chamber_url( const char* base, const char* map );
	std::string old_demo_url( const char* base, std::int64_t changelog_id );

	// -- parsing --
	// each takes a whole response body and replaces out. false (out empty) when the body isn't the expected
	// JSON; entries missing a required field are skipped rather than failing the whole answer.

	bool parse_chapters( const char* body, std::size_t size, std::vector< chapter_t >& out );
	bool parse_maps( const char* body, std::size_t size, std::vector< map_t >& out );
	bool parse_sp_board( const char* body, std::size_t size, std::vector< board_entry_t >& out );
	bool parse_coop_board( const char* body, std::size_t size, std::vector< board_entry_t >& out );
	bool parse_scores( const char* body, std::size_t size, std::vector< score_t >& out );

	// a player the board doesn't know is an answer too: true, with nothing in it.
	bool parse_standing( const char* body, std::size_t size, standing_t& out );
	bool parse_peak_points( const char* body, std::size_t size, peak_points_t& out );

	// newest first, as the board sends it; banned and unverified runs are left out, so they never count as a
	// PB.
	bool parse_changelog( const char* body, std::size_t size, std::vector< change_t >& out );

	// /changelog/{id}/segments: run order, a segment's own splits in place of it when it lists them. "null"
	// (the run's demo had no mtrigger data, or the boards haven't read it yet) is an answer: true, out empty.
	bool parse_segments( const char* body, std::size_t size, std::vector< segment_t >& out );

	// a board timestamp ("2026-06-12T17:42:44", UTC) in unix seconds; 0 when it isn't one.
	std::int64_t timestamp_seconds( const char* timestamp ) noexcept;

	// the old boards' /chamber/{id}/json, sorted by rank.
	bool parse_old_chamber( const char* body, std::size_t size, std::vector< board_entry_t >& out );

	// -- demos and cache --

	// whether a download's first bytes are a demo's header (demos::demo_magic).
	bool demo_header_valid( const void* data, std::size_t size ) noexcept;

	// whether a cached answer fetched at fetched_at (unix seconds) is still fresh at now for a time-to-live in
	// seconds. a fetch from the future (clock changed) is stale.
	bool cache_fresh( std::int64_t fetched_at, std::int64_t now, std::int64_t ttl ) noexcept;

	// one file in the demo cache.
	struct cached_file_t {
		std::string   m_path;
		std::uint64_t m_size;
		std::int64_t  m_used;  // last use, any monotonic unit; older is smaller
	};

	// the files to delete, least recently used first, so the cache fits in limit bytes. keep is a path that
	// must stay (the file just downloaded).
	std::vector< std::string > files_to_evict( std::vector< cached_file_t > files, std::uint64_t limit,
	                                           const std::string& keep );
}
