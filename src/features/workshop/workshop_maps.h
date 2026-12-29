#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the maps of the Workshop page: what is known of one, what the page asks for and what it is told, and how a map is
// written in a row. Free of the UI and of Steam.
namespace p2sr::workshop {
	// the page's lists, in the order of its tabs.
	enum class list_t : std::int32_t {
		subscribed,
		on_this_pc,
		popular,  // Steam's trend of the last 7 days
		newest,
		count
	};

	// a list whose maps all come at once, so the page itself searches it.
	constexpr bool whole_list( list_t list ) noexcept {
		return list == list_t::subscribed || list == list_t::on_this_pc;
	}

	// how many players a map is for, in the order of the page's filter.
	enum class players_t : std::int32_t {
		any,
		one,
		two,
		count
	};

	enum class vote_t : std::int32_t {
		none,
		up,
		down
	};

	// one map. its texts are as strangers wrote them.
	struct map_t {
		std::uint64_t m_id{ };         // its file's number, the one in its path: a new version of a map is another one
		std::uint64_t m_item{ };       // its page on the Workshop, which a vote and a subscription are for; 0 while unknown
		std::uint64_t m_author_id{ };  // a SteamID; 0 when only the name is known
		std::string   m_name;
		std::string   m_author;   // empty until it is known
		std::string   m_picture;  // the address of its picture; empty without one
		std::string   m_file;     // "workshop/<number>/<file>", as the game starts it; empty while it isn't on this PC
		std::int64_t  m_size{ };  // in bytes; 0 while unknown
		bool          m_subscribed{ };
		bool          m_coop{ };  // for two players
	};

	// what the page asks for: a page of a list, from 1 on.
	struct request_t {
		std::uint32_t m_number;  // the answer carries it back
		list_t        m_list;
		const char*   m_search;  // popular and newest: only maps with this text; borrowed, "" for all
		std::int32_t  m_page;
		players_t     m_players;  // popular and newest: only maps for so many
	};

	struct answer_t {
		std::uint32_t        m_number{ };
		std::vector< map_t > m_maps;     // in the list's order
		bool                 m_more{ };  // another page follows
		std::string          m_problem;  // why there are no maps, as the page says it; empty when all went well
	};

	// the download that runs, or the last one that ended.
	struct download_t {
		enum class state_t : std::uint8_t {
			none,
			running,
			done,
			failed
		};

		std::uint64_t m_id{ };
		char          m_name[ 128 ]{ };  // the map's
		state_t       m_state{ state_t::none };
		std::int64_t  m_received{ };
		std::int64_t  m_total{ };          // 0 while unknown
		char          m_file[ 128 ]{ };    // done: the map_t::m_file it has now
		char          m_problem[ 96 ]{ };  // failed: why, as the page says it
	};

	// how much of a download is there, in whole percent.
	std::int32_t download_percent( const download_t& download ) noexcept;

	// adds a page's maps with clean texts, without those already there: a list moves on between two pages.
	void add_maps( std::vector< map_t >& maps, std::vector< map_t > page );

	// the indexes of the maps for so many players whose name, author or number holds the search, in their order.
	void find_maps( const std::vector< map_t >& maps, const char* search, players_t players, std::vector< std::size_t >& found );
}
