#include "test_pointer.h"

#include <algorithm>
#include <cstdlib>

namespace p2sr {
	namespace {
		// seconds a click holds the button, so the pressed look shows.
		constexpr double click_hold{ 0.1 };

		bool number( const std::string& word, float& value ) {
			char* end{ };
			value = std::strtof( word.c_str( ), &end );

			return !word.empty( ) && end && *end == '\0';
		}

		// a button word: left (or none), right or middle; -1 for another.
		std::int32_t button_named( const std::vector< std::string >& words, std::size_t at ) {
			const std::string word = at < words.size( ) ? words[ at ] : "left";

			if( words.size( ) > at + 1 )
				return -1;

			return word == "left" ? 0 : word == "right" ? 1 : word == "middle" ? 2 : -1;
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
		return t < 0.5f ? 4.0f * t * t * t
		                : 1.0f - ( -2.0f * t + 2.0f ) * ( -2.0f * t + 2.0f ) * ( -2.0f * t + 2.0f ) * 0.5f;
	}

	os::key_t key_named( const std::string& name ) noexcept {
		using os::key_t;

		if( name.size( ) == 1 && name[ 0 ] >= 'a' && name[ 0 ] <= 'z' )
			return static_cast< key_t >( static_cast< int >( key_t::a ) + ( name[ 0 ] - 'a' ) );

		if( name.size( ) == 1 && name[ 0 ] >= '0' && name[ 0 ] <= '9' )
			return static_cast< key_t >( static_cast< int >( key_t::digit_0 ) + ( name[ 0 ] - '0' ) );

		if( name.size( ) >= 2 && name.size( ) <= 3 && name[ 0 ] == 'f' ) {
			const int number = std::atoi( name.c_str( ) + 1 );
			if( number >= 1 && number <= 12 )
				return static_cast< key_t >( static_cast< int >( key_t::f1 ) + number - 1 );
		}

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
		test_pointer_step_t step{ };
		const std::string   what = words.empty( ) ? std::string( ) : words[ 0 ];
		float               milliseconds{ };

		if( what == "glide" ) {
			step.m_kind        = kind_t::glide;
			const bool element = words.size( ) > 2 && words[ 1 ].size( ) > 1 && words[ 1 ][ 0 ] == '@';
			if( element ) {
				step.m_screen = words[ 1 ].substr( 1 );
				step.m_text   = words[ 2 ];

				const std::size_t sharp = step.m_text.rfind( '#' );
				if( sharp != std::string::npos ) {
					const int nth = std::atoi( step.m_text.c_str( ) + sharp + 1 );
					step.m_nth    = nth > 0 ? static_cast< std::size_t >( nth - 1 ) : 0;
					step.m_text.erase( sharp );
				}
			}

			if( ( words.size( ) == 3 || words.size( ) == 4 ) &&
			    ( element || ( number( words[ 1 ], step.m_x ) && number( words[ 2 ], step.m_y ) ) ) &&
			    ( words.size( ) == 3 || ( number( words[ 3 ], milliseconds ) && milliseconds >= 0.0f ) ) ) {
				step.m_seconds = milliseconds / 1000.0;
				steps.push_back( step );

				return true;
			}
		}
		else if( what == "press" || what == "release" || what == "click" ) {
			step.m_kind   = what == "release" ? kind_t::release : kind_t::press;
			step.m_button = button_named( words, 1 );
			if( step.m_button >= 0 ) {
				steps.push_back( step );

				if( what == "click" ) {
					test_pointer_step_t hold{ };
					hold.m_kind    = kind_t::wait;
					hold.m_seconds = click_hold;
					steps.push_back( hold );
					step.m_kind = kind_t::release;
					steps.push_back( step );
				}

				return true;
			}
		}
		else if( what == "wait" ) {
			step.m_kind = kind_t::wait;

			if( words.size( ) == 2 && number( words[ 1 ], milliseconds ) && milliseconds >= 0.0f ) {
				step.m_seconds = milliseconds / 1000.0;
				steps.push_back( step );

				return true;
			}
		}
		else if( what == "key" ) {
			step.m_kind = kind_t::key;
			step.m_key  = words.size( ) > 1 ? key_named( words[ 1 ] ) : os::key_t::unknown;
			bool good   = step.m_key != os::key_t::unknown;

			for( std::size_t at = 2; at < words.size( ); ++at )
				good = good && add_modifier( words[ at ], step.m_modifiers );

			if( good ) {
				steps.push_back( step );
				return true;
			}
		}
		else if( what == "type" ) {
			step.m_kind = kind_t::type;

			for( std::size_t at = 1; at < words.size( ); ++at )
				step.m_text += ( at > 1 ? " " : "" ) + words[ at ];

			if( !step.m_text.empty( ) ) {
				steps.push_back( step );
				return true;
			}
		}
		else if( what == "hide" && words.size( ) == 1 ) {
			step.m_kind = kind_t::hide;
			steps.push_back( step );

			return true;
		}
		else {
			error = "no step \"" + what + "\"";
			return false;
		}

		error = "wrong arguments for " + what;
		return false;
	}

