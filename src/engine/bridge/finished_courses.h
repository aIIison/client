#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class IMatchFramework;
	}

	// which player finished which coop map, as the game rules have it (docs/re/coop_campaign.md, "The finished courses of
	// a running hub"): a byte for each map, [2 players][6 courses][16 maps], blue and course 1 first.
	using finished_maps_t = std::array< std::uint8_t, std::size_t{ 2 * 6 * 16 } >;

	// what the game leaves at a level's start in split screen: every map of every course, for both.
	finished_maps_t marked_maps( ) noexcept;

	// courses 1 to count as finished. each player lacks another map of each, so neither has a course alone and the hub
	// asks for no achievement; both have the courses' last maps, or it would give a taunt.
	finished_maps_t finished_maps( std::int32_t count ) noexcept;

	// puts finished_maps( count ) where the list is exactly marked_maps( ). false, with nothing written, anywhere else.
	bool replace_marked( std::uint8_t* list, std::int32_t count ) noexcept;

	// the way back: marked_maps( ) where the list is exactly finished_maps( count ).
	bool restore_marked( std::uint8_t* list, std::int32_t count ) noexcept;

	// Solo Co-op's hub with fewer courses finished, for the running game alone. game thread only.
	class FinishedCourses {
	public:
		static constexpr std::int32_t off{ -1 };
		static constexpr std::int32_t most{ 4 };

		// how the level is when its run starts.
		struct level_t {
			const char* m_map{ "" };
			bool        m_server{ };       // the server runs here
			bool        m_splitscreen{ };  // orange is a player of this game
		};

		// the server's pointer to its game rules, where the list is in them (0 when it wasn't found), and who tells of a
		// match session.
		void use( void* const* game_rules, std::int32_t list_offset, sdk::IMatchFramework* framework ) noexcept;
		bool ready( ) const noexcept;

		// 0 to most courses from the next start of the hub on, or off. false, and off, for any other count or while it isn't
		// ready.
		bool want( std::int32_t count ) noexcept;

		std::int32_t wanted( ) const noexcept {
			return m_count;
		}

		bool on( ) const noexcept {
			return m_count != off;
		}

		// only this map reads the list for its reveals.
		static bool hub( const char* map ) noexcept;

		// right after the game marked every map: what kept the list as it is, or null once it is written.
		const char* write( void* rules, const level_t& level ) noexcept;

		// a list was written in this run of the game. an instant savestate can bring one back later, so this stays.
		bool written( ) const noexcept {
			return m_written != 0;
		}

		// a match session of any kind: from now on the matchmaking may save what the hub asks for.
		bool session( ) const noexcept;

		// puts the game's own marking back where the hub still has a list of ours. true when it did.
		bool put_back( const level_t& level ) const noexcept;

	private:
		// split screen in the hub, on a server of this game.
		static bool in_hub( const level_t& level ) noexcept;

		// why nothing may be written, or null.
		const char* refusal( const void* rules, const level_t& level ) const noexcept;

		void* const*          m_game_rules{ };
		sdk::IMatchFramework* m_framework{ };
		std::int32_t          m_list_offset{ };
		std::int32_t          m_count{ off };
		std::uint32_t         m_written{ };  // one bit for each count whose list was written
	};

}
