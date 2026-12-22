#include "test_mode.h"

#include "files.h"
#include "text.h"

#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <sstream>

namespace p2sr {
	namespace {
		// the first word and the rest of the line.
		void split_word( const std::string& line, std::string& word, std::string& rest ) {
			const std::size_t blank = line.find_first_of( " \t" );
			word                    = blank == std::string::npos ? line : line.substr( 0, blank );
			rest                    = blank == std::string::npos ? std::string( ) : trim( line.substr( blank ) );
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

		// a word that starts like a test step but isn't one. every other word,
		// p2sr_ commands included, is a console command.
		bool looks_like_step( const std::string& word ) {
			for( const char* prefix : { "p2sr_wait", "p2sr_expect", "p2sr_pass", "p2sr_fail" } ) {
				if( word.rfind( prefix, 0 ) == 0 )
					return true;
			}
			return false;
		}

		bool whole_number( const std::string& text, std::int32_t& value ) {
			return parse_whole( text.c_str( ), value ) && value >= 0;
		}
	}

	bool parse_test_script( const std::string& text, std::vector< test_step_t >& steps, std::string& error ) {
		steps.clear( );
		std::istringstream stream( text );
		std::string        raw;
		std::size_t        number = 0;
		while( std::getline( stream, raw ) ) {
			++number;
			std::string       line    = raw;
			const std::size_t comment = line.find( "//" );
			if( comment != std::string::npos )
				line.erase( comment );
			line = trim( line );
			if( line.empty( ) )
				continue;

			test_step_t step{ };
			step.m_line = number;
			std::string word, rest;
			split_word( line, word, rest );
			const std::string where = "line " + std::to_string( number ) + ": ";

			if( word == "p2sr_wait" ) {
				step.m_kind = test_step_kind_t::wait_frames;
				if( !whole_number( rest, step.m_number ) ) {
					error = where + "p2sr_wait needs a number of frames";
					return false;
				}
			} else if( word == "p2sr_wait_seconds" ) {
				step.m_kind    = test_step_kind_t::wait_seconds;
				step.m_seconds = std::strtof( rest.c_str( ), nullptr );
				if( !( step.m_seconds > 0.0f ) ) {
					error = where + "p2sr_wait_seconds needs a positive number of seconds";
					return false;
				}
			} else if( word == "p2sr_wait_event" ) {
				step.m_kind = test_step_kind_t::wait_event;
				std::string name, seconds;
				split_word( rest, name, seconds );
				if( !event_by_name( name, step.m_number ) ) {
					error = where + "unknown event \"" + name + "\"";
					return false;
				}
				step.m_text    = name;
				step.m_seconds = seconds.empty( ) ? 60.0f : std::strtof( seconds.c_str( ), nullptr );
				if( !( step.m_seconds > 0.0f ) ) {
					error = where + "the time limit must be a positive number of seconds";
					return false;
				}
			} else if( word == "p2sr_expect_state" ) {
				step.m_kind = test_step_kind_t::expect_state;
				split_word( rest, step.m_text, step.m_value );
				if( step.m_text != "map" && step.m_text != "challenge_mode" && step.m_text != "loading" &&
				    step.m_text != "demo_playback" && step.m_text != "coop_role" && step.m_text != "partner" ) {
					error =
					    where +
					    "p2sr_expect_state checks map, challenge_mode, loading, demo_playback, coop_role or partner";
					return false;
				}
			} else if( word == "p2sr_pass" ) {
				step.m_kind = test_step_kind_t::pass;
			} else if( word == "p2sr_fail" ) {
				step.m_kind = test_step_kind_t::fail;
				step.m_text = rest.empty( ) ? "the script failed" : rest;
			} else if( looks_like_step( word ) ) {
				// a misspelt step would otherwise go to the console and the
				// test would carry on without it.
				error = where + "unknown test command \"" + word + "\"";
				return false;
			} else {
				step.m_kind = test_step_kind_t::command;
				step.m_text = line;
			}
			steps.push_back( std::move( step ) );
		}

		return true;
	}

