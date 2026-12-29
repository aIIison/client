#include "test_pointer.h"

#include "text.h"

#include <algorithm>

namespace p2sr {
	namespace {
		// seconds a click holds the button, so the pressed look shows.
		constexpr double click_hold{ 0.1 };

		bool number( const std::string& word, float& value ) {
			double parsed{ };
			if( !parse_decimal( word, parsed ) )
				return false;

			value = static_cast< float >( parsed );
			return true;
		}

		// a button word: left (or none), right or middle; -1 for another.
		std::int32_t button_named( const std::vector< std::string >& words, std::size_t at ) {
			// nothing may follow it.
			if( words.size( ) > at + 1 )
				return -1;

			const std::string word = at < words.size( ) ? words[ at ] : "left";
			if( word == "left" )
				return 0;

			if( word == "right" )
				return 1;

			return word == "middle" ? 2 : -1;
		}

		// how long the step at these words takes, if they say; no words left is 0.
		bool parse_seconds( const std::vector< std::string >& words, std::size_t at, double& seconds ) {
			if( words.size( ) == at )
				return true;

			float milliseconds{ };
			if( words.size( ) != at + 1 || !number( words[ at ], milliseconds ) || !( milliseconds >= 0.0f ) )
				return false;

			seconds = milliseconds / 1000.0;

			return true;
		}

		// glide <x> <y> [ms], or glide @<screen> <action>[#n] [ms].
		bool parse_glide( const std::vector< std::string >& words, test_pointer_step_t& step ) {
			step.m_kind = test_pointer_step_t::kind_t::glide;

			if( words.size( ) < 3 || !parse_seconds( words, 3, step.m_seconds ) )
				return false;

			// to a place on the screen?
			const bool element = words[ 1 ].size( ) > 1 && words[ 1 ][ 0 ] == '@';
			if( !element )
				return number( words[ 1 ], step.m_x ) && number( words[ 2 ], step.m_y );

			// to an element of a screen.
			step.m_screen = words[ 1 ].substr( 1 );
			step.m_text   = words[ 2 ];

			// #n picks one of several with the same action, counted from 1.
			const std::size_t sharp = step.m_text.rfind( '#' );
			if( sharp != std::string::npos ) {
				const int nth = std::atoi( step.m_text.c_str( ) + sharp + 1 );
				step.m_nth    = nth > 0 ? static_cast< std::size_t >( nth - 1 ) : 0;
				step.m_text.erase( sharp );
			}

			return true;
		}

		// key <name> [shift|ctrl|alt].
		bool parse_key( const std::vector< std::string >& words, test_pointer_step_t& step ) {
			step.m_kind = test_pointer_step_t::kind_t::key;
			step.m_key  = words.size( ) > 1 ? key_named( words[ 1 ] ) : os::key_t::unknown;
			if( step.m_key == os::key_t::unknown )
				return false;

			for( std::size_t at = 2; at < words.size( ); ++at ) {
				if( !add_modifier( words[ at ], step.m_modifiers ) )
					return false;
			}

			return true;
		}

		// type <text>: the words with a space between them.
		bool parse_type( const std::vector< std::string >& words, test_pointer_step_t& step ) {
			step.m_kind = test_pointer_step_t::kind_t::type;

			for( std::size_t at = 1; at < words.size( ); ++at )
				step.m_text += ( at > 1 ? " " : "" ) + words[ at ];

			return !step.m_text.empty( );
		}

		// a click, once its press is added: hold the button a moment, then let go.
		void add_release( test_pointer_step_t press, std::vector< test_pointer_step_t >& steps ) {
			test_pointer_step_t hold{ };
			hold.m_kind    = test_pointer_step_t::kind_t::wait;
			hold.m_seconds = click_hold;
			steps.push_back( hold );

			press.m_kind = test_pointer_step_t::kind_t::release;
			steps.push_back( press );
		}

		// how long a step takes; the others are over at once.
		double step_length( const test_pointer_step_t& step ) noexcept {
			switch( step.m_kind ) {
			case test_pointer_step_t::kind_t::glide:
			case test_pointer_step_t::kind_t::wait:
				return step.m_seconds;
			case test_pointer_step_t::kind_t::type:
				return static_cast< double >( step.m_text.size( ) ) * TestPointer::type_step;
			default:
				return 0.0;
			}
		}
	}

	bool add_modifier( const std::string& word, std::uint32_t& modifiers ) noexcept {
		if( word == "shift" )
			modifiers |= os::modifier_shift;
		else if( word == "ctrl" )
			modifiers |= os::modifier_control;
		else if( word == "alt" )
			modifiers |= os::modifier_alt;
		else
			return false;

		return true;
	}

