#include "window_linux.h"

#include "clock.h"
#include "library_functions_linux.h"

#include <dlfcn.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

namespace p2sr::splash {
	namespace {
		using os::find_function;
		using os::splash_message::message_t;
		using os::splash_message::question_t;

		// it fades in over whatever is there, and out where it is in the way.
		constexpr double fade_seconds = 0.25;

		// how often it looks where the game's window is.
		constexpr double look_seconds = 0.05;

		// a film nobody told that the game is ready (it hung) goes by itself.
		constexpr double give_up_seconds = 90.0;

		// the sound's last seconds over the menu; without a device to play it, it would never end.
		constexpr double ring_seconds = 5.0;

		// a draw that takes less didn't wait for the screen.
		constexpr double least_wait_seconds = 0.001;

		// CWBackPixel, CWBorderPixel, CWOverrideRedirect and CWColormap.
		constexpr unsigned long attributes_mask{ 1 << 1 | 1 << 3 | 1 << 9 | 1 << 13 };

		// XFixes' name for what of a window hears the mouse.
		constexpr int input_shape{ 2 };

		// X11's names: the events, the ones a window asks for, and the keys.
		constexpr int  key_press{ 2 };
		constexpr int  button_press{ 4 };
		constexpr int  button_release{ 5 };
		constexpr int  mouse_move{ 6 };
		constexpr long player_events{ 1 << 0 | 1 << 2 | 1 << 3 | 1 << 6 };

		constexpr unsigned int  left_button{ 1 };
		constexpr unsigned int  arrow_cursor{ 68 };
		constexpr int           focus_reverts{ 1 };  // PointerRoot: to whatever the mouse is on
		constexpr unsigned long up_key{ 0xff52 };
		constexpr unsigned long down_key{ 0xff54 };
		constexpr unsigned long return_key{ 0xff0d };
		constexpr unsigned long number_enter_key{ 0xff8d };
		constexpr unsigned long escape_key{ 0xff1b };
	}

	Window::Window( const Display& display ) : m_display( display ), m_painter( display ), m_windows( display ) {
	}

	Window::~Window( ) {
		if( m_game_process >= 0 )
			close( m_game_process );
	}

	bool Window::open( const window_options_t& options ) {
		m_options = options;
		watch( options.m_game );

		const x_visual_t* const visual = m_painter.choose_visual( );
		return visual && make_window( *visual ) && take_mouse( false ) && m_painter.open( m_window );
	}

	// no window manager handles it: no frame, no keyboard, no task bar.
	bool Window::make_window( const x_visual_t& visual ) {
		const x11_t& x11     = m_display.x11( );
		void* const  display = m_display.handle( );
		m_place              = first_place( );

		// see-through until the first picture is there.
		x_attributes_t attributes{ };
		attributes.m_override_redirect = 1;
		attributes.m_colormap          = x11.m_create_colormap( display, m_display.root( ), visual.m_visual, 0 );

		m_window = x11.m_create_window( display, m_display.root( ), m_place.m_x, m_place.m_y,
		                                static_cast< unsigned int >( m_place.m_width ),
		                                static_cast< unsigned int >( m_place.m_height ), 0, visual.m_depth,
		                                os::input_output, visual.m_visual, attributes_mask, &attributes );
		if( !m_window )
			return false;

		describe_window( );
		return true;
	}

	// it goes through the window to what is below, but while there is a question.
	bool Window::take_mouse( bool taken ) const {
		int ( *start )( void* display, int* first_event, int* first_error );
		int ( *version )( void* display, int* major, int* minor );
		xid_t ( *make_region )( void* display, const void* rectangles, int count );
		void ( *free_region )( void* display, xid_t region );
		void ( *set_shape )( void* display, xid_t window, int kind, int x, int y, xid_t region );

		void* const library = dlopen( "libXfixes.so.3", RTLD_NOW );
		if( !find_function( library, "XFixesQueryExtension", start ) ||
		    !find_function( library, "XFixesQueryVersion", version ) ||
		    !find_function( library, "XFixesCreateRegion", make_region ) ||
		    !find_function( library, "XFixesDestroyRegion", free_region ) ||
		    !find_function( library, "XFixesSetWindowShapeRegion", set_shape ) )
			return false;

		// the server takes nothing of it before it was asked for its version.
		void* const display = m_display.handle( );
		int         unused{ };
		int         also_unused{ };
		if( !start( display, &unused, &also_unused ) || !version( display, &unused, &also_unused ) )
			return false;

		// without a region it is the whole window.
		const xid_t nothing = make_region( display, nullptr, 0 );
		set_shape( display, m_window, input_shape, 0, 0, taken ? 0 : nothing );
		free_region( display, nothing );

		return true;
	}

