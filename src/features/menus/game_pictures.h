#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// the pictures behind the menus: stills the game itself shows in its menu and while it loads. they ship as files of the
// theme, enlarged for today's screens and colour graded (scripts/menu_pictures.py).
namespace p2sr {
	// the file of the one that shows now, on every screen that isn't about one map (ChamberBackdrop). empty before the
	// first.
	const char* game_picture( ) noexcept;

	enum class picture_kind_t : std::uint8_t {
		any,
		single_player,
		coop
	};

	class GamePictures {
	public:
		static constexpr std::size_t count{ 11 };

		// they come in an order shuffled from seed.
		void start( std::uint32_t seed );

		// the next one shows from now on, once its file is read. false until then: ask again. a screen keeps the picture it
		// has. it is never the one that shows already, which another screen's order may have come to.
		bool next( );

		// a screen about one of the two games shows only that one's, from the next one on.
		void show_only( picture_kind_t kind ) noexcept {
			m_wanted = kind;
		}

		// whether the one that shows is of that kind.
		bool fits( ) const noexcept {
			return m_wanted == picture_kind_t::any || m_wanted == m_shown;
		}

	private:
		// not one of the wanted game, or the one that shows.
		bool skips( std::size_t place ) const noexcept;

		// the pictures by their place in the list, and which comes next.
		std::array< std::size_t, count > m_order{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
		std::size_t                      m_next{ };

		// what a screen asked for, and what shows.
		picture_kind_t m_wanted{ picture_kind_t::any };
		picture_kind_t m_shown{ picture_kind_t::any };
	};
}
