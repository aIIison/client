#pragma once

#include "caption.h"
#include "game_windows_linux.h"
#include "painter_linux.h"
#include "player_linux.h"
#include "splash_messages_linux.h"
#include "x11_linux.h"

#include <sys/types.h>

#include <cstdint>
#include <future>
#include <string>

// the film's window: right over the game's, or where that will be, and see-through where the film is. it also answers
// the game (os/splash_linux.cpp).
namespace p2sr::splash {
	struct window_options_t {
		std::string m_place_file;  // where the game's window was, for the next start
		pid_t       m_game{ };     // the process that is or starts the game
		std::string m_caption;     // a line of text low on the film, or empty
		std::string m_font_file;   // for that
	};

	class Window {
	public:
		explicit Window( const Display& display );
		~Window( );
		Window( const Window& )            = delete;
		Window& operator=( const Window& ) = delete;

		bool open( const window_options_t& options );

		// shows the film until it is over. how it went is in the numbers below.
		void run( Player& player );

		// for the log.
		struct numbers_t {
			std::int32_t m_shown{ };    // pictures that were on screen
			std::int32_t m_skipped{ };  // and ones that never were, as the one after them was due
			std::int32_t m_left{ };     // the picture it began to leave with
			double       m_longest{ };  // the longest time between two draws, in ms
			std::int32_t m_draws{ };
			std::int32_t m_waited{ };     // draws that waited for the screen
			bool         m_captioned{ };  // there was a text over it
		};

		const numbers_t& numbers( ) const noexcept {
			return m_numbers;
		}

	private:
		// -- drawing --

		void         show( );
		void         draw( );
		void         say( const std::string& text );
		void         draw_text( );
		void         take_text( );
		double       fade( double seconds ) const;
		std::int32_t end_picture( );
		void         wait_for_next( ) const;

		// -- where it is --

		place_t first_place( );
		void    look_around( );
		void    follow_game( );
		void    place( const place_t& place );
		place_t monitor_of( const place_t& place ) const;
		void    keep_above( );
		void    show_window( bool shown );
		void    keep_place( ) const;

		// -- the player and the game --

		void         hear( );
		std::int32_t answer( const os::splash_message::message_t& message );
		void         watch( pid_t process );
		bool         game_ended( ) const;
		std::int32_t ready( );
		void         leave( );

		bool make_window( const x_visual_t& visual );
		bool leave_mouse_alone( ) const;
		void describe_window( ) const;

		const Display&   m_display;
		Painter          m_painter;
		xid_t            m_window{ };
		place_t          m_place;
		window_options_t m_options;
		Player*          m_player{ };
		numbers_t        m_numbers;

		// the clock: when the first picture showed, and the last one that did.
		double       m_start{ };
		double       m_last_draw{ };
		std::int32_t m_number{ -1 };
		bool         m_over{ };

		// the text, as it is drawn for a window of that height.
		std::future< image_t > m_caption_picture;
		int                    m_caption_window{ };
		caption_time_t         m_caption_time;

		// it fades out where it is in the way, and is off the screen while it is gone.
		bool   m_wanted{ true };
		bool   m_mapped{ };
		double m_seen{ };             // from 0 to 1
		bool   m_composited{ true };  // a fullscreen game can end that: from then on nothing is see-through

		// the game.
		GameWindows m_windows;
		place_t     m_game_place;
		bool        m_fills_monitor{ };    // a whole one, whose size may change with the game's display mode
		bool        m_above{ };            // over every window, not only over the game's
		int         m_game_process{ -1 };  // a file that can be read once the game has ended

		// the questions.
		int m_socket{ os::splash_message::socket_file };
		int m_caller{ -1 };
	};
}
