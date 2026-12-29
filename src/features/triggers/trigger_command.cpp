#include "trigger_tools.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/command_arguments.h"
#include "console.h"
#include "run/run_mode.h"
#include "text.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

// p2sr_trigger: the trigger editor and the trigger view from the console, for keys and the game tests.
namespace p2sr::triggers {
	namespace {
		// what the practice-only message calls the tool.
		constexpr const char* view_tool{ "the trigger view" };

		constexpr std::size_t line_size{ 320 };

		// the trigger editor from the console, and for the game test (tests/game/trigger_editor.cfg).
		void trigger_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 3 >( command );

			g_client.get< TriggerTools >( ).command( command.ArgC( ), arguments.data( ), &console_print_line, nullptr );
		}
	}

	void TriggerTools::first_frame( ) {
		game( ).add_word_command( "p2sr_trigger", "Edit this map's split triggers",
		                          "edit|zone [name]|inputs|pick <n>|rename <name>|action <a>|rotate <deg>|list|save|"
		                          "done|view <0|1>",
		                          &trigger_command );
	}

	void TriggerTools::command( int arguments, const char* const* argument, print_fn_t print, void* context ) {
		if( !print )
			return;

		const char* verb  = arguments > 1 && argument[ 1 ] ? argument[ 1 ] : "";
		const char* value = arguments > 2 && argument[ 2 ] ? argument[ 2 ] : "";
		m_message[ 0 ]    = '\0';

		bool done{ };

		// the verbs that only print something.
		if( std::strcmp( verb, "state" ) == 0 )
			print_state( print, context );
		else if( std::strcmp( verb, "inputs" ) == 0 )
			print_inputs( print, context );
		else if( std::strcmp( verb, "list" ) == 0 )
			print_rules( print, context );
		else if( run_command( verb, value, done ) )
			print_outcome( verb, done, print, context );
		else
			print( context, "[p2sr] p2sr_trigger edit|zone [name]|crouchfly|inputs|pick <n>|rename <name>|action "
			                "start|split|stop|rotate <degrees>|list|save|done|view 0|1|every 0|1|state" );
	}

	// did it work, and what the editor said about it.
	void TriggerTools::print_outcome( const char* verb, bool done, print_fn_t print, void* context ) const {
		char line[ line_size ];
		std::snprintf( line, sizeof( line ), "[p2sr] trigger editor: %s %s", verb, done ? "done" : "refused" );
		print( context, line );

		if( m_message[ 0 ] ) {
			std::snprintf( line, sizeof( line ), "[p2sr]   %s", m_message );
			print( context, line );
		}
	}

	// a verb that does something, and whether it did; false for one it doesn't know.
	bool TriggerTools::run_command( const char* verb, const char* value, bool& done ) {
		const auto is = [ verb ]( const char* name ) { return std::strcmp( verb, name ) == 0; };

		if( is( "edit" ) )
			done = edit( ) || m_editor.editing( );
		else if( is( "zone" ) )
			done = drop_zone( ) && ( !value[ 0 ] || rename( value ) );
		else if( is( "crouchfly" ) )
			done = add_crouch_fly( );
		else if( is( "pick" ) ) {
			std::int32_t input{ };
			done = parse_whole( value, input ) && input >= 0 && pick_input( static_cast< std::size_t >( input ) );
		}
		else if( is( "rename" ) )
			done = rename( value );
		else if( is( "action" ) ) {
			action_t action{ };
			done = parse_action( value, action ) && set_action( action );
		}
		else if( is( "rotate" ) )
			done = value[ 0 ] && rotate( static_cast< float >( std::atof( value ) ) );
		else if( is( "save" ) )
			done = save( );
		else if( is( "done" ) ) {
			stop( );
			done = true;
		}
		else if( is( "view" ) )
			done = show_view( std::strcmp( value, "0" ) != 0 );
		else if( is( "every" ) ) {
			// the "Show every map trigger" setting, for the game tests.
			Config* config = m_sources.m_config;
			done           = config && m_every_setting != invalid_setting &&
			       config->set_toggle( m_every_setting, std::strcmp( value, "0" ) != 0 );
		}
		else
			return false;

		return true;
	}

	// the view may go off in any mode, but on only in practice.
	bool TriggerTools::show_view( bool on ) {
		const run_mode_t mode = m_sources.m_mode ? m_sources.m_mode( m_sources.m_context ) : run_mode_t::practice;
		if( on && !run_mode::require_practice( mode, view_tool ) )
			return false;

		return m_sources.m_set_view && m_sources.m_set_view( m_sources.m_context, on );
	}

	// for the game tests: what the view holds and what the overlay draws.
	void TriggerTools::print_state( print_fn_t print, void* context ) const {
		char line[ line_size ];

		// the view: the map's zones, and whether they are drawn.
		std::size_t zones = 0;
		for( const rule_t& rule : m_view_set.m_rules )
			zones += uses_zone( rule.m_kind ) ? 1 : 0;

		const WorldDraw*  draw    = m_sources.m_draw;
		const char*       view    = m_view_enabled.load( std::memory_order_relaxed ) ? "on" : "off";
		const char*       overlay = m_drawn ? "drawn" : "empty";
		const char*       lines   = draw && draw->busy( ) ? "showing" : "none";
		const char*       map     = m_map[ 0 ] ? m_map : "none";
		const std::size_t shapes  = draw ? draw->count( ) : 0;

		std::snprintf( line, sizeof( line ),
		               "[p2sr] trigger view: %s, map %s, %zu zones loaded, overlay %s (%zu shapes, lines %s)", view,
		               map, zones, overlay, shapes, lines );
		print( context, line );

		// the map triggers: how many are tied to rules, each with its rule.
		const trigger_set_t& set  = m_editor.editing( ) ? m_editor.set( ) : m_view_set;
		std::size_t          tied = 0;

		for( const map_pick_t& pick : m_picks )
			tied += pick.m_rule >= 0 ? 1 : 0;

		std::snprintf( line, sizeof( line ),
		               "[p2sr] map triggers: %s, %zu entities, %zu outputs, %zu tied to rules, %zu others, every "
		               "trigger %s%s%s",
		               m_entities_read ? "read" : "not read", m_entities.m_entities.size( ),
		               m_entities.m_outputs.size( ), tied, m_picks.size( ) - tied, m_every ? "on" : "off",
		               m_entities_reason[ 0 ] ? ": " : "", m_entities_reason );
		print( context, line );

		// each tied one, and where it is.
		for( const map_pick_t& pick : m_picks ) {
			if( pick.m_rule < 0 || static_cast< std::size_t >( pick.m_rule ) >= set.m_rules.size( ) )
				continue;

			const map_entity_t& entity = m_entities.m_entities[ pick.m_entity ];
			std::snprintf( line, sizeof( line ), "[p2sr]   %s: %s (%s) at %.0f %.0f %.0f, %.0f x %.0f x %.0f",
			               set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ].m_name.c_str( ),
			               entity.m_target_name, entity.m_class_name, entity.m_center.m_x, entity.m_center.m_y,
			               entity.m_center.m_z, entity.m_size.m_x, entity.m_size.m_y, entity.m_size.m_z );
			print( context, line );
		}
	}

	void TriggerTools::print_inputs( print_fn_t print, void* context ) const {
		char line[ line_size ];

		// why there are none, when the game sends none.
		const char* reason{ };
		if( !inputs_available( reason ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr] trigger editor: %s", reason );
			print( context, line );
		}

		// the newest first.
		for( std::size_t index = 0; index < m_inputs.count( ); ++index ) {
			const logged_input_t& input = m_inputs.newest( index );
			std::snprintf( line, sizeof( line ), "[p2sr]   %zu: %s (%s) %s %s", index, input.m_target_name,
			               input.m_class_name, input.m_input_name, input.m_parameter );
			print( context, line );
		}
	}

	void TriggerTools::print_rules( print_fn_t print, void* context ) const {
		if( !m_editor.editing( ) ) {
			print( context, "[p2sr] trigger editor: not editing; p2sr_trigger edit starts" );
			return;
		}

		// the set.
		const trigger_set_t& set = m_editor.set( );
		char                 line[ line_size ];
		std::snprintf( line, sizeof( line ), "[p2sr] trigger editor: %s for %s, %zu rules%s", set.m_name.c_str( ),
		               m_editor.map( ).c_str( ), set.m_rules.size( ), m_editor.dirty( ) ? ", unsaved" : "" );
		print( context, line );

		// and its rules, in order.
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t& rule    = set.m_rules[ index ];
			const bool    missing = m_entities_read && missing_from_map( rule, m_entities );

			std::snprintf( line, sizeof( line ), "[p2sr]   %zu: %s (%s, %s)%s", index, rule.m_name.c_str( ),
			               kind_name( rule.m_kind ), action_label( rule.m_action, set.m_default_action ),
			               missing ? ", not in this level" : "" );
			print( context, line );
		}
	}
}
