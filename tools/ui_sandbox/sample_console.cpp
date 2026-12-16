#include "sample_console.h"

#include "screen_input.h"
#include "text.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstring>

namespace p2sr::sandbox {
	namespace {
		struct sample_command_t {
			const char* m_name;
			const char* m_value;  // null for a command
			const char* m_help;
		};

		constexpr sample_command_t commands[]{
		    { "sv_cheats", "0", "Allow cheats on server" },
		    { "sv_gravity", "600", "World gravity." },
		    { "sv_maxvelocity", "3500", "Maximum speed any ballistically moving object is allowed to attain per axis." },
		    { "sv_portal_placement_debug", "0", "Show the portal placement checks." },
		    { "sv_player_collide_with_laser", "1", "Lasers hurt players." },
		    { "cl_showpos", "0", "Draw current position at top of screen" },
		    { "cl_fov", "90", "Client-side field of view." },
		    { "developer", "0", "Set developer message level" },
		    { "fps_max", "300", "Frame rate limiter" },
		    { "map", nullptr, "Start playing on specified map." },
		    { "noclip", nullptr, "Toggle. Player becomes non-solid and flies." },
		    { "restart_level", nullptr, "Restarts the current level." },
		    { "status", nullptr, "Display map and connection status." },
		    { "p2sr_status", nullptr, "Show the client's state: its features, the run mode and what didn't start." },
		    { "p2sr_feature", nullptr, "Switch a client feature: p2sr_feature <name> <value>." },
		    { "p2sr_mode", nullptr, "Switch between run and practice mode." },
		};

		const sample_command_t* find_command( const char* name ) {
			for( const sample_command_t& command : commands ) {
				if( equal_without_case( name, command.m_name ) )
					return &command;
			}
			return nullptr;
		}

		// made-up start-up output, as the game prints it: plain, coloured
		// (the client's own lines, warnings) and developer lines.
		void print_sample( ConsoleLog& log ) {
			log.append( console_kind_t::normal, 0, "Portal 2 sandbox console\n" );
			log.append( console_kind_t::normal, 0, "Loading the game's settings from config.cfg\n" );
			log.append( console_kind_t::developer, 0, "Mounting search path: portal2_dlc2\n" );
			log.append( console_kind_t::developer, 0, "Mounting search path: portal2_dlc1\n" );
			log.append( console_kind_t::colored, 0x5B9DFF, "[p2sr] client 0.1.0 started; the console key opens the client's console\n" );
			log.append( console_kind_t::normal, 0, "Unknown command \"joy_advancedupdate\"\n" );
			log.append( console_kind_t::colored, 0xFF9A4D, "Warning: the material \"models/props/glados_damage\" is missing a texture\n" );
			for( int line = 0; line < 30; ++line ) {
				char text[ 96 ];
				std::snprintf( text, sizeof( text ), "Precaching sound\t\"portal2/world/ambience_%02d.wav\"\n", line );
				log.append( line % 3 == 0 ? console_kind_t::developer : console_kind_t::normal, 0, text );
			}
			log.append( console_kind_t::normal, 0, "Map: sp_a1_intro3\nPlayers: 1 (1 max)\n" );
			log.append( console_kind_t::colored, 0x7FD1B9, "[p2sr] cm timer: 0:24.400 on sp_a1_intro3, a new personal best\n" );
			log.append( console_kind_t::colored, 0xFF5C5C, "Error: the portal couldn't be placed on that surface\n" );
			log.append( console_kind_t::normal, 0,
			            "A long line from the game's console, which wraps on the screen rather than running off its edge, to show how the lines of the output fold when "
			            "they are longer than the window is wide: sv_portal_placement_debug 1 prints lines like this one.\n" );
			log.append( console_kind_t::normal, 0, "] sv_gravity\n\"sv_gravity\" = \"600\" ( def. \"600\" ) notify replicated\n - World gravity.\n" );
		}
	}

	SampleConsole::SampleConsole( Ui& ui )
	    : m_ui( ui ) {
	}

	SampleConsole::~SampleConsole( ) {
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_shortcut_listener( nullptr, nullptr );
		m_console.remove( );
	}