	void Window::describe_window( ) const {
		constexpr xid_t         number_type = 6;  // XA_CARDINAL
		constexpr unsigned long always      = 2;

		const x11_t& x11     = m_display.x11( );
		void* const  display = m_display.handle( );
		x11.m_store_name( display, m_window, "P2SR Client" );

		// some Wayland desktops (sway, labwc) give such a window the keyboard, unless it says that it is one of a popup's
		// kinds.
		const xid_t utility = m_display.atom( "_NET_WM_WINDOW_TYPE_UTILITY" );
		x11.m_change_property( display, m_window, m_display.atom( "_NET_WM_WINDOW_TYPE" ), os::atom_type, 32, 0,
		                       reinterpret_cast< const unsigned char* >( &utility ), 1 );

		// a window over the whole screen can be shown without the compositor, but then nothing is seen through it.
		x11.m_change_property( display, m_window, m_display.atom( "_NET_WM_BYPASS_COMPOSITOR" ), number_type, 32, 0,
		                       reinterpret_cast< const unsigned char* >( &always ), 1 );
	}

	// -- the film --

	void Window::run( Player& player ) {
		m_player = &player;
		show( );
		player.sound( ).start( );

		double looked = 0.0;

		while( !m_over ) {
			hear( );
			hear_player( );
			if( m_over )
				break;

			draw( );

			// a fullscreen game puts itself on top more than once as it starts. nothing happens when the film is there.
			if( m_above && m_mapped )
				m_windows.put_on_top( m_window );

			const double now = steady_seconds( );
			if( now - looked >= look_seconds ) {
				looked = now;
				look_around( );
			}

			wait_for_next( );
		}

		leave( );

		// the sound rings on over the menu.
		const double silent = steady_seconds( ) + ring_seconds;
		while( !game_ended( ) && player.sound( ).playing( ) && steady_seconds( ) < silent )
			std::this_thread::sleep_for( std::chrono::duration< double >( look_seconds ) );
	}

	// the first picture is ready by now. who asks from here on gets an answer.
	void Window::show( ) {
		show_window( true );
		m_display.x11( ).m_sync( m_display.handle( ), 0 );

		constexpr int callers = 8;
		listen( m_socket, callers );

		m_start     = steady_seconds( );
		m_last_draw = m_start;
	}

	void Window::draw( ) {
		const double now = steady_seconds( );
		hold( now );

		const double due    = ( now - m_start ) * pictures_per_second;
		const auto   number = picture_to_show( m_number, due );

		const picture_t* const picture = m_player->take( number );
		if( !picture ) {
			m_over = true;
			return;
		}

		const double since  = now - m_last_draw;
		m_numbers.m_longest = std::max( m_numbers.m_longest, since * 1000.0 );
		m_seen              = fade( since );
		m_last_draw         = now;
		m_question.step( static_cast< float >( since ) );

		if( picture->m_step.m_number >= end_picture( ) ) {
			m_over = true;
			return;
		}

		// a faster screen gets the same picture again.
		const step_t& step = picture->m_step;
		if( step.m_number != m_number ) {
			m_numbers.m_skipped += step.m_number - m_number - 1;
			++m_numbers.m_shown;
			m_number = step.m_number;
			m_painter.load( *picture->m_frame );

			if( step.m_part == part_t::fall )
				m_numbers.m_left = m_number + 1;
		}

		show_window( m_wanted || m_seen > 0.0 );
		if( !m_mapped )
			return;

		draw_text( );
		take_text( );
		draw_question_parts( );
		take_question( );

		look_t look{ };
		look.m_shown     = static_cast< float >( m_seen ) * left_of( step );
		look.m_with_hole = step.m_part == part_t::hit;

		const auto seen                = static_cast< float >( m_seen );
		look.m_layers[ caption_layer ] = seen * caption_shown( step, m_caption_time );
		for( std::size_t layer = 0; layer < question_layers; ++layer )
			look.m_layers[ first_question_layer + layer ] = seen * m_question.shown( layer );

		const double before = steady_seconds( );
		m_painter.draw( m_place.m_width, m_place.m_height, look );

		++m_numbers.m_draws;
		m_numbers.m_waited += steady_seconds( ) - before >= least_wait_seconds ? 1 : 0;
	}

