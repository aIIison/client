#pragma once

#include <sys/socket.h>
#include <sys/un.h>

#include <cstdint>
#include <cstdio>

// how the game's side (splash_linux.cpp) talks to the startup film's program (src/splash/): over a local socket, one
// question per connection. its name is taken for as long as the film plays, and answers from the film's first picture on.
// an update may start a newer game under the film of the version before, so neither a question nor the message may change.
namespace p2sr::os::splash_message {
	enum class question_t : std::int32_t {
		game,    // m_process has the game now: the film follows its window, and ends when it ends
		covers,  // answers 1 once the film covers everything below it
		nearly,  // what the film covers is nearly ready: the film may begin to leave
		ready,   // it is ready. answers the milliseconds until it can be seen, at least 1
		close,   // ends the film at once: something below it needs the player
		text,    // m_text is a line of text low on the film; an empty one takes it away
		choice,  // answers which choice the player took of the question it asks, counted from 1; 0 before that
	};

	// the answer is one std::int32_t.
	struct message_t {
		question_t   m_question{ };
		std::int32_t m_process{ };
		char         m_text[ 200 ]{ };  // UTF-8, ended by a zero
	};

	// what the film's program starts with: its socket, which has its name already, and a pipe for one byte once it knows
	// that it can play.
	inline constexpr int socket_file{ 3 };
	inline constexpr int report_file{ 4 };

	// film: the process that started it. the zero byte in front makes the name abstract: it is no file, so none stays
	// behind, and Steam's container has it too.
	inline sockaddr_un address_of( const char* film ) noexcept {
		sockaddr_un address{ };
		address.sun_family = AF_UNIX;
		std::snprintf( address.sun_path + 1, sizeof( address.sun_path ) - 1, "p2sr-splash-%s", film );

		return address;
	}
}
