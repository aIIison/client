#include "timeline.h"

#include "files.h"
#include "test_pointer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <utility>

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
			value                  = -1;

			if( word == "left" )
				value = 0;

			else if( word == "right" )
				value = 1;

			else if( word == "middle" )
				value = 2;

			return value >= 0 && words.size( ) <= at + 1;
		}

		// the words from at on as a target: `x y` or `@<screen> <name...>`.
		bool target( const std::vector< std::string >& words, std::size_t at, std::size_t& used,
		             timeline_step_t& step ) {
			const bool named = at + 1 < words.size( ) && words[ at ].size( ) > 1 && words[ at ][ 0 ] == '@';

			if( named ) {
				step.m_screen = words[ at ].substr( 1 );
				step.m_name   = words[ at + 1 ];
				used          = 2;

				return true;
			}

			used = 2;
			return at + 1 < words.size( ) && number( words[ at ], step.m_x ) && number( words[ at + 1 ], step.m_y );
		}

		using kind_t = timeline_step_t::kind_t;

		bool moves( const timeline_step_t& step ) {
			return step.m_kind == kind_t::move || step.m_kind == kind_t::glide || step.m_kind == kind_t::drag;
		}

		// glide|drag <frames> <target> [modifiers, a drag's only]
		bool read_glide( const std::vector< std::string >& words, timeline_step_t& step ) {
			std::size_t used{ };

			const bool timed = words.size( ) > 2 && whole( words[ 2 ], step.m_frames ) && step.m_frames > 0;

			if( !timed || !target( words, 3, used, step ) )
				return false;

			for( std::size_t at = 3 + used; at < words.size( ); ++at ) {
				if( step.m_kind != kind_t::drag || !add_modifier( words[ at ], step.m_modifiers ) )
					return false;
			}

			return true;
		}

		// key <name> [down|up] [modifiers]
		bool read_key( const std::vector< std::string >& words, timeline_step_t& step ) {
			// the key, then any of down, up and modifiers.
			step.m_key = words.size( ) > 2 ? key_named( words[ 2 ] ) : os::key_t::unknown;

			if( step.m_key == os::key_t::unknown )
				return false;

			// the rest of the words.
			for( std::size_t at = 3; at < words.size( ); ++at ) {
				if( words[ at ] == "down" || words[ at ] == "up" ) {
					step.m_press   = words[ at ] == "down";
					step.m_release = words[ at ] == "up";
				}

				else if( !add_modifier( words[ at ], step.m_modifiers ) )
					return false;
			}

			return true;
		}

		// the step named what, when there is one.
		bool step_kind( const std::string& what, kind_t& kind ) {
			constexpr std::pair< const char*, kind_t > kinds[]{
			    { "move", kind_t::move },
			    { "glide", kind_t::glide },
			    { "drag", kind_t::drag },
			    { "press", kind_t::press },
			    { "release", kind_t::release },
			    { "click", kind_t::click },
			    { "wheel", kind_t::wheel },
			    { "key", kind_t::key },
			    { "type", kind_t::type },
			    { "probe", kind_t::probe },
			};

			// the step's word names its kind.
			for( const auto& [ name, named ] : kinds ) {
				// the name in the table.
				if( what == name ) {
					kind = named;
					return true;
				}
			}

			return false;
		}

		// the words after the step's name; false when they don't fit it.
		bool read_arguments( const std::vector< std::string >& words, const std::string& rest, timeline_step_t& step ) {
			std::size_t used{ };

			// each kind takes its own words after the frame and the word.
			switch( step.m_kind ) {
			case kind_t::move:
				return target( words, 2, used, step ) && words.size( ) == 2 + used;
			case kind_t::glide:
			case kind_t::drag:
				return read_glide( words, step );
			case kind_t::press:
			case kind_t::release:
			case kind_t::click:
				return button( words, 2, step.m_button );
			case kind_t::wheel:
				return words.size( ) == 3 && number( words[ 2 ], step.m_wheel );
			case kind_t::key:
				return read_key( words, step );
			case kind_t::type:
				step.m_name = rest;
				return !rest.empty( );
			case kind_t::probe:
				if( words.size( ) != 4 )
					return false;

				step.m_screen = words[ 2 ];
				step.m_name   = words[ 3 ];

				return true;
			}

			return false;
		}

		// one line's step; false with what's wrong.
		bool parse_step( const std::vector< std::string >& words, const std::string& rest, timeline_step_t& step,
		                 std::string& error ) {
			const std::string what = words[ 1 ];

			if( !step_kind( what, step.m_kind ) ) {
				error = "no step " + what;
				return false;
			}

			if( read_arguments( words, rest, step ) )
				return true;

			error = "wrong arguments for " + what;

			return false;
		}

		// a line's words; a comment ends the line, except in type's text.
		std::vector< std::string > words_of( const std::string& line ) {
			std::istringstream         stream{ line };
			std::vector< std::string > words;

			for( std::string word; stream >> word && word[ 0 ] != '#' && word.rfind( "//", 0 ) != 0; )
				words.push_back( word );

			return words;
		}

		// the frame and the step name a line begins with; "+n" counts from the line before.
		bool read_frame( const std::vector< std::string >& words, std::int32_t previous, std::int32_t& frame ) {
			if( words.size( ) < 2 )
				return false;

			const bool relative = words[ 0 ][ 0 ] == '+';

			if( !whole( relative ? words[ 0 ].substr( 1 ) : words[ 0 ], frame ) || frame < 0 )
				return false;

			if( relative )
				frame += previous;

			return true;
		}
	}

	bool parse_timeline( const std::string& text, std::vector< timeline_step_t >& steps, std::string& error ) {
		steps.clear( );
		std::istringstream lines{ text };
		std::string        line;
		std::int32_t       previous{ };

		// one step per line that has words.
		for( std::int32_t number = 1; std::getline( lines, line ); ++number ) {
			// a CRLF file's lines end in \r.
			if( !line.empty( ) && line.back( ) == '\r' )
				line.pop_back( );

			const std::vector< std::string > words = words_of( line );

			if( words.empty( ) )
				continue;

			// the frame comes first.
			timeline_step_t step;

			if( !read_frame( words, previous, step.m_frame ) ) {
				error = "line " + std::to_string( number ) + ": no frame and step";
				return false;
			}

			previous = step.m_frame;

			// type's text: the rest of the line after the word "type".
			std::string       rest;
			const std::size_t at = line.find( " type " );

			// the text keeps its spacing.
			if( words[ 1 ] == "type" && at != std::string::npos )
				rest = line.substr( at + 6 );

			std::string wrong;

			// then the step itself.
			if( !parse_step( words, rest, step, wrong ) ) {
				error = "line " + std::to_string( number ) + ": " + wrong;
				return false;
			}

			steps.push_back( step );
		}

		// steps run in frame order, whatever order the script has them in.
		std::stable_sort(
		    steps.begin( ), steps.end( ),
		    []( const timeline_step_t& left, const timeline_step_t& right ) { return left.m_frame < right.m_frame; } );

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
		return std::any_of( m_steps.begin( ), m_steps.end( ), &moves );
	}

	std::int32_t Timeline::end_frame( ) const noexcept {
		std::int32_t end{ };

		for( const timeline_step_t& step : m_steps ) {
			const std::int32_t length = step.m_kind == timeline_step_t::kind_t::type
			                                ? static_cast< std::int32_t >( step.m_name.size( ) ) * type_frames
			                                : step.m_frames + click_frames;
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

	void Timeline::step( std::int32_t frame, resolve_fn_t resolve, probe_fn_t probe, void* context,
	                     std::vector< os::input_event_t >& events ) {
		events.clear( );
		advance_glide( frame, events );
		send_due( frame, events );

		// the script's steps that are due.
		for( ; m_next < m_steps.size( ) && m_steps[ m_next ].m_frame <= frame; ++m_next ) {
			// a step at a time, in order.
			const timeline_step_t& step = m_steps[ m_next ];
			float                  x    = step.m_x;

			// where the step points, unless it names an element.
			float y = step.m_y;

			// a step that aims at a named element asks where it is now.
			const bool aims = step.m_kind == kind_t::move || step.m_kind == kind_t::glide ||
			                  step.m_kind == kind_t::drag;

			// an element named by the step that isn't on screen skips the step.
			if( aims && !step.m_screen.empty( ) ) {
				if( !resolve || !resolve( context, step.m_screen, step.m_name, x, y ) ) {
					std::printf( "timeline frame %d: no @%s %s\n", static_cast< int >( frame ), step.m_screen.c_str( ),
					             step.m_name.c_str( ) );
					continue;
				}

				std::printf( "timeline frame %d: @%s %s at %.0f %.0f\n", static_cast< int >( frame ),
				             step.m_screen.c_str( ), step.m_name.c_str( ), x, y );
			}

			// then its events, by kind.
			os::input_event_t event{ };

			switch( step.m_kind ) {
			case kind_t::move:
				m_glide_from_frame = -1;
				move_to( x, y, 0u, events );
				break;
			case kind_t::glide:
			case kind_t::drag:
				start_glide( step, x, y, frame, events );
				break;
			case kind_t::press:
			case kind_t::click:
				press( step, frame, events );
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
				press_key( step, frame, events );
				break;
			case kind_t::type:
				type_text( step, frame );
				break;
			case kind_t::probe:
				if( probe )
					probe( context, step.m_screen, step.m_name );

				break;
			}
		}

		// typed text due this very frame (its first character).
		send_due( frame, events );
	}

	// the glide under way: this frame's point on it, and a drag's release at its end.
	void Timeline::advance_glide( std::int32_t frame, std::vector< os::input_event_t >& events ) {
		if( m_glide_from_frame < 0 )
			return;

		// move the pointer along the eased line.
		const float t = std::min( 1.0f, static_cast< float >( frame - m_glide_from_frame ) /
		                                    static_cast< float >( m_glide_frames ) );
		const float e = ease_in_out( t );
		move_to( m_from_x + ( m_to_x - m_from_x ) * e, m_from_y + ( m_to_y - m_from_y ) * e,
		         m_dragging ? m_drag_modifiers : 0u, events );

		if( t < 1.0f )
			return;

		m_glide_from_frame = -1;

		// a drag lets go where it arrives.
		if( m_dragging ) {
			// let go of the button.
			os::input_event_t up{ };
			up.m_kind      = os::input_kind_t::mouse_up;
			up.m_modifiers = m_drag_modifiers;
			events.push_back( up );
			m_dragging = false;
			m_down     = false;
		}
	}

	// the events an earlier step left for a later frame.
	void Timeline::send_due( std::int32_t frame, std::vector< os::input_event_t >& events ) {
		for( std::size_t index = 0; index < m_pending.size( ); ) {
			if( m_pending[ index ].m_frame > frame ) {
				// not yet.
				++index;
				continue;
			}

			// events whose frame has come go out, in the order they were added.
			if( m_pending[ index ].m_event.m_kind == os::input_kind_t::mouse_up )
				m_down = false;

			events.push_back( m_pending[ index ].m_event );
			m_pending.erase( m_pending.begin( ) + static_cast< std::ptrdiff_t >( index ) );
		}
	}

	void Timeline::start_glide( const timeline_step_t& step, float x, float y, std::int32_t frame,
	                            std::vector< os::input_event_t >& events ) {
		// from where the pointer is; one that never moved starts there.
		if( m_x < 0.0f )
			move_to( x, y, 0u, events );

		// remember both ends; frame by frame the pointer moves between them.
		m_from_x           = m_x;
		m_from_y           = m_y;
		m_to_x             = x;
		m_to_y             = y;
		m_glide_from_frame = frame;
		m_glide_frames     = step.m_frames;
		m_dragging         = step.m_kind == kind_t::drag;
		m_drag_modifiers   = step.m_modifiers;

		if( !m_dragging )
			return;

		// a drag presses at its start.
		os::input_event_t down{ };
		down.m_kind      = os::input_kind_t::mouse_down;
		down.m_modifiers = step.m_modifiers;
		events.push_back( down );
		m_down = true;
	}

	// press, and for a click the release a few frames on.
	void Timeline::press( const timeline_step_t& step, std::int32_t frame, std::vector< os::input_event_t >& events ) {
		os::input_event_t event{ };
		event.m_kind   = os::input_kind_t::mouse_down;
		event.m_button = step.m_button;
		events.push_back( event );
		m_down = true;

		if( step.m_kind != kind_t::click )
			return;

		event.m_kind = os::input_kind_t::mouse_up;
		m_pending.push_back( { frame + click_frames, event } );
	}

	void Timeline::press_key( const timeline_step_t& step, std::int32_t frame,
	                          std::vector< os::input_event_t >& events ) {
		// down now, up a few frames later.
		os::input_event_t event{ };
		event.m_kind      = os::input_kind_t::key_down;
		event.m_key       = step.m_key;
		event.m_modifiers = step.m_modifiers;

		if( step.m_press )
			events.push_back( event );

		event.m_kind = os::input_kind_t::key_up;

		if( !step.m_release )
			return;

		// a whole press holds the key a few frames; a lone release goes now.
		if( step.m_press )
			m_pending.push_back( { frame + key_frames, event } );

		else
			events.push_back( event );
	}

	// ASCII; one character every few frames, as typed.
	void Timeline::type_text( const timeline_step_t& step, std::int32_t frame ) {
		os::input_event_t event{ };

		for( std::size_t at = 0; at < step.m_name.size( ); ++at ) {
			event.m_kind      = os::input_kind_t::text;
			event.m_character = static_cast< unsigned char >( step.m_name[ at ] );
			m_pending.push_back( { frame + static_cast< std::int32_t >( at ) * type_frames, event } );
		}
	}
}