	// echoes the line and answers for the variables and commands the sample knows.
	void SampleConsole::run( void* context, const char* line ) {
		auto& sample = *static_cast< SampleConsole* >( context );
		char  echo[ 300 ];
		std::snprintf( echo, sizeof( echo ), "] %s\n", line );
		sample.m_log.append( console_kind_t::normal, 0, echo );

		char name[ 64 ]{ };
		std::sscanf( line, "%63s", name );
		const sample_command_t* command = find_command( name );
		char                    answer[ 300 ];
		if( !command )
			std::snprintf( answer, sizeof( answer ), "Unknown command \"%s\"\n", name );
		else if( command->m_value )
			std::snprintf( answer, sizeof( answer ), "\"%s\" = \"%s\"\n - %s\n", command->m_name, command->m_value, command->m_help );
		else
			std::snprintf( answer, sizeof( answer ), "%s: the sandbox has no game to run it in\n", command->m_name );
		sample.m_log.append( command ? console_kind_t::normal : console_kind_t::colored, 0xFF9A4D, answer );
	}

	bool SampleConsole::start( const std::string& state ) {
		print_sample( m_log );

		console::console_sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_events  = &m_events;
		sources.m_config  = &m_config;
		sources.m_context = this;
		sources.m_log     = []( void* context ) -> ConsoleLog* {
            return &static_cast< SampleConsole* >( context )->m_log;
		};
		sources.m_commands = []( void*, console_command_visit_fn_t visit, void* visit_context ) {
			for( const sample_command_t& command : commands )
				visit( visit_context, command.m_name, command.m_help, 0 );
			return true;
		};
		sources.m_value = []( void*, const char* name ) -> const char* {
			const sample_command_t* command = find_command( name );
			return command ? command->m_value : nullptr;
		};
		sources.m_binding = []( void*, std::int32_t code ) -> const char* {
			return code == 57 ? "toggleconsole" : nullptr;  // ` as in the game's default binds
		};
		sources.m_run = &run;
		if( !m_console.install( sources ) || !m_console.open( ) )
			return false;

		// ` closes and opens it, as in the game.
		UiBackend::instance( ).set_shortcut_listener( &console::Console::on_shortcut, &m_console );

		// complete: what "sv_" matches, the first chosen with Tab.
		if( state == "complete" ) {
			m_console.set_input( "sv_" );
			m_console.key( ui_key::tab, false, false );
		}
		// search: Ctrl+F, then the filter typed.
		else if( state == "search" ) {
			m_console.key( ui_key::f, true, false );
			m_console.text( "p2sr" );
		}
		// select: part of the output selected across three lines, as a drag
		// leaves it, and the value in a typed line selected with Shift.
		else if( state == "select" ) {
			m_console.select_output( 4, 9, 2, 12 );
			m_console.set_input( "sv_gravity 300" );
			for( int character = 0; character < 3; ++character )
				m_console.key( ui_key::left, false, true );
		} else if( state == "drag" ) {
			m_console.set_input( "sv_gravity 300" );
			m_drag = true;
		}
		// tall, short: the bottom edge dragged past the screen's margin and
		// past the least height; hover: the mouse resting on it (#1228).
		else if( state == "tall" )
			m_edge = edge_t::tall;
		else if( state == "short" )
			m_edge = edge_t::low;
		else if( state == "hover" )
			m_edge = edge_t::hover;
		return true;
	}