	// the game's side has something to say, or takes it back.
	void Window::say( const std::string& text ) {
		if( text.empty( ) ) {
			m_caption_time.m_until = std::min( m_caption_time.m_until, m_number );
			return;
		}

		if( text == m_options.m_caption )
			return;

		// drawn with the next picture.
		m_options.m_caption = text;
		m_caption_time      = { m_number };
		m_caption_place     = { };
	}

	// for the window's size, on a thread of its own: it takes a few pictures' time, and doesn't show before that anyway.
	void Window::draw_text( ) {
		if( m_options.m_caption.empty( ) || m_caption_place == m_place || m_caption_picture.valid( ) )
			return;

		m_caption_place   = m_place;
		m_caption_picture = std::async( std::launch::async, &draw_caption, m_options.m_fonts, m_options.m_caption,
		                                m_place.m_width, m_place.m_height );
	}

	// once it is drawn. without its font the film plays without it.
	void Window::take_text( ) {
		if( !m_caption_picture.valid( ) ||
		    m_caption_picture.wait_for( std::chrono::seconds{ 0 } ) != std::future_status::ready )
			return;

		const layer_t picture = m_caption_picture.get( );
		if( picture.m_image.m_pixels.empty( ) )
			return;

		m_painter.load_layer( caption_layer, picture );
		m_numbers.m_captioned = true;
	}

	// how much of the film is there, these seconds later. half of it can't be shown without a compositor.
	double Window::fade( double seconds ) const {
		const double step = m_composited ? seconds / fade_seconds : 1.0;
		return std::clamp( m_seen + ( m_wanted ? step : -step ), 0.0, 1.0 );
	}

	// the picture it is over at, if it ends before its last one: without a compositor its hole would be black.
	std::int32_t Window::end_picture( ) {
		if( m_composited )
			return ( std::numeric_limits< std::int32_t >::max )( );

		return m_player->through( ) - through_picture + first_open_picture;
	}

	// until another picture is due, or somebody asks something. where the screen paces the draws, that one is due already.
	void Window::wait_for_next( ) const {
		// while the film stands still, the question may move.
		const double picture = m_start + next_picture_due( m_number ) / pictures_per_second;
		const double due     = m_question.open( ) ? m_last_draw + 0.5 / pictures_per_second : picture;
		const int    wait_ms = static_cast< int >( std::ceil( ( due - steady_seconds( ) ) * 1000.0 ) );

		pollfd waiting[]{ { m_socket, POLLIN, 0 }, { m_caller, POLLIN, 0 } };
		poll( waiting, 2, std::max( 0, wait_ms ) );
	}

	// -- the question --

	// on a thread of its own.
	void Window::draw_question_parts( ) {
		if( !m_options.m_asks || m_question.answered( ) || m_question_place == m_place || m_question_pictures.valid( ) )
			return;

		m_question_place = m_place;
		m_question.set_size( m_place.m_width, m_place.m_height );
		m_question_pictures = std::async( std::launch::async, &draw_question, m_options.m_fonts, m_place.m_width,
		                                  m_place.m_height );
	}

	void Window::take_question( ) {
		if( !m_question_pictures.valid( ) ||
		    m_question_pictures.wait_for( std::chrono::seconds{ 0 } ) != std::future_status::ready )
			return;

		const std::vector< layer_t > pictures = m_question_pictures.get( );
		for( std::size_t index = 0; index < pictures.size( ); ++index )
			m_painter.load_layer( first_question_layer + index, pictures[ index ] );

		// nobody can answer what doesn't show. without the film the boot step asks in a dialog.
		if( pictures.empty( ) )
			m_over = true;
	}

	// the film's clock stands still at the question's picture until there is an answer.
	void Window::hold( double now ) {
		const double start = held_start( m_start, now );
		if( !m_options.m_asks || m_question.answered( ) || start == m_start )
			return;

		if( !m_question.open( ) )
			ask_player( );

		m_numbers.m_asked += start - m_start;
		m_start = start;
	}

