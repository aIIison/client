#include "test_mode.h"

#include "bridge/coop_logic.h"
#include "callback.h"
#include "files.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace p2sr {
	namespace {
		using steady_clock_t = std::chrono::steady_clock;

		// how long p2sr_wait_event waits when the script gives no limit.
		constexpr float default_event_seconds{ 60.0f };

		// what p2sr_expect_state can check.
		constexpr const char* state_fields[]{ "map", "challenge_mode", "loading", "demo_playback", "coop_role", "partner" };

		// the same, for what isn't in the game's state (TestMode::set_state_source).
		constexpr const char* source_fields[]{ "match_session", "finished_courses", "saved_maps" };

		bool from_source( const std::string& field ) {
			return std::find( std::begin( source_fields ), std::end( source_fields ), field ) != std::end( source_fields );
		}

		float seconds_between( steady_clock_t::time_point from, steady_clock_t::time_point to ) {
			return std::chrono::duration< float >( to - from ).count( );
		}

		// "line 12: ", in front of a message about a step.
		std::string line_of( const test_step_t& step ) {
			return "line " + std::to_string( step.m_line ) + ": ";
		}

		// -- reading a script --

		// the first word and the rest of the line.
		void split_word( const std::string& line, std::string& word, std::string& rest ) {
			const std::size_t blank = line.find_first_of( " \t" );

			word = line.substr( 0, blank );
			rest = blank == std::string::npos ? std::string( ) : trim( line.substr( blank ) );
		}

		bool event_by_name( const std::string& name, std::int32_t& event ) {
			for( std::size_t index = 0; index < event_count; ++index ) {
				if( name == event_names[ index ] ) {
					event = static_cast< std::int32_t >( index );
					return true;
				}
			}

			return false;
		}

		// a word that starts like a test step but isn't one. every other word, p2sr_ commands included, is a console
		// command.
		bool looks_like_step( const std::string& word ) {
			for( const char* prefix : { "p2sr_wait", "p2sr_expect", "p2sr_time_limit", "p2sr_pass", "p2sr_fail" } ) {
				if( starts_with( word, prefix ) )
					return true;
			}

			return false;
		}

		// each of these reads what follows its word into the step, and returns what is wrong with it, or nothing.
		std::string read_wait_frames( const std::string& frames, test_step_t& step ) {
			step.m_kind = test_step_kind_t::wait_frames;

			if( !parse_whole( frames.c_str( ), step.m_number ) || step.m_number < 0 )
				return "p2sr_wait needs a number of frames";

			return { };
		}

		std::string read_wait_seconds( const std::string& seconds, test_step_t& step ) {
			step.m_kind    = test_step_kind_t::wait_seconds;
			step.m_seconds = std::strtof( seconds.c_str( ), nullptr );

			if( !( step.m_seconds > 0.0f ) )
				return "p2sr_wait_seconds needs a positive number of seconds";

			return { };
		}

		std::string read_time_limit( const std::string& seconds, test_step_t& step ) {
			step.m_kind    = test_step_kind_t::time_limit;
			step.m_seconds = std::strtof( seconds.c_str( ), nullptr );

			if( !( step.m_seconds > 0.0f ) )
				return "p2sr_time_limit needs a positive number of seconds";

			return { };
		}

		std::string read_wait_event( const std::string& rest, test_step_t& step ) {
			step.m_kind = test_step_kind_t::wait_event;

			std::string seconds;
			split_word( rest, step.m_text, seconds );

			if( !event_by_name( step.m_text, step.m_number ) )
				return "unknown event \"" + step.m_text + "\"";

			// how long it may take.
			step.m_seconds = seconds.empty( ) ? default_event_seconds : std::strtof( seconds.c_str( ), nullptr );

			if( !( step.m_seconds > 0.0f ) )
				return "the time limit must be a positive number of seconds";

			return { };
		}

		std::string read_expect_state( const std::string& rest, test_step_t& step ) {
			step.m_kind = test_step_kind_t::expect_state;
			split_word( rest, step.m_text, step.m_value );

			for( const char* field : state_fields ) {
				if( step.m_text == field )
					return { };
			}

			if( from_source( step.m_text ) )
				return { };

			return "p2sr_expect_state checks map, challenge_mode, loading, demo_playback, coop_role, partner, match_session "
			       "finished_courses or saved_maps";
		}

		// one line of a script as a step; what is wrong with it, or nothing.
		std::string read_step( const std::string& line, test_step_t& step ) {
			std::string word;
			std::string rest;
			split_word( line, word, rest );

			// the waits, the check and the limit.
			if( word == "p2sr_wait" )
				return read_wait_frames( rest, step );

			if( word == "p2sr_wait_seconds" )
				return read_wait_seconds( rest, step );

			if( word == "p2sr_wait_event" )
				return read_wait_event( rest, step );

			if( word == "p2sr_expect_state" )
				return read_expect_state( rest, step );

			if( word == "p2sr_time_limit" )
				return read_time_limit( rest, step );

			// the ends.
			if( word == "p2sr_pass" ) {
				step.m_kind = test_step_kind_t::pass;
				return { };
			}

			if( word == "p2sr_fail" ) {
				step.m_kind = test_step_kind_t::fail;
				step.m_text = rest.empty( ) ? "the script failed" : rest;
				return { };
			}

			// a misspelt step would otherwise go to the console and the test would carry on without it.
			if( looks_like_step( word ) )
				return "unknown test command \"" + word + "\"";

			step.m_kind = test_step_kind_t::command;
			step.m_text = line;

			return { };
		}

		// -- the game state, as text --

		// what p2sr_expect_state compares.
		std::string state_text( const game_state_t& state, const std::string& field ) {
			if( field == "map" )
				return state.m_map;

			if( field == "coop_role" )
				return coop_role_name( state.m_coop_role );

			// the rest are on or off.
			bool on = state.m_loading;

			if( field == "challenge_mode" )
				on = state.m_challenge_mode;
			else if( field == "demo_playback" )
				on = state.m_demo_playback;
			else if( field == "partner" )
				on = state.m_partner.m_known;

			return on ? "1" : "0";
		}
	}

	bool parse_test_script( const std::string& text, std::vector< test_step_t >& steps, std::string& error ) {
		steps.clear( );

		std::size_t number = 0;

		for( std::size_t start = 0; start < text.size( ); ) {
			// the next line, without its comment.
			const std::size_t end  = std::min( text.find( '\n', start ), text.size( ) );
			std::string       line = text.substr( start, end - start );

			start = end + 1;
			++number;

			line = trim( line.substr( 0, line.find( "//" ) ) );

			if( line.empty( ) )
				continue;

			// what it says to do.
			test_step_t step{ };
			step.m_line = number;

			const std::string problem = read_step( line, step );

			if( !problem.empty( ) ) {
				error = line_of( step ) + problem;
				return false;
			}

			steps.push_back( std::move( step ) );
		}

		return true;
	}

	// -- starting and stopping --

	TestMode::~TestMode( ) {
		remove( );
	}

	bool TestMode::install( Events& events, const char* script_path, log_fn_t log, command_fn_t run_command ) {
		const std::string path = script_path ? script_path : "";
		std::string       text;

		if( !read_file( path, text ) ) {
			if( log )
				log( ( "[p2sr] test FAIL: can't read the script " + path ).c_str( ) );

			return false;
		}

		return install_text( events, text, log, run_command );
	}

	bool TestMode::install_text( Events& events, const std::string& text, log_fn_t log, command_fn_t run_command ) {
		remove( );
		m_log         = log;
		m_run_command = run_command;

		std::string error;

		if( !parse_test_script( text, m_steps, error ) ) {
			say( "[p2sr] test FAIL: " + error );
			return false;
		}

		// a test copy never takes the mouse, whatever the script does.
		test_step_t mouse{ };
		mouse.m_kind = test_step_kind_t::command;
		mouse.m_text = "cl_mouseenable 0";
		m_steps.insert( m_steps.begin( ), mouse );

		// the script runs from the events; a full listener table would leave it waiting forever, so a listener that
		// can't be added fails the test.
		m_events = &events;

		if( !listen( ) ) {
			remove( );
			say( "[p2sr] test FAIL: no room for the test's event listeners" );
			return false;
		}

		// from the first step.
		m_next       = 0;
		m_started    = steady_clock_t::now( );
		m_time_limit = default_timeout_seconds;
		m_finished   = false;
		m_passed     = false;
		m_waiting    = false;
		m_fired.fill( 0 );
		m_used.fill( 0 );

		say( "[p2sr] test: " + std::to_string( m_steps.size( ) ) + " steps" );

		return true;
	}

	void TestMode::set_state_source( state_fn_t state ) noexcept {
		m_state = state;
	}

	void TestMode::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );

		m_events = nullptr;
	}

	bool TestMode::listen( ) {
		return m_events->add_listener< frame_event_t >( member_callback< &TestMode::frame >, this ) &&
		       count_events< map_loaded_event_t, level_start_event_t, level_end_event_t, cm_timer_start_event_t,
		                     cm_timer_stop_event_t, player_spawn_event_t, crouch_fly_event_t, restart_event_t,
		                     demo_start_event_t, demo_stop_event_t, mode_changed_event_t, entity_input_event_t,
		                     portal_placed_event_t, cm_flags_event_t, timer_start_event_t, timer_split_event_t,
		                     timer_reset_event_t, timer_finish_event_t, coop_level_resume_event_t,
		                     coop_level_transition_event_t >( );
	}

	template < typename... event_payloads_t >
	bool TestMode::count_events( ) {
		return ( m_events->add_listener< event_payloads_t >(
		             member_callback< &TestMode::count_event< event_payloads_t > >, this ) &&
		         ... );
	}

	template < typename event_payload_t >
	void TestMode::count_event( const event_payload_t& ) {
		++m_fired[ static_cast< std::size_t >( event_payload_t::type ) ];
	}

	void TestMode::say( const std::string& line ) const {
		if( m_log )
			m_log( line.c_str( ) );
	}

	void TestMode::finish( bool passed, const std::string& message ) {
		if( m_finished )
			return;

		m_finished = true;
		m_passed   = passed;

		say( ( passed ? "[p2sr] test PASS" : "[p2sr] test FAIL: " ) + message );

		if( m_run_command )
			m_run_command( "quit" );
	}

	// -- the steps --

	void TestMode::frame( const frame_event_t& event ) {
		step( *event.m_state );
	}

	void TestMode::step( const game_state_t& state ) {
		if( m_finished )
			return;

		const steady_clock_t::time_point now = steady_clock_t::now( );

		if( seconds_between( m_started, now ) > m_time_limit ) {
			finish( false, "the whole test took longer than " + std::to_string( static_cast< int >( m_time_limit ) ) +
			                   " seconds" );
			return;
		}

		// run steps until one has to wait for a later frame, or ends the test.
		while( m_next < m_steps.size( ) ) {
			if( !run_step( m_steps[ m_next ], state, now ) )
				return;
		}

		finish( true, "" );
	}

	bool TestMode::run_step( const test_step_t& step, const game_state_t& state, steady_clock_t::time_point now ) {
		switch( step.m_kind ) {
		case test_step_kind_t::command:
			run_command( step );
			return false;
		case test_step_kind_t::wait_frames:
			return wait_frames( step );
		case test_step_kind_t::wait_seconds:
			return wait_seconds( step, now );
		case test_step_kind_t::wait_event:
			return wait_event( step, now );
		case test_step_kind_t::expect_state:
			return expect_state( step, state );
		case test_step_kind_t::time_limit:
			m_time_limit = step.m_seconds;
			next_step( );
			return true;
		case test_step_kind_t::pass:
			finish( true, "" );
			return false;
		case test_step_kind_t::fail:
			finish( false, line_of( step ) + step.m_text );
			return false;
		}

		return false;
	}

	void TestMode::next_step( ) {
		m_waiting = false;
		++m_next;
	}

	void TestMode::start_waiting( steady_clock_t::time_point now ) {
		if( m_waiting )
			return;

		m_waiting      = true;
		m_step_started = now;
	}

	// a command takes effect on later frames.
	void TestMode::run_command( const test_step_t& step ) {
		say( "[p2sr] test: " + step.m_text );

		if( !m_run_command || !m_run_command( step.m_text.c_str( ) ) ) {
			finish( false, line_of( step ) + "the engine couldn't run \"" + step.m_text + "\"" );
			return;
		}

		next_step( );

		// what fired before the command doesn't count for the waits after it.
		m_used = m_fired;
	}

	bool TestMode::wait_frames( const test_step_t& step ) {
		if( !m_waiting ) {
			m_waiting     = true;
			m_frames_left = step.m_number;
		}

		if( m_frames_left-- > 0 )
			return false;

		next_step( );
		return true;
	}

	bool TestMode::wait_seconds( const test_step_t& step, steady_clock_t::time_point now ) {
		start_waiting( now );

		if( seconds_between( m_step_started, now ) < step.m_seconds )
			return false;

		next_step( );
		return true;
	}

	bool TestMode::wait_event( const test_step_t& step, steady_clock_t::time_point now ) {
		start_waiting( now );

		const auto event = static_cast< std::size_t >( step.m_number );

		// nothing to use up yet.
		if( m_used[ event ] == m_fired[ event ] ) {
			if( seconds_between( m_step_started, now ) > step.m_seconds )
				finish( false, line_of( step ) + step.m_text + " didn't fire within " +
				                   std::to_string( static_cast< int >( step.m_seconds ) ) + " seconds" );

			return false;
		}

		// it fired: this wait has used it up.
		++m_used[ event ];
		say( "[p2sr] test: saw " + step.m_text );

		next_step( );
		return true;
	}

	bool TestMode::expect_state( const test_step_t& step, const game_state_t& state ) {
		std::string actual{ "unknown" };

		if( !from_source( step.m_text ) )
			actual = state_text( state, step.m_text );
		else if( m_state )
			actual = m_state( step.m_text );

		if( actual != step.m_value ) {
			finish( false,
			        line_of( step ) + step.m_text + " is \"" + actual + "\", expected \"" + step.m_value + "\"" );
			return false;
		}

		next_step( );
		return true;
	}
}
