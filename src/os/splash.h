#pragma once

#include "dialog.h"

#include <cstdint>
#include <string>

// the startup film (src/splash/): a program of its own that shows it over the game, or where the game will be, so that
// a loading game never holds it up. it plays when the game starts, and from one game to the next when a restart switches
// instant savestates. where it can't play (on Linux without a compositor, for example), all goes on without it.
namespace p2sr::os {
	// whether the film's program and its files are next to the client's.
	bool splash_installed( const std::string& client_folder );

	// the film asks about instant savestates (loading/instant_launch.h), and stands still until the player answers.
	struct splash_question_t {
		std::string  m_game_folder;     // the menu's sounds are in it
		std::int32_t m_menu_volume{ };  // theirs, in percent
	};

	// starts the film for this process's game. volume is in percent, caption a line of text low on the film, without
	// quotation marks, or empty; question may be null. false when it isn't installed or can't start.
	bool start_splash( const std::string& client_folder, const std::string& user_data, std::int32_t volume,
	                   const std::string& caption, const splash_question_t* question = nullptr );

	// waits for the answer to its question. unavailable when the film ended without one.
	choice_t wait_for_splash_answer( );

	// whether a film plays for this game. one that isn't on screen yet does.
	bool splash_plays( );

	// whether it covers the game, faded in.
	bool splash_covers( );

	// the film goes on over another process's game: the one that a restart started.
	void hand_over_splash( std::uint32_t process );

	// a line of text low on the film, over what it said before; an empty one takes it away. false when the film doesn't
	// know it yet, as one that isn't on screen.
	bool say_on_splash( const std::string& text );

	// what the film covers is nearly ready, by a second or two: the film may begin to leave. false when it doesn't know
	// it yet, as a film that isn't on screen.
	bool prepare_splash_end( );

	// what the film covers is ready. the seconds until it can be seen, 0 without a film.
	float end_splash( );

	// closes the film at once.
	void close_splash( );
}
