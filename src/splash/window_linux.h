#pragma once

#include "game_windows_linux.h"
#include "painter_linux.h"
#include "player_linux.h"
#include "splash_messages_linux.h"
#include "x11_linux.h"

#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

// the film's window: right over the game's, or where that will be, and see-through where the film is. it also answers
// the game (os/splash_linux.cpp).
namespace p2sr::splash {
	class Window {
	public:
		explicit Window( const Display& display );
		~Window( );
		Window( const Window& )            = delete;
		Window& operator=( const Window& ) = delete;

		// place_file: where the game's window was, for the next start. game: the process that is or starts the game.
		bool open( const std::string& place_file, pid_t game );

		// shows the film until it is over. how it went is in the numbers below.
		void run( Player& player );

		// for the log.
		struct numbers_t {
			std::int32_t m_shown{ };    // pictures that were on screen
			std::int32_t m_skipped{ };  // and ones that never were, as the one after them was due
			std::int32_t m_left{ };     // the picture it began to leave with
			double       m_longest{ };  // the longest time between two draws, in ms
			std::int32_t m_draws{ };
			std::int32_t m_waited{ };  // draws that waited for the screen
		};

		const numbers_t& numbers( ) const noexcept {
			return m_numbers;
		}

	private:
		// -- drawing --

		void show( );
		void draw( );
		void wait_for_next( ) const;

		// -- where it is --

		place_t first_place( );
		void    look_around( );
		void    follow_game( );
		void    place( const place_t& place );
		place_t monitor_of( const place_t& place ) const;
		void    keep_above( );
		void    cut_out( const std::vector< place_t >& places );
		void    keep_place( ) const;

		// -- the player and the game --

		void         hear( );
		std::int32_t answer( const os::splash_message::message_t& message );
		void         watch( pid_t process );
		bool         game_ended( ) const;
		std::int32_t ready( );
		void         leave( );

		// libXfixes, for the shape of the window.
		struct shapes_t {
			xid_t ( *m_make )( void* display, const void* rectangles, int count );
			void ( *m_free )( void* display, xid_t region );
			void ( *m_subtract )( void* display, xid_t to, xid_t from, xid_t without );
			void ( *m_set )( void* display, xid_t window, int kind, int x, int y, xid_t region );
		};

		bool load_shapes( );
		bool make_window( const x_visual_t& visual );
		void describe_window( ) const;

		const Display& m_display;
		Painter        m_painter;
		shapes_t       m_shapes{ };
		xid_t          m_window{ };
		place_t        m_place;
		std::string    m_place_file;
		Player*        m_player{ };
		numbers_t      m_numbers;

		// the clock: when the first picture showed, and the last one that did.
		double       m_start{ };
		double       m_last_draw{ };
		std::int32_t m_number{ -1 };
		bool         m_paced{ };  // the last draw waited for the screen
		bool         m_over{ };

		// the game.
		GameWindows            m_windows;
		place_t                m_game_place;
		bool                   m_fills_monitor{ };    // a whole one, whose size may change with the game's display mode
		bool                   m_above{ };            // over every window, not only over the game's
		std::vector< place_t > m_cut;                 // what of the window is left out
		int                    m_game_process{ -1 };  // a file that can be read once the game has ended

		// the questions.
		int m_socket{ os::splash_message::socket_file };
		int m_caller{ -1 };
	};
}
