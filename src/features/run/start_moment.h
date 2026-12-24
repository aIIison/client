#pragma once

#include "events.h"
#include "game_state.h"

#include <cstdint>

// when the player can go in a level (docs/re/savestates.md, "When the player can go"): their spawn, unless an
// elevator, a lift or a view holds them; in coop the drop. nothing says so before it happens, so a level's start is
// watched once.
namespace p2sr::instant_restart {
	// an entity input that lets a held player go.
	bool lets_go( const entity_input_event_t& event ) noexcept;

	class StartMoment {
	public:
		// another map: its moment isn't known yet.
		void forget( ) noexcept;

		// the level starts: from here every frame, entity input and drop of it, until the moment is known. drops: a
		// coop level, where only the drop counts.
		void watch( bool drops ) noexcept;
		void stop( ) noexcept;

		void frame( const player_state_t& player, std::int32_t spawn_tick ) noexcept;
		void input( const entity_input_event_t& event ) noexcept;

		// a coop level's run started at this server tick. its timer starts twice: the last one counts.
		void run_started( std::int32_t tick ) noexcept;

		// a robot is let out of its tube at this server tick.
		void drop( std::int32_t tick ) noexcept;

		bool watching( ) const noexcept {
			return m_watching;
		}

		bool known( ) const noexcept {
			return m_ticks != unknown;
		}

		// from the spawn to the moment.
		std::int32_t ticks( ) const noexcept {
			return m_ticks;
		}

		// from the spawn to a coop run's start, which comes before the drop; the drop out of challenge mode.
		std::int32_t run_ticks( ) const noexcept {
			return m_run_ticks;
		}

	private:
		static constexpr std::int32_t unknown{ -1 };

		void found( std::int32_t ticks ) noexcept;

		std::int32_t m_ticks{ unknown };
		std::int32_t m_run_ticks{ unknown };
		bool         m_watching{ };
		bool         m_drops{ };

		// where and when the watched level's player came in.
		bool         m_spawned{ };
		std::int32_t m_spawn_tick{ };
		std::int32_t m_run_tick{ unknown };  // the last start of its timer
		vector_t     m_spawn{ };
		vector_t     m_last{ };  // where they were a frame ago
	};

	// how long after the spawn the player lands: lead ticks before the moment, or at once when it comes earlier.
	std::int32_t landing_ticks( std::int32_t moment, std::int32_t lead ) noexcept;
}