	float ease_in_out( float t ) noexcept {
		t = std::clamp( t, 0.0f, 1.0f );

		// the first half speeds up.
		if( t < 0.5f )
			return 4.0f * t * t * t;

		// the second half is the first one turned round.
		const float left = -2.0f * t + 2.0f;

		return 1.0f - left * left * left * 0.5f;
	}

	os::key_t key_named( const std::string& name ) noexcept {
		using os::key_t;

		// letters and digits.
		if( name.size( ) == 1 && name[ 0 ] >= 'a' && name[ 0 ] <= 'z' )
			return static_cast< key_t >( static_cast< int >( key_t::a ) + ( name[ 0 ] - 'a' ) );

		if( name.size( ) == 1 && decimal_digit( name[ 0 ] ) )
			return static_cast< key_t >( static_cast< int >( key_t::digit_0 ) + ( name[ 0 ] - '0' ) );

		// f1 to f12.
		if( name.size( ) >= 2 && name.size( ) <= 3 && name[ 0 ] == 'f' ) {
			const int number = std::atoi( name.c_str( ) + 1 );
			if( number >= 1 && number <= 12 )
				return static_cast< key_t >( static_cast< int >( key_t::f1 ) + number - 1 );
		}

		// the keys with a name of their own.
		struct named_t {
			const char* m_name;
			key_t       m_key;
		};

		constexpr named_t named[]{ { "up", key_t::up },
		                           { "down", key_t::down },
		                           { "left", key_t::left },
		                           { "right", key_t::right },
		                           { "home", key_t::home },
		                           { "end", key_t::end },
		                           { "page_up", key_t::page_up },
		                           { "page_down", key_t::page_down },
		                           { "insert", key_t::insert },
		                           { "delete", key_t::delete_key },
		                           { "backspace", key_t::backspace },
		                           { "tab", key_t::tab },
		                           { "enter", key_t::enter },
		                           { "escape", key_t::escape },
		                           { "space", key_t::space },
		                           { "shift", key_t::shift },
		                           { "ctrl", key_t::control },
		                           { "alt", key_t::alt },
		                           { "grave", key_t::grave } };

		for( const named_t& key : named ) {
			if( name == key.m_name )
				return key.m_key;
		}

		return key_t::unknown;
	}

	bool parse_test_pointer( const std::vector< std::string >& words, std::vector< test_pointer_step_t >& steps,
	                         std::string& error ) {
		using kind_t = test_pointer_step_t::kind_t;

		const std::string   what = words.empty( ) ? std::string( ) : words[ 0 ];
		test_pointer_step_t step{ };
		bool                parsed{ };

		// read the words that go with this kind of step.
		if( what == "glide" )
			parsed = parse_glide( words, step );
		else if( what == "press" || what == "release" || what == "click" ) {
			step.m_kind   = what == "release" ? kind_t::release : kind_t::press;
			step.m_button = button_named( words, 1 );
			parsed        = step.m_button >= 0;
		}
		else if( what == "wait" ) {
			step.m_kind = kind_t::wait;
			parsed      = words.size( ) == 2 && parse_seconds( words, 1, step.m_seconds );
		}
		else if( what == "key" )
			parsed = parse_key( words, step );
		else if( what == "type" )
			parsed = parse_type( words, step );
		else if( what == "rate" ) {
			step.m_kind = kind_t::rate;
			parsed      = words.size( ) == 2 && parse_decimal( words[ 1 ], step.m_rate ) && step.m_rate >= 0.0;
		}
		else if( what == "hide" && words.size( ) == 1 ) {
			step.m_kind = kind_t::hide;
			parsed      = true;
		}
		else {
			error = "no step \"" + what + "\"";
			return false;
		}

		if( !parsed ) {
			error = "wrong arguments for " + what;
			return false;
		}

		steps.push_back( step );

		if( what == "click" )
			add_release( step, steps );

		return true;
	}

	void TestPointer::add( test_pointer_step_t step ) {
		m_steps.push_back( std::move( step ) );
	}

	void TestPointer::advance( double now, std::vector< os::input_event_t >& events, resolve_fn_t resolve,
	                           void* context ) {
		while( !m_steps.empty( ) ) {
			test_pointer_step_t& step = m_steps.front( );

			// the first step after a pause starts now.
			if( m_started < 0.0 )
				begin_step( now );

			find_target( step, resolve, context );

			if( !run_step( step, now - m_started, events ) )
				return;

			// the next step starts where this one should have ended, so a late frame doesn't stretch the script.
			const double ended = std::min( now, m_started + step_length( step ) );
			m_steps.pop_front( );
			begin_step( m_steps.empty( ) ? -1.0 : ended );
		}
	}

