#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

namespace p2sr {
	// a loaded level's start, kept back: until it is let go nobody hears level_start and the challenge mode timer isn't
	// read, so an attempt starts only then. a savestate of the start is made or loaded meanwhile (savestate_frame).
	class StartHold {
	public:
		// from now on, until the player is in.
		void hold( ) noexcept {
			m_held  = true;
			m_lands = false;
			m_until = later;
		}

		// or until this server tick, when they can go or a while before it: the savestate waits for it.
		void hold_until( std::int32_t tick ) noexcept {
			m_lands = true;
			m_until = tick;
		}

		// the first player is in the level since this server tick, its start held or not.
		void player_came( std::int32_t tick ) noexcept {
			m_spawn_tick = tick;

			if( m_held && !m_lands )
				m_until = tick;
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

		// held until a chosen tick, not just until the player is in.
		bool lands( ) const noexcept {
			return m_held && m_lands;
		}

		// it is too early for the savestate.
		bool waits( std::int32_t tick ) const noexcept {
			return m_held && m_until > tick;
		}

		// the most ticks the next frame may run: none past the wanted one. one at a time while the player may come in with
		// any of them, and shortly before the wanted one, as a coop run starts some frames after they came in.
		std::int32_t step( std::int32_t tick ) const noexcept {
			if( !waits( tick ) )
				return 0;

			return m_until == later ? 1 : std::clamp( m_until - tick - single_ticks, 1, hurried_ticks );
		}

		// the game may run faster while a frame of that many ticks can't run past it.
		bool hurries( std::int32_t tick, std::int32_t frame_ticks ) const noexcept {
			return waits( tick ) && m_until != later && m_until - tick > frame_ticks;
		}

	private:
		// what a frame runs at Rush's speed at 60 frames a second, and the last ticks that come one at a time.
		static constexpr std::int32_t hurried_ticks{ 10 };
		static constexpr std::int32_t single_ticks{ 12 };

		// later than any tick.
		static constexpr std::int32_t later{ ( std::numeric_limits< std::int32_t >::max )( ) };

		bool         m_held{ };
		bool         m_late{ };
		bool         m_lands{ };
		std::int32_t m_until{ later };
		std::int32_t m_spawn_tick{ };
	};
}
