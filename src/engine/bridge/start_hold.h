#pragma once

#include <cstdint>
#include <limits>
#include <utility>

namespace p2sr {
	// a loaded level's start, kept back: until it is let go nobody hears level_start and the challenge mode timer isn't
	// read, so an attempt starts only then. a savestate of the start is made or loaded meanwhile (savestate_frame).
	class StartHold {
	public:
		// from now on; hold_until says until when once that is known.
		void hold( ) noexcept {
			m_held  = true;
			m_until = later;
		}

		// the server tick the savestate waits for.
		void hold_until( std::int32_t tick ) noexcept {
			m_until = tick;
		}

		// the first player is in the level since this server tick, its start held or not.
		void player_came( std::int32_t tick ) noexcept {
			m_spawn_tick = tick;
		}

		std::int32_t spawn_tick( ) const noexcept {
			return m_spawn_tick;
		}

		void let_go( ) noexcept {
			m_late = m_held;
			m_held = false;
		}

		// the start that comes now was held, so the server ran on meanwhile; true once.
		bool take_late( ) noexcept {
			return std::exchange( m_late, false );
		}

		bool held( ) const noexcept {
			return m_held;
		}

		// it is too early for the savestate.
		bool waits( std::int32_t tick ) const noexcept {
			return m_held && m_until > tick;
		}

		// the game may run faster, until shortly before.
		bool hurries( std::int32_t tick ) const noexcept {
			return waits( tick ) && m_until != later && m_until - tick > unhurried_ticks;
		}

	private:
		// later than any tick.
		static constexpr std::int32_t later{ ( std::numeric_limits< std::int32_t >::max )( ) };

		// a hurried frame runs up to 10 ticks (docs/re/savestates.md).
		static constexpr std::int32_t unhurried_ticks{ 12 };

		bool         m_held{ };
		bool         m_late{ };
		std::int32_t m_until{ later };
		std::int32_t m_spawn_tick{ };
	};
}