	void TestPointer::begin_step( double now ) {
		m_started = now;
		m_typed   = 0;
		m_glided  = 0.0;
		m_from_x  = m_x;
		m_from_y  = m_y;
	}

	// an element target is found once, when its glide starts; one that isn't there leaves the pointer where it is.
	void TestPointer::find_target( test_pointer_step_t& step, resolve_fn_t resolve, void* context ) {
		if( step.m_kind != test_pointer_step_t::kind_t::glide || step.m_screen.empty( ) )
			return;

		if( !resolve || !resolve( context, step.m_screen, step.m_text, step.m_nth, step.m_x, step.m_y ) ) {
			++m_misses;
			step.m_x = m_x;
			step.m_y = m_y;
		}

		step.m_screen.clear( );
	}

	// the step's events due after elapsed seconds; true when it ended.
	bool TestPointer::run_step( const test_pointer_step_t& step, double elapsed,
	                            std::vector< os::input_event_t >& events ) {
		using kind_t = test_pointer_step_t::kind_t;

		switch( step.m_kind ) {
		case kind_t::glide:
			return glide( step, elapsed, events );
		case kind_t::press:
		case kind_t::release:
			press( step, events );
			break;
		case kind_t::wait:
			return elapsed >= step.m_seconds;
		case kind_t::key: {
			os::input_event_t event{ };
			event.m_kind      = os::input_kind_t::key_down;
			event.m_key       = step.m_key;
			event.m_modifiers = step.m_modifiers;
			events.push_back( event );

			event.m_kind = os::input_kind_t::key_up;
			events.push_back( event );
			break;
		}
		case kind_t::type:
			return type( step, elapsed, events );
		case kind_t::hide:
			m_shown = false;
			break;
		case kind_t::rate:
			m_rate = step.m_rate;
			break;
		}

		return true;
	}

	bool TestPointer::glide( const test_pointer_step_t& step, double elapsed,
	                         std::vector< os::input_event_t >& events ) {
		// what a fast mouse sent since the last frame.
		const double until = std::min( elapsed, step.m_seconds );
		const double apart = m_rate > 0.0 ? 1.0 / m_rate : until;

		while( m_glided + apart < until ) {
			m_glided += apart;
			glide_to( step, m_glided, events );
		}

		if( elapsed >= step.m_seconds ) {
			move_to( step.m_x, step.m_y, events );
			return true;
		}

		glide_to( step, elapsed, events );

		return false;
	}

	// part of the way there.
	void TestPointer::glide_to( const test_pointer_step_t& step, double seconds,
	                            std::vector< os::input_event_t >& events ) {
		const float t = ease_in_out( static_cast< float >( seconds / step.m_seconds ) );
		move_to( m_from_x + ( step.m_x - m_from_x ) * t, m_from_y + ( step.m_y - m_from_y ) * t, events );
	}

	// ASCII, a character every type_step seconds as typed.
	bool TestPointer::type( const test_pointer_step_t& step, double elapsed,
	                        std::vector< os::input_event_t >& events ) {
		const std::size_t length = step.m_text.size( );
		const std::size_t due    = std::min( length, static_cast< std::size_t >( elapsed / type_step ) + 1 );

		for( ; m_typed < due; ++m_typed ) {
			os::input_event_t event{ };
			event.m_kind      = os::input_kind_t::text;
			event.m_character = static_cast< unsigned char >( step.m_text[ m_typed ] );
			events.push_back( event );
		}

		return m_typed == length && elapsed >= step_length( step );
	}

	void TestPointer::move_to( float x, float y, std::vector< os::input_event_t >& events ) {
		m_x     = x;
		m_y     = y;
		m_shown = true;

		os::input_event_t move{ };
		move.m_kind = os::input_kind_t::mouse_move;
		move.m_x    = static_cast< std::int32_t >( x + 0.5f );
		move.m_y    = static_cast< std::int32_t >( y + 0.5f );
		events.push_back( move );
	}

	// a press or a release, where the pointer is.
	void TestPointer::press( const test_pointer_step_t& step, std::vector< os::input_event_t >& events ) {
		m_down = step.m_kind == test_pointer_step_t::kind_t::press;

		os::input_event_t event{ };
		event.m_kind   = m_down ? os::input_kind_t::mouse_down : os::input_kind_t::mouse_up;
		event.m_button = step.m_button;
		event.m_x      = static_cast< std::int32_t >( m_x + 0.5f );
		event.m_y      = static_cast< std::int32_t >( m_y + 0.5f );
		events.push_back( event );
	}
}
