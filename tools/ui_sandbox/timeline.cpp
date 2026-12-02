#include "timeline.h"

#include "files.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace p2sr::sandbox {
	namespace {
		// frames between a press and its release, so the pressed look shows.
		constexpr std::int32_t click_frames{ 6 };
		constexpr std::int32_t key_frames{ 3 };
		constexpr std::int32_t type_frames{ 3 };

		bool number( const std::string& word, float& value ) {
			char* end{ };
			value = std::strtof( word.c_str( ), &end );
			return !word.empty( ) && end && *end == '\0';
		}

		bool whole( const std::string& word, std::int32_t& value ) {
			char* end{ };
			value = static_cast< std::int32_t >( std::strtol( word.c_str( ), &end, 10 ) );
			return !word.empty( ) && end && *end == '\0';
		}

		// a button word: left (or none), right or middle.
		bool button( const std::vector< std::string >& words, std::size_t at, std::int32_t& value ) {
			const std::string word = at < words.size( ) ? words[ at ] : "left";
			value                  = word == "left" ? 0 : word == "right" ? 1
			                                          : word == "middle"  ? 2
			                                                              : -1;
			return value >= 0 && words.size( ) <= at + 1;
		}

		bool modifier( const std::string& word, std::uint32_t& modifiers ) {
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

		// the words from at on as a target: `x y` or `@<screen> <name...>`.
		bool target( const std::vector< std::string >& words, std::size_t at, std::size_t& used, timeline_step_t& step ) {
			if( at < words.size( ) && words[ at ].size( ) > 1 && words[ at ][ 0 ] == '@' && at + 1 < words.size( ) ) {
				step.m_screen = words[ at ].substr( 1 );
				step.m_name   = words[ at + 1 ];
				used          = 2;
				return true;
			}

			used = 2;
			return at + 1 < words.size( ) && number( words[ at ], step.m_x ) && number( words[ at + 1 ], step.m_y );
		}

		// one line's step; false with what's wrong.
		bool parse_step( const std::vector< std::string >& words, const std::string& rest, timeline_step_t& step, std::string& error ) {
			using kind_t           = timeline_step_t::kind_t;
			const std::string what = words[ 1 ];
			std::size_t       used{ };
			if( what == "move" ) {
				step.m_kind = kind_t::move;
				if( target( words, 2, used, step ) && words.size( ) == 2 + used )
					return true;
			} else if( what == "glide" || what == "drag" ) {
				step.m_kind = what == "glide" ? kind_t::glide : kind_t::drag;
				if( words.size( ) > 2 && whole( words[ 2 ], step.m_frames ) && step.m_frames > 0 && target( words, 3, used, step ) ) {
					bool good = true;
					for( std::size_t at = 3 + used; at < words.size( ); ++at )
						good = good && step.m_kind == kind_t::drag && modifier( words[ at ], step.m_modifiers );
					if( good )
						return true;
				}
			} else if( what == "press" || what == "release" || what == "click" ) {
				step.m_kind = what == "press" ? kind_t::press : what == "release" ? kind_t::release
				                                                                  : kind_t::click;
				if( button( words, 2, step.m_button ) )
					return true;
			} else if( what == "wheel" ) {
				step.m_kind = kind_t::wheel;
				if( words.size( ) == 3 && number( words[ 2 ], step.m_wheel ) )
					return true;
			} else if( what == "key" ) {
				step.m_kind = kind_t::key;
				step.m_key  = words.size( ) > 2 ? timeline_key( words[ 2 ] ) : os::key_t::unknown;
				bool good   = step.m_key != os::key_t::unknown;
				for( std::size_t at = 3; at < words.size( ); ++at )
					good = good && modifier( words[ at ], step.m_modifiers );
				if( good )
					return true;
			} else if( what == "type" ) {
				step.m_kind = kind_t::type;
				step.m_name = rest;
				if( !rest.empty( ) )
					return true;
			} else if( what == "probe" ) {
				step.m_kind = kind_t::probe;
				if( words.size( ) == 4 ) {
					step.m_screen = words[ 2 ];
					step.m_name   = words[ 3 ];
					return true;
				}
			} else {
				error = "no step " + what;
				return false;
			}

			error = "wrong arguments for " + what;
			return false;
		}

		// RmlUi's ease-in-out: slow off, fast through the middle, slow in.
		float ease( float t ) noexcept {
			return t < 0.5f ? 4.0f * t * t * t : 1.0f - ( -2.0f * t + 2.0f ) * ( -2.0f * t + 2.0f ) * ( -2.0f * t + 2.0f ) * 0.5f;
		}
	}

	os::key_t timeline_key( const std::string& name ) noexcept {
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
		constexpr named_t named[]{ { "up", key_t::up }, { "down", key_t::down }, { "left", key_t::left }, { "right", key_t::right }, { "home", key_t::home }, { "end", key_t::end }, { "page_up", key_t::page_up }, { "page_down", key_t::page_down }, { "insert", key_t::insert }, { "delete", key_t::delete_key }, { "backspace", key_t::backspace }, { "tab", key_t::tab }, { "enter", key_t::enter }, { "escape", key_t::escape }, { "space", key_t::space }, { "shift", key_t::shift }, { "ctrl", key_t::control }, { "alt", key_t::alt }, { "grave", key_t::grave } };
		for( const named_t& key : named ) {
			if( name == key.m_name )
				return key.m_key;
		}

		return key_t::unknown;
	}

	bool parse_timeline( const std::string& text, std::vector< timeline_step_t >& steps, std::string& error ) {
		steps.clear( );
		std::istringstream lines{ text };
		std::string        line;
		std::int32_t       previous{ };
		for( std::int32_t number = 1; std::getline( lines, line ); ++number ) {
			if( !line.empty( ) && line.back( ) == '\r' )
				line.pop_back( );
			// a comment ends the line, except in type's text.
			std::istringstream         stream{ line };
			std::vector< std::string > words;
			for( std::string word; stream >> word && word[ 0 ] != '#' && word.rfind( "//", 0 ) != 0; )
				words.push_back( word );
			if( words.empty( ) )
				continue;

			timeline_step_t step;
			const bool      relative = words[ 0 ][ 0 ] == '+';
			if( words.size( ) < 2 || !whole( relative ? words[ 0 ].substr( 1 ) : words[ 0 ], step.m_frame ) || step.m_frame < 0 ) {
				error = "line " + std::to_string( number ) + ": no frame and step";
				return false;
			}
			if( relative )
				step.m_frame += previous;
			previous = step.m_frame;

			// type's text: the rest of the line after the word "type".
			std::string       rest;
			const std::size_t at = line.find( " type " );
			if( words[ 1 ] == "type" && at != std::string::npos )
				rest = line.substr( at + 6 );
			std::string wrong;
			if( !parse_step( words, rest, step, wrong ) ) {
				error = "line " + std::to_string( number ) + ": " + wrong;
				return false;
			}
			steps.push_back( step );
		}

		std::stable_sort( steps.begin( ), steps.end( ), []( const timeline_step_t& left, const timeline_step_t& right ) {
			return left.m_frame < right.m_frame;
		} );
		return true;
	}

	bool Timeline::load( const std::string& path, std::string& error ) {
		std::string text;
		if( !read_file( path, text ) ) {
			error = "couldn't read " + path;
			return false;
		}

		return parse_timeline( text, m_steps, error );
	}

	bool Timeline::moves_pointer( ) const noexcept {
		return std::any_of( m_steps.begin( ), m_steps.end( ), []( const timeline_step_t& step ) {
			return step.m_kind == timeline_step_t::kind_t::move || step.m_kind == timeline_step_t::kind_t::glide || step.m_kind == timeline_step_t::kind_t::drag;
		} );
	}

	std::int32_t Timeline::end_frame( ) const noexcept {
		std::int32_t end{ };
		for( const timeline_step_t& step : m_steps ) {
			const std::int32_t length = step.m_kind == timeline_step_t::kind_t::type ? static_cast< std::int32_t >( step.m_name.size( ) ) * type_frames : step.m_frames + click_frames;
			end                       = std::max( end, step.m_frame + length + 1 );
		}

		return end;
	}

	void Timeline::move_to( float x, float y, std::uint32_t modifiers, std::vector< os::input_event_t >& events ) {
		m_x = x;
		m_y = y;
		os::input_event_t move{ };
		move.m_kind      = os::input_kind_t::mouse_move;
		move.m_x         = static_cast< std::int32_t >( x + 0.5f );
		move.m_y         = static_cast< std::int32_t >( y + 0.5f );
		move.m_modifiers = modifiers;
		events.push_back( move );
	}

	void Timeline::step( std::int32_t frame, resolve_fn_t resolve, probe_fn_t probe, void* context, std::vector< os::input_event_t >& events ) {
		using kind_t = timeline_step_t::kind_t;
		events.clear( );

		// the glide under way: this frame's point on it, and a drag's release at its end.
		if( m_glide_from_frame >= 0 ) {
			const float t = std::min( 1.0f, static_cast< float >( frame - m_glide_from_frame ) / static_cast< float >( m_glide_frames ) );
			const float e = ease( t );
			move_to( m_from_x + ( m_to_x - m_from_x ) * e, m_from_y + ( m_to_y - m_from_y ) * e, m_dragging ? m_drag_modifiers : 0u, events );
			if( t >= 1.0f ) {
				m_glide_from_frame = -1;
				if( m_dragging ) {
					os::input_event_t up{ };
					up.m_kind      = os::input_kind_t::mouse_up;
					up.m_modifiers = m_drag_modifiers;
					events.push_back( up );
					m_dragging = false;
					m_down     = false;
				}
			}
		}

		for( std::size_t index = 0; index < m_pending.size( ); ) {
			if( m_pending[ index ].m_frame > frame ) {
				++index;
				continue;
			}
			if( m_pending[ index ].m_event.m_kind == os::input_kind_t::mouse_up )
				m_down = false;
			events.push_back( m_pending[ index ].m_event );
			m_pending.erase( m_pending.begin( ) + static_cast< std::ptrdiff_t >( index ) );
		}

		for( ; m_next < m_steps.size( ) && m_steps[ m_next ].m_frame <= frame; ++m_next ) {
			const timeline_step_t& step = m_steps[ m_next ];
			float                  x    = step.m_x;
			float                  y    = step.m_y;
			const bool             aims = step.m_kind == kind_t::move || step.m_kind == kind_t::glide || step.m_kind == kind_t::drag;
			if( aims && !step.m_screen.empty( ) ) {
				if( !resolve || !resolve( context, step.m_screen, step.m_name, x, y ) ) {
					std::printf( "timeline frame %d: no @%s %s\n", static_cast< int >( frame ), step.m_screen.c_str( ), step.m_name.c_str( ) );
					continue;
				}
				std::printf( "timeline frame %d: @%s %s at %.0f %.0f\n", static_cast< int >( frame ), step.m_screen.c_str( ), step.m_name.c_str( ), x, y );
			}

			os::input_event_t event{ };
			switch( step.m_kind ) {
			case kind_t::move:
				m_glide_from_frame = -1;
				move_to( x, y, 0u, events );
				break;
			case kind_t::glide:
			case kind_t::drag:
				// from where the pointer is; one that never moved starts there.
				if( m_x < 0.0f )
					move_to( x, y, 0u, events );
				m_from_x           = m_x;
				m_from_y           = m_y;
				m_to_x             = x;
				m_to_y             = y;
				m_glide_from_frame = frame;
				m_glide_frames     = step.m_frames;
				m_dragging         = step.m_kind == kind_t::drag;
				m_drag_modifiers   = step.m_modifiers;
				if( m_dragging ) {
					event.m_kind      = os::input_kind_t::mouse_down;
					event.m_modifiers = step.m_modifiers;
					events.push_back( event );
					m_down = true;
				}
				break;
			case kind_t::press:
			case kind_t::click:
				event.m_kind   = os::input_kind_t::mouse_down;
				event.m_button = step.m_button;
				events.push_back( event );
				m_down = true;
				if( step.m_kind == kind_t::click ) {
					event.m_kind = os::input_kind_t::mouse_up;
					m_pending.push_back( { frame + click_frames, event } );
				}
				break;
			case kind_t::release:
				event.m_kind   = os::input_kind_t::mouse_up;
				event.m_button = step.m_button;
				events.push_back( event );
				m_down = false;
				break;
			case kind_t::wheel:
				event.m_kind  = os::input_kind_t::mouse_wheel;
				event.m_wheel = step.m_wheel;
				events.push_back( event );
				break;
			case kind_t::key:
				event.m_kind      = os::input_kind_t::key_down;
				event.m_key       = step.m_key;
				event.m_modifiers = step.m_modifiers;
				events.push_back( event );
				event.m_kind = os::input_kind_t::key_up;
				m_pending.push_back( { frame + key_frames, event } );
				break;
			case kind_t::type:
				// ASCII; one character every few frames, as typed.
				for( std::size_t at = 0; at < step.m_name.size( ); ++at ) {
					event.m_kind      = os::input_kind_t::text;
					event.m_character = static_cast< unsigned char >( step.m_name[ at ] );
					m_pending.push_back( { frame + static_cast< std::int32_t >( at ) * type_frames, event } );
				}
				break;
			case kind_t::probe:
				if( probe )
					probe( context, step.m_screen, step.m_name );
				break;
			}
		}

		// typed text due this very frame (its first character).
		for( std::size_t index = 0; index < m_pending.size( ); ) {
			if( m_pending[ index ].m_frame > frame ) {
				++index;
				continue;
			}
			events.push_back( m_pending[ index ].m_event );
			m_pending.erase( m_pending.begin( ) + static_cast< std::ptrdiff_t >( index ) );
		}
	}
}
