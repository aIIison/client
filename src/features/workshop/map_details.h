#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the Workshop page's card says about one map besides its row: Steam's facts and description, and the newest
// comments. its texts are ready to show (stranger_text.h).
namespace p2sr::workshop {
	struct map_details_t {
		std::uint64_t m_item{ };
		std::uint64_t m_author_id{ };  // a SteamID
		std::string   m_description;   // empty without one
		std::int64_t  m_updated{ };    // unix time
		std::uint32_t m_votes_up{ };
		std::uint32_t m_votes_down{ };
		std::int64_t  m_subscribers{ -1 };  // -1 while unknown
	};

	struct comment_t {
		std::uint64_t m_author_id{ };  // a SteamID
		std::string   m_author;        // empty until it is known
		std::int64_t  m_written{ };    // unix time
		std::string   m_text;
	};

	struct map_comments_t {
		std::uint64_t            m_item{ };
		std::int64_t             m_total{ };  // all there are
		std::vector< comment_t > m_newest;    // the newest first
	};

	// the comments the card shows at most.
	inline constexpr std::size_t shown_comments{ 10 };

	// reads what Steam's web address for comments answers (docs/re/steam_ugc.md), without the names. false when it has
	// another shape.
	bool parse_comments( const std::string& answer, map_comments_t& comments );
}