	TestMode::~TestMode( ) {
		remove( );
	}

	bool TestMode::install( Events& events, const char* script_path, log_fn_t log, command_fn_t run_command ) {
		std::string text;
		if( !read_file( script_path ? script_path : "", text ) ) {
			if( log )
				log( ( std::string( "[p2sr] test FAIL: can't read the script " ) + ( script_path ? script_path : "" ) )
				         .c_str( ) );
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
			if( m_log )
				m_log( ( "[p2sr] test FAIL: " + error ).c_str( ) );
			return false;
		}

		// a test copy never takes the mouse, whatever the script does.
		test_step_t mouse{ };
		mouse.m_kind = test_step_kind_t::command;
		mouse.m_text = "cl_mouseenable 0";
		m_steps.insert( m_steps.begin( ), mouse );

		m_events = &events;
		// the script runs from these; a full listener table would leave it
		// waiting forever, so a listener that can't be added fails the test.
		bool listening = true;
		listening      = events.add_listener< frame_event_t >( &on_frame, this ) && listening;
		listening = events.add_listener< map_loaded_event_t >( &on_event< map_loaded_event_t >, this ) && listening;
		listening = events.add_listener< level_start_event_t >( &on_event< level_start_event_t >, this ) && listening;
		listening = events.add_listener< level_end_event_t >( &on_event< level_end_event_t >, this ) && listening;
		listening = events.add_listener< cm_timer_start_event_t >( &on_event< cm_timer_start_event_t >, this ) &&
		            listening;
		listening = events.add_listener< cm_timer_stop_event_t >( &on_event< cm_timer_stop_event_t >, this ) &&
		            listening;
		listening = events.add_listener< player_spawn_event_t >( &on_event< player_spawn_event_t >, this ) && listening;
		listening = events.add_listener< crouch_fly_event_t >( &on_event< crouch_fly_event_t >, this ) && listening;
		listening = events.add_listener< restart_event_t >( &on_event< restart_event_t >, this ) && listening;
		listening = events.add_listener< demo_start_event_t >( &on_event< demo_start_event_t >, this ) && listening;
		listening = events.add_listener< demo_stop_event_t >( &on_event< demo_stop_event_t >, this ) && listening;
		listening = events.add_listener< mode_changed_event_t >( &on_event< mode_changed_event_t >, this ) && listening;
		listening = events.add_listener< entity_input_event_t >( &on_event< entity_input_event_t >, this ) && listening;
		listening = events.add_listener< portal_placed_event_t >( &on_event< portal_placed_event_t >, this ) &&
		            listening;
		listening = events.add_listener< cm_flags_event_t >( &on_event< cm_flags_event_t >, this ) && listening;
		listening = events.add_listener< coop_level_resume_event_t >( &on_event< coop_level_resume_event_t >, this ) &&
		            listening;
		listening = events.add_listener< coop_level_transition_event_t >( &on_event< coop_level_transition_event_t >,
		                                                                  this ) &&
		            listening;
		if( !listening ) {
			events.remove_listeners( this );
			m_events = nullptr;
			if( m_log )
				m_log( "[p2sr] test FAIL: no room for the test's event listeners" );
			return false;
		}

		m_next     = 0;
		m_started  = std::chrono::steady_clock::now( );
		m_finished = false;
		m_passed   = false;
		m_waiting  = false;
		m_fired.fill( 0 );
		m_used.fill( 0 );
		if( m_log )
			m_log( ( "[p2sr] test: " + std::to_string( m_steps.size( ) ) + " steps" ).c_str( ) );
		return true;
	}