	// it has the mouse and the keyboard until it is answered. no window manager handles the film, so it takes them itself.
	void Window::ask_player( ) {
		const x11_t& x11     = m_display.x11( );
		void* const  display = m_display.handle( );

		m_question.ask( );
		m_player->sound( ).pause( );
		alarm( 0 );

		// whatever the player went to meanwhile: only a window that shows takes the keyboard.
		m_above  = true;
		m_wanted = true;
		show_window( true );

		take_mouse( true );
		x11.m_select_input( display, m_window, player_events );
		x11.m_define_cursor( display, m_window, x11.m_font_cursor( display, arrow_cursor ) );
		x11.m_set_focus( display, m_window, focus_reverts, 0 );
	}

	void Window::go_on( ) {
		const x11_t& x11     = m_display.x11( );
		void* const  display = m_display.handle( );

		take_mouse( false );
		x11.m_select_input( display, m_window, 0 );
		x11.m_set_focus( display, focus_reverts, focus_reverts, 0 );

		alarm( longest_life_seconds );
		m_player->sound( ).start( );
	}

	// what the server told since the last picture.
	void Window::hear_player( ) {
		const x11_t& x11 = m_display.x11( );

		while( x11.m_pending( m_display.handle( ) ) > 0 ) {
			x_event_t event{ };
			x11.m_next_event( m_display.handle( ), &event );
			if( !m_question.open( ) )
				continue;

			m_player->sound( ).play( act( event ) );
			if( m_question.answered( ) )
				go_on( );
		}
	}

	question_sound_t Window::act( x_event_t& event ) {
		const auto& input = event.m_input;

		switch( event.m_type ) {
		case mouse_move:
			return m_question.point( input.m_x, input.m_y );
		case button_press:
			return input.m_button == left_button ? m_question.press( input.m_x, input.m_y ) : question_sound_t::none;
		case button_release:
			return input.m_button == left_button ? m_question.release( input.m_x, input.m_y ) : question_sound_t::none;
		case key_press:
			break;
		default:
			return question_sound_t::none;
		}

		switch( m_display.x11( ).m_key( &event, 0 ) ) {
		case up_key:
			return m_question.key( question_key_t::up );
		case down_key:
			return m_question.key( question_key_t::down );
		case return_key:
		case number_enter_key:
			return m_question.key( question_key_t::enter );
		case escape_key:
			return m_question.key( question_key_t::escape );
		default:
			return question_sound_t::none;
		}
	}

	void Window::leave( ) {
		m_display.x11( ).m_unmap( m_display.handle( ), m_window );
		m_display.x11( ).m_sync( m_display.handle( ), 1 );

		// its name is free from here on: there is no film any more.
		close( m_socket );
		if( m_caller >= 0 )
			close( m_caller );

		keep_place( );
	}

	// -- where it is --

	// over the game's window when that is there (a restart), where the last game's was, or over the first monitor.
	place_t Window::first_place( ) {
		m_windows.look( );
		const place_t game = m_windows.place( );
		if( !game.empty( ) )
			return game;

		const std::vector< place_t > monitors = m_display.monitors( );

		place_t     last{ };
		FILE* const file = std::fopen( m_options.m_place_file.c_str( ), "re" );
		if( file ) {
			int       fills{ };
			const int read = std::fscanf( file, "%d %d %d %d %d", &last.m_x, &last.m_y, &last.m_width, &last.m_height, &fills );
			std::fclose( file );

			const bool seen = std::any_of( monitors.begin( ), monitors.end( ),
			                               [ &last ]( const place_t& monitor ) { return monitor.meets( last ); } );

			// a fullscreen game's display mode may be another one than the desktop's.
			m_fills_monitor = fills != 0;
			if( read == 5 && seen && !last.empty( ) )
				return m_fills_monitor ? monitor_of( last ) : last;
		}

		return monitors[ 0 ];
	}

	void Window::keep_place( ) const {
		if( m_game_place.empty( ) )
			return;

		FILE* const file = std::fopen( m_options.m_place_file.c_str( ), "we" );
		if( !file )
			return;

		std::fprintf( file, "%d %d %d %d %d\n", m_game_place.m_x, m_game_place.m_y, m_game_place.m_width,
		              m_game_place.m_height, m_fills_monitor ? 1 : 0 );
		std::fclose( file );
	}

	void Window::look_around( ) {
		m_windows.look( );

		// the game asks or tells the player something: the film would hide it.
		if( m_windows.asking( ) || game_ended( ) || steady_seconds( ) - m_start > give_up_seconds ) {
			m_over = true;
			return;
		}

		m_composited = m_display.composited( );
		follow_game( );
		keep_above( );
	}

