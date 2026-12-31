#include "bridge/command_watch.h"
#include "bridge/key_releases.h"
#include "demo_support.h"
#include "demos/buttons_down.h"
#include "demos/demo_commands.h"
#include "demos/demo_stamps.h"
#include "demos/recorded_commands.h"
#include "demos/stamp_summary.h"
#include "events.h"
#include "fake_object.h"
#include "game_options/held_keys.h"
#include "inputsystem/button_code.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

// what the player and the client did, in a demo: a console of the test's own, watched as the game's is, and the demos
// read back.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;
		using texts_t   = std::vector< std::string >;

		using sdk::KEY_F;
		using sdk::KEY_W;
		using sdk::MOUSE_LEFT;

		// -- a console, and the demos of its game --

		class RecordedConsole;
		RecordedConsole* g_console{ };  // the one there is: the client's hook on the recorder is one for the program

		class RecordedConsole {
		public:
			RecordedConsole( ) {
				g_console = this;
				add_game_commands( );

				recorder_table[ 8 ] = reinterpret_cast< void* >( &record_command );
				cvar_table[ 13 ]    = reinterpret_cast< void* >( &find_base );
				cvar_table[ 15 ]    = reinterpret_cast< void* >( &find_variable );

				// the watch hears of what the console tells the recorder.
				m_watch.install( recorder( ), cvar( ), Module::containing( recorder_table ) );
				m_watch.set_alias_value( &alias_value, this );
				m_watch.listen( &command_seen, this );

				// the demos.
				demos::stamps_sources_t sources = stamp_sources( m_events, m_sink );
				sources.m_command_sight         = &command_sight;
				m_stamps.install( sources );
				m_stamps.flush_hashes( );

				m_game.m_interval_per_tick = 1.0f / 60.0f;
				frame( );
			}

			~RecordedConsole( ) {
				m_watch.remove( );
				m_stamps.remove( );
				g_console = nullptr;
			}

			RecordedConsole( const RecordedConsole& )            = delete;
			RecordedConsole& operator=( const RecordedConsole& ) = delete;

			// -- the level --

			// a level begins to load.
			void load( const char* map ) {
				copy_text( m_game.m_map, map );
				m_game.m_loading = true;
				m_game.m_tick    = 0;
				m_events.dispatch( map_loaded_event_t{ map } );
				frame( );
			}

			// the engine opens a file, and the level is played.
			void open( ) {
				m_game.m_loading = false;
				m_sink.m_takes   = true;
				m_sink.open( );
			}

			void end_level( ) {
				m_events.dispatch( level_end_event_t{ m_game.m_map, m_game.m_tick } );
			}

			// a frame of a tick: what the client asked for runs first.
			void frame( ) {
				for( const std::string& line : std::exchange( m_waiting, { } ) ) {
					for( const std::string& command : commands_of( line ) )
						run( command );
				}

				m_sink.m_tick = ++m_game.m_tick;
				m_events.dispatch( frame_event_t{ ++m_frames, 1.0f / 60.0f, &m_game } );
				m_watch.next_frame( );
				m_keys.clear( );
			}

			stamp::report_t close( bool continues = false ) {
				const std::string path = m_folder.file( "demo.dem" );
				stamp::report_t   report;

				m_sink.close( path, continues );
				m_file         = m_sink.m_bytes;
				m_sink.m_takes = false;
				m_stamps.flush_hashes( );

				if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
					std::printf( "  the demo isn't valid\n" );

				return report;
			}

			// -- the console --

			// as the game runs a command: it takes effect, then the recorder gets it. one the game doesn't know is told
			// to nobody but the watch.
			void run( const std::string& command ) {
				const std::size_t space = std::min( command.find( ' ' ), command.size( ) );
				known_t* const    known = find( command.substr( 0, space ).c_str( ) );

				if( known && known->m_is_variable && space < command.size( ) )
					known->set( command.substr( space + 1 ) );

				if( !known )
					m_watch.tell( command.c_str( ), false );
				else if( ( known->m_variable.m_nFlags & sdk::FCVAR_DONTRECORD ) == 0 )
					recorder( )->RecordCommand( command.c_str( ) );
			}

			void refuse( const char* command ) {
				m_watch.tell( command, false );
			}

			// the engine takes no message of the demo's.
			void refuse_writes( bool refuses ) {
				m_sink.m_refuses = refuses;
			}

			// the client asks for a line, which runs with the next frame.
			void ask( const command_asker_t& asker, const char* command ) {
				const CommandWatch::SourceScope from{ m_watch, asker };
				queue( this, command );
			}

			// -- the keys --

			// the game gives the console all of the bind, with the key's code after it when it begins with a '+'. that
			// one is a '-' as the key goes up, and the others stay.
			void key( std::int32_t code, bool pressed ) {
				std::string bind   = m_binds[ code ];
				const bool  button = bind[ 0 ] == '+';
				m_keys.push_back( { code, pressed } );

				if( button )
					bind += " " + std::to_string( code );

				if( !pressed )
					bind = button ? "-" + bind.substr( 1 ) : "";

				for( const std::string& command : commands_of( bind ) ) {
					const auto alias = m_aliases.find( command );
					run( command );

					// the console gets an alias, then what it stands for.
					if( alias != m_aliases.end( ) )
						run( alias->second );
				}

				if( !pressed )
					release( code );
			}

			// and the client lets go of the rest.
			void release( std::int32_t code ) {
				game_options::held_sources_t sources{ };
				sources.m_context = this;
				sources.m_binding = &binding;
				sources.m_command = &queue;

				const CommandWatch::SourceScope from{ m_watch, { command_origin_t::release, code } };
				game_options::release_key( sources, code );
			}

			void add_variable( const char* name, const char* value, int flags = 0 ) {
				known_t& known      = m_known.emplace_back( name, flags );
				known.m_is_variable = true;
				known.set( value );
			}

			void add_command( const char* name, int flags = 0 ) {
				m_known.emplace_back( name, flags );
			}

			std::map< std::int32_t, std::string > m_binds;
			std::map< std::string, std::string >  m_aliases;
			CommandWatch                          m_watch;
			demos::DemoStamps                     m_stamps;
			std::vector< std::uint8_t >           m_file;  // the last demo's bytes

		private:
			// each command of a console line: "a; b".
			static texts_t commands_of( std::string_view line ) {
				texts_t found;

				while( !line.empty( ) ) {
					const std::size_t end = std::min( line.find( ';' ), line.size( ) );
					found.emplace_back( trimmed( line.substr( 0, end ) ) );
					line.remove_prefix( std::min( end + 1, line.size( ) ) );
				}

				return found;
			}

			// a command or a variable of the game's.
			struct known_t {
				known_t( const char* name, int flags )
				    : m_variable{ { name, "", flags }, nullptr, nullptr, nullptr, nullptr, 0, 0.0f, 0 } {
				}

				void set( const std::string& value ) {
					m_value                = value;
					m_variable.m_pszString = m_value.data( );
				}

				std::string m_value;
				sdk::ConVar m_variable;
				bool        m_is_variable{ };
			};

			void add_game_commands( ) {
				add_variable( "sv_accelerate", "10", sdk::FCVAR_CHEAT );
				add_variable( "cl_fov", "90" );
				add_variable( "name", "hero" );
				add_variable( "sv_password", "", sdk::FCVAR_PROTECTED );
				add_variable( "sv_secret", "", sdk::FCVAR_DONTRECORD );

				for( const char* const name : { "save", "bind", "say", "say_team", "connect", "rcon", "p2sr_chat", "slot1" } )
					add_command( name );

				for( const char* const name : { "+forward", "-forward", "+back", "-back", "+jump", "-jump", "+attack",
				                                "-attack", "+remote_view", "-remote_view" } )
					add_command( name );

				add_command( "noclip", sdk::FCVAR_CHEAT );
				add_command( "script", sdk::FCVAR_CHEAT );
				add_command( "impulse_dev", sdk::FCVAR_DEVELOPMENTONLY );
			}

			known_t* find( const char* name ) {
				const auto found = std::find_if( m_known.begin( ), m_known.end( ), [ name ]( const known_t& known ) {
					return std::string_view{ known.m_variable.m_pszName } == name;
				} );

				return found == m_known.end( ) ? nullptr : &*found;
			}

			// -- as the client does it --

			static bool queue( void* context, const char* command ) {
				auto& self = *static_cast< RecordedConsole* >( context );
				CommandWatch::asked( command );
				self.m_waiting.push_back( command );

				return true;
			}

			static const char* binding( void* context, std::int32_t code ) {
				return static_cast< RecordedConsole* >( context )->m_binds[ code ].c_str( );
			}

			static void command_seen( void* context, const seen_command_t& command ) {
				auto&          self = *static_cast< RecordedConsole* >( context );
				seen_command_t seen = command;

				for( const auto& [ code, pressed ] : self.m_keys ) {
					const char* const bind = self.m_binds[ code ].c_str( );

					if( seen.m_source.m_origin == command_origin_t::unknown &&
					    game_options::key_runs( bind, pressed, code, seen.m_text, &alias_value, context ) )
						seen.m_source = { command_origin_t::key, code };
				}

				self.m_stamps.command_seen( seen, seen.m_ran ? nullptr : stamp::refusal_text( seen.m_flags, false, false ) );
			}

			static void command_sight( void*, const char*& problem, const char*& refusals_problem ) {
				problem          = g_console->m_watch.problem( );
				refusals_problem = nullptr;
			}

			static const char* alias_value( void* context, std::string_view name ) {
				const auto& aliases = static_cast< RecordedConsole* >( context )->m_aliases;
				const auto  found   = aliases.find( std::string{ name } );

				return found == aliases.end( ) ? nullptr : found->second.c_str( );
			}

			// -- the game's objects --

			// a recording demo gets the command as a frame of its own.
			static void __fastcall record_command( void*, __edx, const char* command ) {
				FakeSink& sink = g_console->m_sink;

				if( !g_console->m_stamps.recording( ) || !sink.m_takes )
					return;

				const std::size_t size = std::strlen( command ) + 1;
				add_frame( sink.m_bytes, sdk::dem_consolecmd, sink.m_tick );
				add_int( sink.m_bytes, static_cast< std::int32_t >( size ) );
				sink.m_bytes.insert( sink.m_bytes.end( ), command, command + size );
			}

			static void* __fastcall find_base( void*, __edx, const char* name ) {
				known_t* const known = g_console->find( name );
				return known ? &known->m_variable : nullptr;
			}

			static void* __fastcall find_variable( void*, __edx, const char* name ) {
				known_t* const known = g_console->find( name );
				return known && known->m_is_variable ? &known->m_variable : nullptr;
			}

			sdk::CDemoRecorder* recorder( ) {
				return reinterpret_cast< sdk::CDemoRecorder* >( &m_recorder_object );
			}

			sdk::ICvar* cvar( ) {
				return reinterpret_cast< sdk::ICvar* >( &m_cvar_object );
			}

			// in the test's own module, as the game's are in the engine's.
			static inline void* recorder_table[ 16 ]{ };
			static inline void* cvar_table[ 32 ]{ };

			void** m_recorder_object{ hidden_table( recorder_table ) };
			void** m_cvar_object{ hidden_table( cvar_table ) };

			struct key_event_t {
				std::int32_t m_code;
				bool         m_pressed;
			};

			std::deque< known_t >      m_known;
			std::vector< std::string > m_waiting;  // asked for, and not run yet
			std::vector< key_event_t > m_keys;     // of this frame
			game_state_t               m_game{ };
			std::uint64_t              m_frames{ };
			Events                     m_events;
			FakeSink                   m_sink;
			TempFolder                 m_folder{ "input_history" };
		};

		// -- reading a demo --

		// the messages of these types in the file's order, as "<name> <value>". one from before the file has "before: ".
		texts_t told( const stamp::report_t& report, std::initializer_list< stamp::message_t > types ) {
			texts_t found;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( std::find( types.begin( ), types.end( ), entry.m_type ) != types.end( ) )
					found.push_back( ( entry.m_before ? "before: " : "" ) + entry.m_name + " " + entry.m_value );
			}

			return found;
		}

		texts_t commands( const stamp::report_t& report ) {
			return told( report, { stamp::message_command } );
		}

		bool same( const char* what, const texts_t& found, const texts_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& text : found )
				std::printf( "    %s\n", text.c_str( ) );

			return false;
		}

		bool same( const char* what, const std::string& found, const std::string& expected ) {
			return same( what, texts_t{ found }, texts_t{ expected } );
		}

		// where the first message of the type is among all.
		std::size_t first_of( const stamp::report_t& report, stamp::message_t type ) {
			const auto found = std::find_if( report.m_entries.begin( ), report.m_entries.end( ),
			                                 [ type ]( const stamp::entry_t& entry ) { return entry.m_type == type; } );

			return static_cast< std::size_t >( found - report.m_entries.begin( ) );
		}

		// -- before a recording --

		// a value that was another one while the level was set up, and is back at its default as the file opens, in the
		// order it was done and before what the file starts with.
		bool test_setup_before_recording( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.run( "sv_accelerate 5" );
			console.run( "save before_run" );
			console.refuse( "noclip" );
			console.refuse( "impulse_dev" );
			console.run( "sv_secret on" );
			console.run( "sv_accelerate 10.0" );
			console.run( "sv_accelerate" );
			console.frame( );
			console.open( );
			const stamp::report_t report = console.close( );

			const std::string from = " from the game's console, a script or the game: ";
			const texts_t     expected{
                "before: command sv_accelerate 5" + from + "applied, now 5",
                "before: command save before_run" + from + "asked",
                "before: command noclip" + from + "blocked (a cheat, and sv_cheats is 0)",
                "before: command impulse_dev" + from + "blocked (the game doesn't offer it)",
                "before: command sv_accelerate 10.0" + from + "applied, now 10.0",
            };

			return same( "commands", commands( report ), expected ) &&
			       first_of( report, stamp::message_history_start ) < first_of( report, stamp::message_command ) &&
			       first_of( report, stamp::message_command ) < first_of( report, stamp::message_timestamp );
		}

		// nobody touched anything: a demo tells that from a value that was put back.
		bool test_untouched_level( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.open( );
			const stamp::report_t report = console.close( );

			return same( "commands", commands( report ), { } ) &&
			       same( "history", told( report, { stamp::message_history_start } ),
			             { "before: history begins as the game left the menu, buttons held: none" } ) &&
			       same( "sight", stamp::commands_text( report ), "seen, with the refused ones; 0 commands" );
		}

		// what was done in the level before is that level's. one recording after another in a level has all of the level.
		bool test_history_of_a_level( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.run( "sv_accelerate 5" );
			console.end_level( );
			console.load( "sp_a1_intro4" );
			console.run( "cl_fov 100" );
			console.open( );
			console.run( "slot1" );
			const stamp::report_t first = console.close( );

			console.open( );
			const stamp::report_t second = console.close( );

			const std::string from = " from the game's console, a script or the game: ";

			return same( "first", commands( first ),
			             { "before: command cl_fov 100" + from + "applied, now 100", "command slot1" + from + "asked" } ) &&
			       same( "second", commands( second ),
			             { "before: command cl_fov 100" + from + "applied, now 100",
			               "before: command slot1" + from + "asked" } ) &&
			       same( "its start", told( second, { stamp::message_history_start } ),
			             { "before: history begins as the level before it ended, buttons held: none" } );
		}

		bool history_is( const stamp::report_t& report, stamp::history_t expected, const char* summary ) {
			demos::stamp_summary_t shown;
			demos::summarize( report, shown, 1.0f / 60.0f );

			return stamp::history( report ) == expected && same( "the summary", shown.m_history, summary );
		}

		// as many as there is room for: nothing is missing.
		bool test_full_history( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );

			for( std::size_t index = 0; index < demos::HeldStamps::max_held; ++index )
				console.run( "slot1" );

			console.open( );
			const stamp::report_t report = console.close( );

			return commands( report ).size( ) == demos::HeldStamps::max_held &&
			       history_is( report, stamp::history_t::complete, "Complete" );
		}

		// more than there is room for is counted, and a long command is cut. the demo's history is incomplete then,
		// though its signature holds.
		bool test_bounds( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );

			for( std::size_t index = 0; index < demos::HeldStamps::max_held + 4; ++index )
				console.run( "slot1" );

			console.open( );
			console.run( "save " + std::string( 400, 'a' ) );
			const stamp::report_t report = console.close( );

			const texts_t     start = told( report, { stamp::message_history_start } );
			const texts_t     all   = commands( report );
			const std::string cut   = "command save " + std::string( 155, 'a' ) + "[cut here]";

			return start.size( ) == 1 && start[ 0 ].find( "no room for 4 action messages (" ) != std::string::npos &&
			       all.size( ) == demos::HeldStamps::max_held + 1 && starts_with( all.back( ), cut.c_str( ) ) &&
			       first_of( report, stamp::message_dropped ) == report.m_entries.size( ) && stamp::valid( report ) &&
			       history_is( report, stamp::history_t::incomplete, "Incomplete" );
		}

		// as many commands as there is room for before the recording, and three in it. the engine takes them, or nothing
		// until the last of them.
		stamp::report_t full_then_three( bool refused ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );

			for( std::size_t index = 0; index < demos::HeldStamps::max_held; ++index )
				console.run( "save " + std::to_string( index ) );

			console.refuse_writes( refused );
			console.open( );

			for( const char* const command : { "save a", "save b", "save c" } )
				console.run( command );

			console.refuse_writes( false );

			return console.close( );
		}

		// what came first stays in its order, and each one without room is counted once.
		bool test_bounds_refused( ) {
			const stamp::report_t taken = full_then_three( false ), refused = full_then_three( true );
			texts_t               expected = commands( taken );

			if( expected.size( ) != demos::HeldStamps::max_held + 3 )
				return false;

			expected.resize( demos::HeldStamps::max_held );
			const texts_t dropped = told( refused, { stamp::message_dropped } );

			return same( "refused", commands( refused ), expected ) && dropped.size( ) == 1 &&
			       dropped[ 0 ].find( "dropped 3 action messages" ) != std::string::npos &&
			       history_is( taken, stamp::history_t::complete, "Complete" ) &&
			       history_is( refused, stamp::history_t::incomplete, "Incomplete" );
		}

		// -- what a demo never has --

		// chat, sign-ins, paths, what others typed and what the game itself keeps out of demos, before a recording and in
		// one.
		bool test_private_input( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );

			for( const bool recording : { false, true } ) {
				if( recording )
					console.open( );

				// chat and the way to a server.
				console.run( "say PLACEHOLDER hello" );
				console.run( "say_team PLACEHOLDER" );
				console.run( "p2sr_chat PLACEHOLDER" );
				console.run( "connect PLACEHOLDER.example" );
				console.run( "rcon PLACEHOLDER" );
				console.run( "sv_password PLACEHOLDER" );
				console.run( "sv_secret PLACEHOLDER" );

				// what isn't a gameplay command's, or is private in one.
				console.run( "bind x \"say PLACEHOLDER\"" );
				console.run( "name PLACEHOLDER" );
				console.run( "script print( PLACEHOLDER )" );
				console.run( "save C:\\Users\\PLACEHOLDER\\x" );
				console.run( "save /home/PLACEHOLDER" );
				console.run( "PLACEHOLDER typed wrong" );
				console.ask( { command_origin_t::console }, "say PLACEHOLDER" );
				console.frame( );
			}

			const stamp::report_t report = console.close( );

			// the native frames are the game's own: only the client's messages count here.
			const auto holds = []( const stamp::entry_t& entry ) {
				return ( entry.m_name + entry.m_value ).find( "PLACEHOLDER" ) != std::string::npos;
			};

			texts_t names;

			for( const std::string& text : commands( report ) )
				names.push_back( text.substr( 0, text.find( " from " ) ) );

			return std::none_of( report.m_entries.begin( ), report.m_entries.end( ), holds ) &&
			       same( "by name", names,
			             { "before: command bind [the rest left out]", "before: command name [the rest left out]",
			               "before: command script [the rest left out]", "before: command save [the rest left out]",
			               "before: command save [the rest left out]", "command bind [the rest left out]",
			               "command name [the rest left out]", "command script [the rest left out]",
			               "command save [the rest left out]", "command save [the rest left out]" } );
		}

		// a key that switches a setting names it when it is a run's, and any other stays unnamed.
		bool test_setting_commands( ) {
			const auto text = []( const char* name, const char* arguments ) {
				return demos::recorded_text( name, arguments, 0 );
			};

			return text( "p2sr_toggle", "feature_viewsnaps" ) == "p2sr_toggle feature_viewsnaps" &&
			       text( "+p2sr_hold", "slow_walk 17" ) == "+p2sr_hold slow_walk 17" &&
			       text( "-p2sr_setting_second", "fps_max 60 300 17" ) == "-p2sr_setting_second fps_max 60 300 17" &&
			       text( "+p2sr_setting_second", "slow_walk_speed 84 30 17" ) ==
			           "+p2sr_setting_second slow_walk_speed 84 30 17" &&
			       text( "-p2sr_setting_second", "slow_walk_speed 84 30 17" ) ==
			           "-p2sr_setting_second slow_walk_speed 84 30 17" &&
			       text( "p2sr_setting_switch", "fullbright_brightness 0.05 1" ) ==
			           "p2sr_setting_switch fullbright_brightness 0.05 1" &&
			       text( "p2sr_setting_switch", "game_options.fov 90 110" ) ==
			           "p2sr_setting_switch game_options.fov 90 110" &&
			       text( "p2sr_toggle", "menu_music" ) == "p2sr_toggle [the rest left out]" &&
			       text( "+p2sr_setting_first", "volume 0.1 1 17" ) == "+p2sr_setting_first [the rest left out]" &&
			       text( "p2sr_toggle", "feature_x C:\\PLACEHOLDER" ) == "p2sr_toggle [the rest left out]";
		}

		// -- keys --

		// one button on a key, and two: the game lets go of the first one and presses the other again, which the client
		// then lets go of.
		bool test_two_buttons_on_a_key( ) {
			RecordedConsole console;
			console.m_binds = { { KEY_W, "+forward;+remote_view" }, { MOUSE_LEFT, "+attack" } };
			console.load( "sp_a1_intro3" );
			console.open( );

			for( const std::int32_t code : { MOUSE_LEFT, KEY_W } ) {
				console.key( code, true );
				console.frame( );
				console.key( code, false );
				console.frame( );
				console.frame( );
			}

			const stamp::report_t report = console.close( );

			return same( "commands", commands( report ),
			             { "command +attack 107 from key MOUSE1: asked", "command -attack 107 from key MOUSE1: asked",
			               "command +forward from key w: asked", "command +remote_view 33 from key w: asked",
			               "command -forward from key w: asked", "command +remote_view 33 from key w: asked",
			               "command -remote_view 33 from the client's release for key w: asked" } ) &&
			       same( "held", told( report, { stamp::message_buttons_held } ),
			             { "buttons held: none", "buttons held: none" } );
		}

		// the bind changes while the key is down: the game lets go of what it is now, and the first button stays.
		bool test_bind_changes_while_held( ) {
			RecordedConsole console;
			console.m_binds = { { KEY_W, "+forward" } };
			console.load( "sp_a1_intro3" );
			console.open( );
			console.key( KEY_W, true );
			console.frame( );
			console.m_binds[ KEY_W ] = "+back";
			console.key( KEY_W, false );
			console.frame( );
			const stamp::report_t report = console.close( );

			return same( "commands", commands( report ),
			             { "command +forward 33 from key w: asked", "command -back 33 from key w: asked" } ) &&
			       same( "held", told( report, { stamp::message_buttons_held } ),
			             { "buttons held: none", "buttons held: +forward 33" } );
		}

		// what an alias runs is the key's, and the alias isn't a command. a key that a menu takes runs nothing.
		bool test_alias_and_taken_key( ) {
			RecordedConsole console;
			console.m_binds            = { { KEY_F, "hop" } };
			console.m_aliases[ "hop" ] = "+jump";
			console.load( "sp_a1_intro3" );
			console.open( );
			console.key( KEY_F, true );
			console.frame( );

			// the client's own command in the same frame as another key isn't that key's.
			console.ask( { command_origin_t::action, 7 }, "-jump" );
			console.frame( );
			const stamp::report_t report = console.close( );

			return same( "commands", commands( report ),
			             { "command +jump from key f: asked", "command -jump from custom action 7: asked" } );
		}

		// the same command from the client and from a script: each has its own source, in the order they ran.
		bool test_order_of_sources( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.open( );
			console.run( "slot1" );
			console.ask( { command_origin_t::client }, "slot1" );
			console.ask( { command_origin_t::place }, "cl_fov 100; slot1" );
			console.frame( );
			console.run( "slot1" );

			const stamp::report_t report = console.close( );
			texts_t               sources;

			for( const std::string& text : commands( report ) )
				sources.push_back( text.substr( text.find( " from " ) ) );

			return same( "sources", sources,
			             { " from the game's console, a script or the game: asked", " from the client: asked",
			               " from a value by place: applied, now 100", " from a value by place: asked",
			               " from the game's console, a script or the game: asked" } );
		}

		// -- across a load --

		// the key is let go while no file takes anything: the next one has it with its own moment, before what it starts
		// with. a recording that stops there says which button it left held.
		bool test_release_across_a_load( ) {
			for( const bool goes_on : { true, false } ) {
				RecordedConsole console;
				console.m_binds = { { MOUSE_LEFT, "+attack" } };
				console.load( "sp_a1_intro3" );
				console.open( );
				console.key( MOUSE_LEFT, true );
				console.frame( );
				const stamp::report_t before = console.close( goes_on );

				if( !same( "held at the end", told( before, { stamp::message_buttons_held } ),
				           { "buttons held: none", "buttons held: +attack 107" } ) )
					return false;

				console.end_level( );
				console.key( MOUSE_LEFT, false );
				console.load( "sp_a1_intro4" );
				console.open( );
				const stamp::report_t after = console.close( );

				if( !same( "let go", commands( after ), { "before: command -attack 107 from key MOUSE1: asked" } ) ||
				    first_of( after, stamp::message_command ) > first_of( after, stamp::message_timestamp ) ||
				    !same( "held after", told( after, { stamp::message_buttons_held } ),
				           { "buttons held: none", "buttons held: none" } ) )
					return false;

				// only a recording's first file has a history, and what was held as that began.
				const std::string start = "before: history begins as the level before it ended, buttons held: +attack 107";

				if( !same( "history", told( after, { stamp::message_history_start } ), goes_on ? texts_t{ } : texts_t{ start } ) )
					return false;
			}

			return true;
		}

		// a value by place and a custom action without a recording are in the next one's history, in order.
		bool test_client_changes_before_recording( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.m_stamps.place_changed( { "crosshair", "0", "loading", "the level began to load" } );
			console.m_stamps.action_ran( 3, "ran, by a command without a key" );
			console.run( "slot1" );
			console.open( );
			const stamp::report_t report = console.close( );
			const texts_t         found  = told( report, { stamp::message_place, stamp::message_custom_action,
			                                               stamp::message_command } );

			return found.size( ) == 3 && starts_with( found[ 0 ], "before: crosshair" ) &&
			       found[ 1 ] == "before: custom action 3 ran, by a command without a key" &&
			       starts_with( found[ 2 ], "before: command slot1" );
		}

		// -- next to the game's own record --

		// every command that ran in a demo is in it twice: the game's frame, and the client's message with the source.
		bool test_same_as_native_frames( ) {
			RecordedConsole console;
			console.m_binds = { { KEY_W, "+forward;+remote_view" } };
			console.load( "sp_a1_intro3" );
			console.open( );
			console.key( KEY_W, true );
			console.run( "cl_fov 100" );
			console.frame( );
			console.key( KEY_W, false );
			console.frame( );
			console.frame( );
			const stamp::report_t report = console.close( );

			std::vector< demos::console_command_t > native;

			if( !demos::read_console_commands( console.m_file.data( ), console.m_file.size( ), native ) )
				return false;

			// the client's, by its text and tick.
			std::vector< demos::console_command_t > ours;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_command )
					ours.push_back( { entry.m_tick, entry.m_value.substr( 0, entry.m_value.find( " from " ) ) } );
			}

			const auto equal = []( const demos::console_command_t& one, const demos::console_command_t& other ) {
				return one.m_tick == other.m_tick && one.m_text == other.m_text;
			};

			return native.size( ) == 6 && std::equal( native.begin( ), native.end( ), ours.begin( ), ours.end( ), equal );
		}

		// -- the parts --

		bool test_buttons_down( ) {
			demos::ButtonsDown buttons;

			for( const char* const command : { "+attack 107", "+attack 33", "+forward 33", "+attack 107" } )
				buttons.ran( command );

			if( !same( "down", buttons.text( ), "+attack 107; +attack 33; +forward 33" ) )
				return false;

			// one key's, then every key's.
			buttons.ran( "-attack 33" );
			buttons.ran( "+attack 34" );
			buttons.ran( "-attack" );

			if( !same( "let go", buttons.text( ), "+forward 33" ) )
				return false;

			// more than there is room for.
			for( int code = 0; code < 30; ++code )
				buttons.ran( "+attack " + std::to_string( code ) );

			return ends_with( buttons.text( ), "; maybe more" );
		}

		// the input system's reads: 32 keys between two frames, and the number of those beyond.
		bool test_key_buffer( ) {
			for( const int count : { 32, 35 } ) {
				std::vector< sdk::InputEvent_t > events( static_cast< std::size_t >( count ) );

				for( int index = 0; index < count; ++index )
					events[ static_cast< std::size_t >( index ) ].m_nData = index + 1;

				fake_object_t input;
				input.m_table[ 19 ]   = reinterpret_cast< void* >( &note0< 19 > );
				input.m_table[ 20 ]   = reinterpret_cast< void* >( &note0< 20 > );
				input.m_results[ 19 ] = reinterpret_cast< void* >( static_cast< std::intptr_t >( count ) );
				input.m_results[ 20 ] = events.data( );

				KeyReleases keys;
				keys.read_keys( reinterpret_cast< sdk::IInputSystem* >( &input ) );

				// its keys stay until the next read's: their binds run after it.
				std::int32_t taken{ }, seen{ };
				keys.take( [ &taken ]( std::int32_t code, bool ) { taken = code; } );

				for( const auto& [ code, pressed ] : keys )
					seen = code;

				const std::uint32_t lost = static_cast< std::uint32_t >( count - 32 );

				if( seen != 32 || taken != 32 || keys.take_lost( ) != lost || keys.take_lost( ) != 0 )
					return false;
			}

			// a demo says it, in a recording and before one.
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.m_stamps.keys_lost( 3 );
			console.open( );
			console.m_stamps.keys_lost( 2 );
			const stamp::report_t report  = console.close( );
			const texts_t         start   = told( report, { stamp::message_history_start } );
			const texts_t         dropped = told( report, { stamp::message_dropped } );

			return start.size( ) == 1 && start[ 0 ].find( "no room for 3 input messages" ) != std::string::npos &&
			       dropped.size( ) == 1 && dropped[ 0 ].find( "too many keys at once" ) != std::string::npos;
		}

		// lost before the recording alone, with nothing lost in it.
		bool test_keys_lost_before( ) {
			RecordedConsole console;
			console.load( "sp_a1_intro3" );
			console.m_stamps.keys_lost( 3 );
			console.open( );
			const stamp::report_t report = console.close( );

			return first_of( report, stamp::message_dropped ) == report.m_entries.size( ) && stamp::valid( report ) &&
			       history_is( report, stamp::history_t::incomplete, "Incomplete" );
		}

		// a demo from before these messages says nothing of the commands, which isn't "none".
		bool test_older_demo( ) {
			return same( "older", stamp::commands_text( { } ), "not recorded" );
		}

		constexpr test_t tests[]{
		    { "input history: a value set and put back before the recording", &test_setup_before_recording },
		    { "input history: a level nobody touched", &test_untouched_level },
		    { "input history: belongs to its level", &test_history_of_a_level },
		    { "input history: as much as there is room for is complete", &test_full_history },
		    { "input history: what there is no room for is counted", &test_bounds },
		    { "input history: a full one and refused writes", &test_bounds_refused },
		    { "input history: keys lost before the recording", &test_keys_lost_before },
		    { "input history: nothing private", &test_private_input },
		    { "input history: a key for a setting", &test_setting_commands },
		    { "input history: two buttons on one key", &test_two_buttons_on_a_key },
		    { "input history: a bind that changes while held", &test_bind_changes_while_held },
		    { "input history: an alias is its key's", &test_alias_and_taken_key },
		    { "input history: who asked for the same command", &test_order_of_sources },
		    { "input history: a release across a load", &test_release_across_a_load },
		    { "input history: the client's own changes", &test_client_changes_before_recording },
		    { "input history: next to the game's own frames", &test_same_as_native_frames },
		    { "input history: the buttons that are down", &test_buttons_down },
		    { "input history: more keys than there is room for", &test_key_buffer },
		    { "input history: a demo from before", &test_older_demo },
		};

		const add_tests_t add{ tests };
	}
}