	void TestMode::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );
		m_events = nullptr;
	}

	template < typename event_payload_t >
	void TestMode::on_event( void* context, const event_payload_t& ) {
		++static_cast< TestMode* >( context )->m_fired[ static_cast< std::size_t >( event_payload_t::type ) ];
	}

	void TestMode::on_frame( void* context, const frame_event_t& event ) {
		static_cast< TestMode* >( context )->step( *event.m_state );
	}

	void TestMode::finish( bool passed, const std::string& message ) {
		if( m_finished )
			return;
		m_finished = true;
		m_passed   = passed;
		if( m_log )
			m_log( ( std::string( passed ? "[p2sr] test PASS" : "[p2sr] test FAIL: " ) + message ).c_str( ) );
		if( m_run_command )
			m_run_command( "quit" );
	}

	void TestMode::step( const game_state_t& state ) {
		if( m_finished )
			return;

		const auto  now     = std::chrono::steady_clock::now( );
		const float elapsed = std::chrono::duration< float >( now - m_started ).count( );
		if( elapsed > default_timeout_seconds ) {
			finish( false, "the whole test took longer than " +
			                   std::to_string( static_cast< int >( default_timeout_seconds ) ) + " seconds" );
			return;
		}

		// run steps until one has to wait for a later frame.
		while( m_next < m_steps.size( ) ) {
			const test_step_t& step  = m_steps[ m_next ];
			const std::string  where = "line " + std::to_string( step.m_line ) + ": ";
			switch( step.m_kind ) {
			case test_step_kind_t::command:
				if( m_log )
					m_log( ( "[p2sr] test: " + step.m_text ).c_str( ) );
				if( !m_run_command || !m_run_command( step.m_text.c_str( ) ) ) {
					finish( false, where + "the engine couldn't run \"" + step.m_text + "\"" );
					return;
				}
				++m_next;
				// what fired before the command doesn't count for the waits after it.
				m_used = m_fired;
				// a command takes effect on later frames.
				return;

			case test_step_kind_t::wait_frames:
				if( !m_waiting ) {
					m_waiting     = true;
					m_frames_left = step.m_number;
				}
				if( m_frames_left-- > 0 )
					return;
				m_waiting = false;
				++m_next;
				break;

			case test_step_kind_t::wait_seconds:
				if( !m_waiting ) {
					m_waiting      = true;
					m_step_started = now;
				}
				if( std::chrono::duration< float >( now - m_step_started ).count( ) < step.m_seconds )
					return;
				m_waiting = false;
				++m_next;
				break;

			case test_step_kind_t::wait_event:
				if( !m_waiting ) {
					m_waiting      = true;
					m_step_started = now;
				}
				if( m_used[ static_cast< std::size_t >( step.m_number ) ] ==
				    m_fired[ static_cast< std::size_t >( step.m_number ) ] ) {
					if( std::chrono::duration< float >( now - m_step_started ).count( ) > step.m_seconds )
						finish( false, where + step.m_text + " didn't fire within " +
						                   std::to_string( static_cast< int >( step.m_seconds ) ) + " seconds" );
					return;
				}
				++m_used[ static_cast< std::size_t >( step.m_number ) ];
				if( m_log )
					m_log( ( "[p2sr] test: saw " + step.m_text ).c_str( ) );
				m_waiting = false;
				++m_next;
				break;

			case test_step_kind_t::expect_state: {
				std::string actual;
				if( step.m_text == "map" )
					actual = state.m_map;
				else if( step.m_text == "challenge_mode" )
					actual = state.m_challenge_mode ? "1" : "0";
				else if( step.m_text == "demo_playback" )
					actual = state.m_demo_playback ? "1" : "0";
				else if( step.m_text == "coop_role" && state.m_coop_role == coop_role_t::host )
					actual = "host";
				else if( step.m_text == "coop_role" && state.m_coop_role == coop_role_t::guest )
					actual = "guest";
				else if( step.m_text == "coop_role" )
					actual = "none";
				else if( step.m_text == "partner" )
					actual = state.m_partner.m_known ? "1" : "0";
				else
					actual = state.m_loading ? "1" : "0";
				if( actual != step.m_value ) {
					finish( false, where + step.m_text + " is \"" + actual + "\", expected \"" + step.m_value + "\"" );
					return;
				}
				++m_next;
				break;
			}

			case test_step_kind_t::pass:
				finish( true, "" );
				return;

			case test_step_kind_t::fail:
				finish( false, where + step.m_text );
				return;
			}
		}

		finish( true, "" );
	}
}