	// --console tall | short | hover: the bottom edge through the UI's own
	// input, one event a frame, at the default 1600x900 window's place for
	// it (40% down, the edge 10 dp tall above that), and the height it left.
	void SampleConsole::edge( ) {
		constexpr std::int32_t x{ 800 };
		constexpr std::int32_t on_edge{ 356 };
		const std::int32_t     to = m_edge == edge_t::tall ? 890 : m_edge == edge_t::low ? 20
		                                                                                 : on_edge;
		struct step_t {
			std::uint32_t    m_frame;
			os::input_kind_t m_kind;
			std::int32_t     m_y;
		};
		const step_t steps[]{
		    { 10, os::input_kind_t::mouse_move, on_edge },
		    { 11, os::input_kind_t::mouse_down, on_edge },
		    { 12, os::input_kind_t::mouse_move, ( on_edge + to ) / 2 },
		    { 13, os::input_kind_t::mouse_move, to },
		    { 14, os::input_kind_t::mouse_up, to },
		    { 15, os::input_kind_t::mouse_move, on_edge + 200 },
		};
		for( const step_t& step : steps ) {
			// hover: the mouse only moves onto the edge and stays.
			if( step.m_frame != m_frames || ( m_edge == edge_t::hover && step.m_frame != 10 ) )
				continue;
			os::input_event_t event{ };
			event.m_kind = step.m_kind;
			event.m_x    = x;
			event.m_y    = step.m_y;
			UiBackend::instance( ).push_input( event );
		}
		if( m_frames == 20 )
			std::printf( "console edge: height %.2f%%, saved %d%%\n", m_console.height( ), m_config.integer( m_config.find( console::Console::height_setting ) ) );
	}

	// --console drag: a press on the red error line, a drag down to the
	// "] sv_gravity" line, a drag over the input line's first word and a
	// right press on the selection for its menu, one event a frame, at the default 1600x900 window's places for them.
	void SampleConsole::drag( ) {
		struct step_t {
			std::uint32_t    m_frame;
			os::input_kind_t m_kind;
			std::int32_t     m_x;
			std::int32_t     m_y;
			std::int32_t     m_button;  // 0 left, 1 right
		};
		constexpr step_t steps[]{
		    { 10, os::input_kind_t::mouse_move, 100, 172, 0 },
		    { 11, os::input_kind_t::mouse_down, 100, 172, 0 },
		    { 12, os::input_kind_t::mouse_move, 200, 200, 0 },
		    { 13, os::input_kind_t::mouse_move, 300, 229, 0 },
		    { 14, os::input_kind_t::mouse_up, 300, 229, 0 },
		    { 16, os::input_kind_t::mouse_move, 150, 303, 0 },
		    { 17, os::input_kind_t::mouse_down, 150, 303, 0 },
		    { 18, os::input_kind_t::mouse_move, 60, 303, 0 },
		    { 19, os::input_kind_t::mouse_up, 60, 303, 0 },
		    { 20, os::input_kind_t::mouse_move, 400, 191, 0 },
		    { 20, os::input_kind_t::mouse_down, 400, 191, 1 },
		    { 21, os::input_kind_t::mouse_up, 400, 191, 1 },
		};
		for( const step_t& step : steps ) {
			if( step.m_frame != m_frames )
				continue;
			os::input_event_t event{ };
			event.m_kind   = step.m_kind;
			event.m_x      = step.m_x;
			event.m_y      = step.m_y;
			event.m_button = step.m_button;
			UiBackend::instance( ).push_input( event );
		}
		if( m_frames != 22 )
			return;

		for( std::size_t row = m_console.row_count( ); row > 0; --row ) {
			const console::row_t& shown = m_console.rows( )[ row - 1 ];
			if( shown.m_marked[ 0 ] )
				std::printf( "console drag: line marked [%s]\n", shown.m_marked );
		}
		std::size_t       start{ };
		std::size_t       end{ };
		const bool        selected = m_console.input_selection( start, end );
		const std::string input    = m_console.input( );
		std::printf( "console drag: input [%s]\n", selected ? input.substr( start, end - start ).c_str( ) : "" );
	}

	void SampleConsole::frame( ) {
		if( m_drag )
			drag( );
		if( m_edge != edge_t::none )
			edge( );
		m_events.dispatch( frame_event_t{ m_frames, 0.0f, &m_state } );
		// a line now and then, so the view follows new output.
		if( ++m_frames % 120 == 0 ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "Autosave: frame %u\n", m_frames );
			m_log.append( console_kind_t::developer, 0, text );
		}
		// closed (Esc, the close button): ` or a moment opens it again.
		if( !m_console.showing( ) && m_frames % 180 == 0 )
			m_console.open( );
	}
}