	void Window::follow_game( ) {
		const place_t game = m_windows.place( );
		if( game.empty( ) ) {
			// a fullscreen game took its display mode, or gave the desktop's back.
			if( m_fills_monitor )
				place( monitor_of( m_place ) );

			return;
		}

		// a window that is being made moves once or twice before it stands.
		const bool still = game == m_game_place;
		m_game_place     = game;
		if( !still )
			return;

		m_fills_monitor = game == monitor_of( game );
		place( game );
	}

	void Window::place( const place_t& place ) {
		if( place == m_place )
			return;

		m_place = place;
		m_display.x11( ).m_move_resize( m_display.handle( ), m_window, place.m_x, place.m_y,
		                                static_cast< unsigned int >( place.m_width ),
		                                static_cast< unsigned int >( place.m_height ) );
	}

	// the whole monitor that a place on the screen belongs to.
	place_t Window::monitor_of( const place_t& place ) const {
		const std::vector< place_t > monitors = m_display.monitors( );
		const auto                   found    = std::find_if( monitors.begin( ), monitors.end( ),
		                                                      [ &place ]( const place_t& monitor ) { return monitor.meets( place ); } );

		return found == monitors.end( ) ? monitors[ 0 ] : *found;
	}

	// over every window while the game is in front. the player may go to another program meanwhile: then it is right
	// above the game's window, below the others, and goes away where it hides one of them. a question stays: it is on no task
	// bar, so nobody would find it again.
	void Window::keep_above( ) {
		m_above = m_windows.in_front( ) || m_question.open( );
		if( !m_above )
			m_windows.put_above_game( m_window );

		m_wanted = m_above || !m_windows.in_the_way( m_place );
	}

	// some desktops give even a window that can't be seen the mouse.
	void Window::show_window( bool shown ) {
		if( shown == m_mapped )
			return;

		m_mapped = shown;
		if( shown )
			m_display.x11( ).m_map_raised( m_display.handle( ), m_window );
		else
			m_display.x11( ).m_unmap( m_display.handle( ), m_window );
	}

	// -- the player and the game --

	// answers whoever asked since the last picture. a question can come right after its connection: then it is read with
	// the next picture.
	void Window::hear( ) {
		for( ;; ) {
			if( m_caller < 0 )
				m_caller = accept4( m_socket, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC );

			if( m_caller < 0 )
				return;

			message_t     message{ };
			const ssize_t length = recv( m_caller, &message, sizeof( message ), 0 );
			if( length < 0 && errno == EAGAIN )
				return;

			// one that has stopped waiting is heard, too.
			if( length == static_cast< ssize_t >( sizeof( message ) ) ) {
				const std::int32_t said = answer( message );
				send( m_caller, &said, sizeof( said ), MSG_NOSIGNAL );
			}

			close( m_caller );
			m_caller = -1;
		}
	}

	std::int32_t Window::answer( const message_t& message ) {
		switch( message.m_question ) {
		case question_t::game:
			watch( static_cast< pid_t >( message.m_process ) );
			return 1;
		case question_t::covers:
			return steady_seconds( ) - m_start >= fade_seconds ? 1 : 0;
		case question_t::nearly:
			m_player->set_progress( progress_t::nearly );
			return 1;
		case question_t::ready:
			return ready( );
		case question_t::close:
			m_over = true;
			return 1;
		case question_t::choice:
			return m_question.answered( ) ? static_cast< std::int32_t >( m_question.answer( ) ) + 1 : 0;
		case question_t::text:
			say( { message.m_text, strnlen( message.m_text, sizeof( message.m_text ) ) } );
			return 1;
		}

		return 0;
	}

	void Window::watch( pid_t process ) {
		if( m_game_process >= 0 )
			close( m_game_process );

		m_game_process = static_cast< int >( syscall( SYS_pidfd_open, process, 0 ) );
		m_windows.watch( process );
	}

	bool Window::game_ended( ) const {
		pollfd ended{ m_game_process, POLLIN, 0 };
		return m_game_process < 0 || poll( &ended, 1, 0 ) == 1;
	}

	// what the film covers is ready. the milliseconds until it can be seen.
	std::int32_t Window::ready( ) {
		m_player->set_progress( progress_t::ready );

		const std::int32_t number  = std::min( m_player->through( ), end_picture( ) );
		const double       through = m_start + static_cast< double >( number ) / pictures_per_second;
		return std::max( 1, static_cast< std::int32_t >( ( through - steady_seconds( ) ) * 1000.0 ) );
	}
}
