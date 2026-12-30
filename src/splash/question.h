#pragma once

#include "dialog.h"
#include "layer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the boot step's question about instant savestates (loading/instant_launch.h), as a part of the film. it looks and works
// like the main menu's list. the windows show its pictures and tell it what the player does.
namespace p2sr::splash {
	// the film's picture that it stands still at, until there is an answer: the lights are on, the floor hasn't broken yet,
	// and the sound is at its quietest.
	inline constexpr std::int32_t question_picture{ 50 };

	// when the film would have started, had it only played: while it stands still that gets later and later. in seconds.
	double held_start( double start, double now ) noexcept;

	// what is drawn of it, one over the other: all that never changes, and each answer as it is when it is picked.
	inline constexpr std::size_t question_answers{ 2 };
	inline constexpr std::size_t question_layers{ 1 + question_answers };

	// for a window of that size. empty when a font can't be read. fonts: their folder.
	std::vector< layer_t > draw_question( const std::string& fonts, std::int32_t width, std::int32_t height );

	enum class question_key_t : std::uint8_t {
		up,
		down,
		enter,
		escape,
	};

	// what the menu would sound like now.
	enum class question_sound_t : std::uint8_t {
		none,
		focus,
		accept,
	};

	class Question {
	public:
		void ask( ) noexcept {
			m_asked = true;
		}

		bool open( ) const noexcept {
			return m_asked && !answered( );
		}

		bool answered( ) const noexcept {
			return m_answered;
		}

		// once it is answered: the dialog's first choice is a game with instant savestates, its second one for runs.
		os::choice_t answer( ) const noexcept {
			return m_answer;
		}

		// the window's size, which the places below are in.
		void set_size( std::int32_t width, std::int32_t height ) noexcept;

		// what the player does while it is open. an answer is picked with a click, so with the button's release.
		question_sound_t point( std::int32_t x, std::int32_t y ) noexcept;
		question_sound_t press( std::int32_t x, std::int32_t y ) noexcept;
		question_sound_t release( std::int32_t x, std::int32_t y ) noexcept;
		question_sound_t key( question_key_t key ) noexcept;

		// these seconds later: it fades in and out, and so does what is picked.
		void step( float seconds ) noexcept;

		// how much of a layer there is, from 0 to 1.
		float shown( std::size_t layer ) const noexcept;

	private:
		static constexpr std::size_t no_answer{ question_answers };

		std::size_t      answer_at( std::int32_t x, std::int32_t y ) const noexcept;
		question_sound_t pick( std::size_t answer ) noexcept;

		std::int32_t m_width{ };
		std::int32_t m_height{ };

		bool         m_asked{ };
		bool         m_answered{ };
		os::choice_t m_answer{ os::choice_t::second };

		// which answer is picked, from the top, and which one the mouse's button went down on.
		std::size_t m_focus{ };
		std::size_t m_pressed{ no_answer };

		float                                 m_shown{ };
		std::array< float, question_answers > m_picked{ 1.0f, 0.0f };
	};
}