	void TestPointer::add( test_pointer_step_t step ) {
		m_steps.push_back( std::move( step ) );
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

	void TestPointer::advance( double now, std::vector< os::input_event_t >& events, resolve_fn_t resolve,
	                           void* context ) {
		using kind_t = test_pointer_step_t::kind_t;
		while( !m_steps.empty( ) ) {
			test_pointer_step_t& step = m_steps.front( );

			if( m_started < 0.0 ) {
				m_started = now;
				m_typed   = 0;
				m_from_x  = m_x;
				m_from_y  = m_y;
			}

			// an element target is found once, when its glide starts.
			if( step.m_kind == kind_t::glide && !step.m_screen.empty( ) ) {
				if( !resolve || !resolve( context, step.m_screen, step.m_text, step.m_nth, step.m_x, step.m_y ) ) {
					++m_misses;
					step.m_x = m_x;
					step.m_y = m_y;
				}

				step.m_screen.clear( );
			}

			const double      elapsed = now - m_started;
			bool              ended   = true;
			os::input_event_t event{ };

			switch( step.m_kind ) {
			case kind_t::glide:
				if( elapsed < step.m_seconds ) {
					const float t = ease_in_out( static_cast< float >( elapsed / step.m_seconds ) );
					move_to( m_from_x + ( step.m_x - m_from_x ) * t, m_from_y + ( step.m_y - m_from_y ) * t, events );
					ended = false;
				}
				else
					move_to( step.m_x, step.m_y, events );

				break;
			case kind_t::press:
			case kind_t::release:
				event.m_kind = step.m_kind == kind_t::press ? os::input_kind_t::mouse_down : os::input_kind_t::mouse_up;
				event.m_button = step.m_button;
				event.m_x      = static_cast< std::int32_t >( m_x + 0.5f );
				event.m_y      = static_cast< std::int32_t >( m_y + 0.5f );
				m_down         = step.m_kind == kind_t::press;
				events.push_back( event );
				break;
			case kind_t::wait:
				ended = elapsed >= step.m_seconds;
				break;
			case kind_t::key:
				event.m_kind      = os::input_kind_t::key_down;
				event.m_key       = step.m_key;
				event.m_modifiers = step.m_modifiers;
				events.push_back( event );
				event.m_kind = os::input_kind_t::key_up;
				events.push_back( event );
				break;
			case kind_t::type: {
				// ASCII, a character every type_step seconds as typed.
				const auto due = std::min( step.m_text.size( ), static_cast< std::size_t >( elapsed / type_step ) + 1 );
				for( ; m_typed < due; ++m_typed ) {
					event.m_kind      = os::input_kind_t::text;
					event.m_character = static_cast< unsigned char >( step.m_text[ m_typed ] );
					events.push_back( event );
				}

				ended = m_typed == step.m_text.size( ) &&
				        elapsed >= static_cast< double >( step.m_text.size( ) ) * type_step;
				break;
			}
			case kind_t::hide:
				m_shown = false;
				break;
			}

			if( !ended )
				return;

			// the next step starts where this one should have ended, so a late
			// frame doesn't stretch the script.
			const double length = step.m_kind == kind_t::glide || step.m_kind == kind_t::wait ? step.m_seconds
			                      : step.m_kind == kind_t::type
			                          ? static_cast< double >( step.m_text.size( ) ) * type_step
			                          : 0.0;
			m_steps.pop_front( );
			m_started = m_steps.empty( ) ? -1.0 : std::min( now, m_started + length );
			m_typed   = 0;
			m_from_x  = m_x;
			m_from_y  = m_y;
		}
	}
}
