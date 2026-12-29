#include "bridge/script_compiler.h"
#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/script_inputs.h"
#include "demos/stamp_summary.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// the texts the game gives its script machines to compile: the hooks that hear of them, on a machine of the test's own, and
// what a demo says of them.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;

		using lines_t = std::vector< std::string >;

		bool same( const char* what, const lines_t& found, const lines_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& line : found )
				std::printf( "    %s\n", line.c_str( ) );

			return false;
		}

		// -- the hooks --

		// the public SDK's classes, methods in its order: each OS' compiler gives them the places the game's have.
		class script_machine_t {
		public:
			explicit script_machine_t( const char* language ) : m_language{ language } {
			}

			virtual bool        Init( ) { return true; }
			virtual void        Shutdown( ) {}
			virtual bool        ConnectDebugger( ) { return false; }
			virtual void        DisconnectDebugger( ) {}
			virtual int         GetLanguage( ) { return sdk::SL_SQUIRREL; }
			virtual const char* GetLanguageName( ) { return m_language; }
			virtual void        AddSearchPath( const char* ) {}
			virtual bool        Frame( float ) { return false; }

			virtual int Run( const char* script, bool ) {
				m_calls.push_back( std::string{ "run " } + script );
				return sdk::SCRIPT_DONE;
			}

			// refuses a text that isn't one, as the compiler does.
			virtual sdk::HSCRIPT CompileScript( const char* script, const char* id ) {
				m_calls.push_back( std::string{ "compile " } + ( id ? id : "" ) );
				return std::string{ "broken(" } == script ? nullptr : reinterpret_cast< sdk::HSCRIPT >( this );
			}

			virtual void ReleaseScript( sdk::HSCRIPT ) {}
			virtual int  Run( sdk::HSCRIPT, sdk::HSCRIPT, bool ) { return sdk::SCRIPT_ERROR; }
			virtual int  Run( sdk::HSCRIPT, bool ) { return sdk::SCRIPT_ERROR; }

			const char* m_language;
			lines_t     m_calls;
		};

		class script_manager_t {
		public:
			virtual bool  Connect( void* ) { return true; }
			virtual void  Disconnect( ) {}
			virtual void* QueryInterface( const char* ) { return nullptr; }
			virtual int   Init( ) { return 1; }
			virtual void  Shutdown( ) {}
			virtual void* GetDependencies( ) { return nullptr; }
			virtual int   GetTier( ) { return 0; }
			virtual void  Reconnect( void*, const char* ) {}

			virtual script_machine_t* CreateVM( int ) { return m_next; }
			virtual void              DestroyVM( script_machine_t* ) { ++m_destroyed; }

			script_machine_t* m_next{ };
			int               m_destroyed{ };
		};

		// what the listener is told, a line each.
		struct heard_t {
			static void made( void* context, const void*, const char* owner ) {
				static_cast< heard_t* >( context )->m_lines.push_back( std::string{ "made for " } + owner );
			}

			static void gone( void* context, const void* ) {
				static_cast< heard_t* >( context )->m_lines.push_back( "gone" );
			}

			static void input( void* context, const void*, const char* name, const char* text ) {
				static_cast< heard_t* >( context )->m_lines.push_back( std::string{ name } + ": " + text );
			}

			ScriptCompiler::listener_t listener( ) {
				return { &made, &gone, &input, this };
			}

			lines_t m_lines;
		};

		// through a volatile pointer: the compiler knows what a new object's method table holds, and wouldn't read it again
		// once a hook has changed it. the fence keeps the read after the constructor's write.
		template < typename interface_t, typename object_t >
		interface_t* as( object_t& object ) {
			object_t* volatile hidden = &object;
			std::atomic_signal_fence( std::memory_order_seq_cst );

			return reinterpret_cast< interface_t* >( hidden );
		}

		// a machine the client made: the listener hears of every text before the compiler does, also of one it refuses, and
		// the game gets the compiler's own answers.
		bool test_script_hooks( ) {
			script_machine_t machine{ "Squirrel" };
			script_manager_t manager;
			manager.m_next = &machine;

			heard_t        heard;
			ScriptCompiler compiler;
			compiler.listen( heard.listener( ) );

			sdk::IScriptManager* const game = as< sdk::IScriptManager >( manager );
			sdk::IScriptVM* const      vm   = as< sdk::IScriptVM >( machine );

			// nothing is heard of before the first machine.
			if( !compiler.install( game, Module::containing( ( &game->CreateVM ).m_slot ) ) || !compiler.problem( ) )
				return false;

			// the game's calls.
			const bool made     = game->CreateVM( sdk::SL_SQUIRREL ) == vm && !compiler.problem( );
			const bool compiled = vm->CompileScript( "good( )", "glados.nut" ) != nullptr;
			const bool refused  = vm->CompileScript( "broken(", nullptr ) == nullptr;
			const bool ran      = vm->Run( "now( )", true ) == sdk::SCRIPT_DONE;

			game->DestroyVM( vm );
			compiler.remove( );

			// taken out: nobody hears of it.
			vm->CompileScript( "later( )", "later.nut" );

			return made && compiled && refused && ran && manager.m_destroyed == 1 && compiler.problem( ) &&
			       same( "heard", heard.m_lines,
			             { "made for other", "glados.nut: good( )", ": broken(", ": now( )", "gone" } ) &&
			       same( "called", machine.m_calls,
			             { "compile glados.nut", "compile ", "run now( )", "compile later.nut" } );
		}

		// without the manager, or with another language's machine, nothing is hooked and there is a reason.
		bool test_script_hooks_missing( ) {
			ScriptCompiler compiler;

			if( compiler.install( nullptr, { } ) || !compiler.problem( ) )
				return false;

			script_machine_t machine{ "GameMonkey" };
			script_manager_t manager;
			manager.m_next = &machine;

			heard_t heard;
			compiler.listen( heard.listener( ) );

			sdk::IScriptManager* const game = as< sdk::IScriptManager >( manager );

			if( !compiler.install( game, Module::containing( ( &game->CreateVM ).m_slot ) ) )
				return false;

			game->CreateVM( sdk::SL_GAMEMONKEY );
			const bool problem = compiler.problem( ) != nullptr;

			as< sdk::IScriptVM >( machine )->CompileScript( "x", "x.nut" );
			compiler.remove( );

			return problem && same( "heard", heard.m_lines, { "made for other" } );
		}

		// -- in a demo --

		const char* g_script_problem{ };  // what the stamps are told

		// stamps with two script machines.
		struct scripted_t {
			scripted_t( ) {
				g_stamp_clock = 1700000000000;

				demos::stamps_sources_t sources = stamp_sources( m_events, m_sink );
				sources.m_unix_milliseconds     = []( ) { return g_stamp_clock; };
				sources.m_scripts_problem       = []( void* ) { return g_script_problem; };

				m_installed = m_stamps.install( sources );
				m_stamps.flush_hashes( );
				m_sink.m_tick = 2;
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 1, 0.01f, &m_game } );
			}

			// the file closes; what p2sr_demo_verify prints of the scripts and of anything missing.
			lines_t close( bool continues ) {
				const std::string path = m_folder.file( "demo.dem" );
				m_sink.close( path, continues );
				m_stamps.flush_hashes( );

				stamp::report_t report;
				lines_t         lines, wanted;

				if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
					return { "the demo doesn't read" };

				m_history = stamp::history( report );
				demos::print_report( report, &collect_line, &lines );

				for( const std::string& line : lines ) {
					if( line.find( "compile input" ) != std::string::npos || line.find( "script messages" ) != std::string::npos )
						wanted.push_back( line );
				}

				return wanted;
			}

			Events            m_events;
			FakeSink          m_sink;
			demos::DemoStamps m_stamps;
			game_state_t      m_game{ };
			TempFolder        m_folder{ "script_inputs" };
			stamp::history_t  m_history{ };  // of the last file
			bool              m_installed{ };
			int               m_server{ };  // their addresses are the machines
			int               m_client{ };
		};

		std::string hash_text( const std::string& text ) {
			Blake3 hash;
			hash.update( text.data( ), text.size( ) );

			return blake3_hex( hash.finish( ) );
		}

		// "<when>: compile input <which>: <name>, <size> bytes, BLAKE3 <hash>"
		std::string input_line( const char* when, const char* which, const char* name, const std::string& text ) {
			return std::string{ when } + ": compile input " + which + " = " + name + ", " + std::to_string( text.size( ) ) +
			       " bytes, BLAKE3 " + hash_text( text );
		}

		// two texts under one name, one before the demo's file and one while it records; an empty one, one without a name,
		// one named by a whole path, and the same again. then the level's machine goes and the next has its own.
		bool test_script_inputs( ) {
			scripted_t run;
			g_script_problem = nullptr;

			run.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			run.m_stamps.script_machine_made( &run.m_server, "server" );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "one" );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "one" );
			run.m_stamps.script_machine_made( &run.m_client, "client" );
			run.m_stamps.script_input( &run.m_client, "C:\\Users\\somebody\\mine.nut", "mine" );
			run.m_stamps.flush_hashes( );
			run.m_sink.open( );

			run.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 0 } );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "two" );
			run.m_stamps.script_input( &run.m_server, "", "print( 1 )" );
			run.m_stamps.script_input( &run.m_server, "empty.nut", "" );
			run.m_stamps.flush_hashes( );
			run.frame( );

			// the last one comes right before the level's end.
			run.m_stamps.script_input( &run.m_server, "last.nut", "last" );
			run.m_stamps.script_machine_gone( &run.m_server );
			const lines_t first = run.close( true );

			// the server's next machine; the client's is still the same.
			run.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			run.m_stamps.script_machine_made( &run.m_server, "server" );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "one" );
			run.m_sink.open( );
			const lines_t second = run.close( false );

			const char* const at_intro1 = "held, 2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1";
			const char* const at_intro2 = "held, 2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro2";

			return run.m_installed &&
			       same( "the first file", first,
			             {
			                 "scripts: observed, 7 compile inputs, 0 of them without a hash",
			                 input_line( at_intro1, "server 1, 1, loading", "glados.nut", "one" ),
			                 input_line( at_intro1, "server 1, 2, loading", "glados.nut", "one" ),
			                 input_line( at_intro1, "client 2, 1, loading", "mine.nut", "mine" ),
			                 input_line( at_intro1, "server 1, 3, in the level", "glados.nut", "two" ),
			                 input_line( at_intro1, "server 1, 4, in the level", "(no name)", "print( 1 )" ),
			                 std::string{ at_intro1 } +
			                     ": compile input server 1, 5, in the level = empty.nut, 0 bytes, an empty text",
			                 input_line( at_intro1, "server 1, 6, in the level", "last.nut", "last" ),
			             } ) &&
			       same( "the second file", second,
			             {
			                 "scripts: observed, 2 compile inputs, 0 of them without a hash",
			                 input_line( at_intro1, "client 2, 1, loading", "mine.nut", "mine" ),
			                 input_line( at_intro2, "server 3, 1, loading", "glados.nut", "one" ),
			             } );
		}

		// a script that changes and changes back: the way back is there too, as the demo's very last input.
		bool test_script_returns( ) {
			scripted_t run;
			g_script_problem = nullptr;

			run.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			run.m_stamps.script_machine_made( &run.m_server, "server" );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "one" );
			run.m_sink.open( );

			run.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 0 } );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "two" );
			run.m_stamps.script_input( &run.m_server, "glados.nut", "one" );
			const lines_t lines = run.close( false );

			const char* const at = "held, 2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1";

			return run.m_installed && run.m_history == stamp::history_t::complete &&
			       same( "the inputs", lines,
			             {
			                 "scripts: observed, 3 compile inputs, 0 of them without a hash",
			                 input_line( at, "server 1, 1, loading", "glados.nut", "one" ),
			                 input_line( at, "server 1, 2, in the level", "glados.nut", "two" ),
			                 input_line( at, "server 1, 3, in the level", "glados.nut", "one" ),
			             } );
		}

		// a machine that has all it may, and goes between two files: the next file says it when the machine was given one more
		// in between. a recording after that has nothing of it.
		bool loss_between_files( bool one_more ) {
			scripted_t run;
			g_script_problem = nullptr;

			run.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			run.m_stamps.script_machine_made( &run.m_server, "server" );
			run.m_sink.open( );

			for( std::size_t index = 0; index < demos::ScriptInputs::max_inputs; ++index )
				run.m_stamps.script_input( &run.m_server, std::to_string( index ).c_str( ), "x" );

			const std::size_t first = run.close( true ).size( );
			const bool        whole = run.m_history == stamp::history_t::complete;

			if( one_more )
				run.m_stamps.script_input( &run.m_server, "more.nut", "y" );

			run.m_stamps.script_machine_gone( &run.m_server );
			run.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			run.m_sink.open( );

			const std::string none = "scripts: observed, 0 compile inputs, 0 of them without a hash";
			lines_t           expected{ none };

			if( one_more ) {
				const std::string moment = "2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1";
				expected.push_back( "start, tick 2: dropped 1 script messages, sp_a1_intro1 to sp_a1_intro1 (more than the client "
				                    "keeps, " +
				                    moment + " to " + moment + ")" );
			}

			const bool second = same( "the second file", run.close( false ), expected ) &&
			                    run.m_history == ( one_more ? stamp::history_t::incomplete : stamp::history_t::complete );

			run.m_sink.open( );

			return run.m_installed && first == demos::ScriptInputs::max_inputs + 1 && whole && second &&
			       same( "another recording", run.close( false ), { none } ) &&
			       run.m_history == stamp::history_t::complete;
		}

		bool test_script_loss_between_files( ) {
			return loss_between_files( true ) && loss_between_files( false );
		}

		// a text that is too large isn't hashed, and past the most of a machine the demo says how many there were.
		bool test_script_limits( ) {
			demos::ScriptInputs inputs;
			inputs.start( );
			inputs.add_machine( &inputs, "server" );

			const std::string large( demos::ScriptInputs::max_bytes + 1, ' ' );
			inputs.add( &inputs, "large.nut", large.c_str( ), { } );

			for( std::size_t index = 0; index < demos::ScriptInputs::max_inputs + 4; ++index )
				inputs.add( &inputs, std::to_string( index ).c_str( ), "x", { } );

			inputs.flush( );
			inputs.rewind( );

			// each one that was kept, in order.
			stamp::script_t script;
			stamp::moment_t moment{ };
			std::size_t     kept     = 0;
			std::uint32_t   last     = 0;
			bool            in_order = true;
			std::string     problem;

			while( inputs.next( script, moment ) ) {
				problem  = kept++ == 0 ? script.m_problem : problem;
				in_order = in_order && script.m_number > last;
				last     = script.m_number;
			}

			// how many weren't is told once per file.
			const std::uint32_t dropped = inputs.take_dropped( ), again = inputs.take_dropped( );
			inputs.rewind( );
			const std::uint32_t next_file = inputs.take_dropped( );
			inputs.stop( );

			const bool passed = kept == demos::ScriptInputs::max_inputs && in_order &&
			                    problem == "NOT HASHED, larger than 8 MB" && dropped == 5 && again == 0 && next_file == 5;

			if( !passed )
				std::printf( "  kept=%u in_order=%d problem=%s dropped=%u, %u, %u\n", static_cast< unsigned >( kept ), in_order,
				             problem.c_str( ), dropped, again, next_file );

			return passed;
		}

		// nobody hears of the scripts: the demo says so, and why.
		bool test_scripts_unobserved( ) {
			scripted_t run;
			g_script_problem = "the game's script compiler couldn't be hooked";
			run.m_sink.open( );
			g_script_problem = nullptr;

			const std::string path = run.m_folder.file( "demo.dem" );
			run.close( false );

			stamp::report_t report;

			return stamp::read_file( path, report ) &&
			       stamp::scripts_text( report ) == "NOT OBSERVED, the game's script compiler couldn't be hooked";
		}

		constexpr test_t tests[]{
		    { "script inputs hooks", test_script_hooks },
		    { "script inputs hooks missing", test_script_hooks_missing },
		    { "script inputs in demos", test_script_inputs },
		    { "script inputs returns", test_script_returns },
		    { "script inputs limits", test_script_limits },
		    { "script inputs loss between files", test_script_loss_between_files },
		    { "script inputs not observed", test_scripts_unobserved },
		};
	}

	// tests of what a demo says of the scripts go here, in this file only.
	const add_tests_t add{ tests };
}
