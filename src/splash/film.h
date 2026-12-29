#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>

// the startup film's stretches and their order. it falls down a shaft, in rounds, until what the film covers is nearly
// ready. then it leaves, the soonest it can: the lights gather, everything hangs in the air until it is ready, the logo
// hits, and the film goes on through a portal into the real menu. plain code, so the tests run it.
namespace p2sr::splash {
	// how far what the film covers is.
	enum class progress_t : std::uint8_t {
		loading,
		nearly,
		ready,
	};

	enum class part_t : std::uint8_t {
		fall,
		gather,
		hit,
		swing,
	};

	// pictures, 60 a second.
	inline constexpr std::int32_t pictures_per_second{ 60 };
	inline constexpr std::int32_t gather_pictures{ 72 };
	inline constexpr std::int32_t hit_pictures{ 150 };
	inline constexpr std::int32_t swing_pictures{ 60 };
	inline constexpr std::int32_t ending_pictures{ gather_pictures + hit_pictures + swing_pictures };

	// the fall can be left at the end of each stretch. the opening is the first four; the last three are the round that
	// starts over, whose end looks as the opening's does.
	inline constexpr std::int32_t fall_pictures[]{ 120, 45, 45, 30, 100, 100, 100 };
	inline constexpr std::int32_t endings_after[]{ 0, 1, 2, 3, 4, 5, 3 };
	inline constexpr std::size_t  falls{ std::size( fall_pictures ) };
	inline constexpr std::size_t  first_waiting_fall{ 4 };
	inline constexpr std::int32_t endings{ 6 };

	// in the film's file: the fall, then each ending with its gathering, its hit and its swing. the film's own tools pack
	// exactly this.
	inline constexpr std::int32_t whole_fall{ 540 };
	inline constexpr std::int32_t film_pictures{ whole_fall + endings * ending_pictures };

	// the hit's picture that is behind the portal: from here on only the menu is there.
	inline constexpr std::int32_t through_picture{ 118 };

	// the hit's first picture with an open spot. where nothing can be see-through, the film is over here.
	inline constexpr std::int32_t first_open_picture{ 73 };

	// the logo is in the corner by then. the menu has its own there, a map has none: the film's fades out over these last
	// pictures.
	inline constexpr std::int32_t fading_pictures{ 12 };

	inline constexpr std::int32_t samples_per_second{ 48000 };
	inline constexpr std::int32_t picture_samples{ samples_per_second / pictures_per_second };

	// one picture as it plays.
	struct step_t {
		part_t       m_part{ };
		std::int32_t m_picture{ };       // within its stretch
		std::int32_t m_pictures{ };      // how many that has
		std::int32_t m_film_picture{ };  // within the film's file
		std::int32_t m_number{ };        // counted from the start
		bool         m_again{ };         // a whole round has gone by
	};

	// the pictures in the order they play. whoever prepares them asks for the next one, a little ahead of the screen.
	class Order {
	public:
		step_t next( progress_t progress );

		// whether the next picture depends on how far the loading is by then.
		bool open( progress_t progress ) const noexcept;

		// all of them were asked for.
		bool ended( ) const noexcept {
			return m_part == part_t::hit && m_picture == hit_pictures;
		}

		// how many pictures from the film's start until the player is through the portal, if it is ready now.
		std::int32_t through( ) const;

	private:
		bool         stretch_over( ) const noexcept;
		void         go_on( progress_t progress ) noexcept;
		std::int32_t pictures( ) const noexcept;
		std::int32_t first_picture( ) const noexcept;

		part_t       m_part{ part_t::fall };
		std::size_t  m_fall{ };    // which of its stretches
		std::int32_t m_ending{ };  // which one, once it leaves
		std::int32_t m_picture{ };
		std::int32_t m_number{ };
		bool         m_again{ };
	};

	// how much of the film there still is at a picture, from 1 down to 0 past the last one.
	float left_of( const step_t& step ) noexcept;

	// a piece of the film's sound, in samples.
	struct piece_t {
		std::int32_t m_start{ };
		std::int32_t m_length{ };
	};

	// the sound of the stretch that starts with first. it lies as the film's pictures do, twice: as it is when still the
	// opening rings, and as it is when a round does.
	piece_t sound_of( const step_t& first ) noexcept;

	// what rings on after the last picture: the rest of the samples in all.
	piece_t last_sound( std::int32_t samples ) noexcept;

	// which picture shows at a screen refresh: shown is the last one, due where the clock is, in pictures. it takes one
	// step at a time while the two are close, so a screen whose rate is nearly the film's never skips back and forth.
	std::int32_t picture_to_show( std::int32_t shown, double due ) noexcept;

	// where the clock is, in pictures, when that gives another one than shown.
	double next_picture_due( std::int32_t shown ) noexcept;
}
