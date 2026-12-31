#include "sar_planner.h"

#include "cfg_text.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <sstream>

// the player's own aliases and functions, pressed to see what they do.
namespace p2sr::sar_import {
	namespace {
		// an outcome's steps without the plain settings that only go with them.
		std::vector< mapped_t > primary( const outcome_t& outcome ) {
			std::vector< mapped_t > out;

			for( const mapped_t& step : outcome.m_steps ) {
				if( !step.m_side )
					out.push_back( step );
			}

			return out;
		}

		// one step there and one back, of the same row.
		bool same_row( const std::vector< mapped_t >& steps, const std::vector< mapped_t >& back ) {
			return steps.size( ) == 1 && back.size( ) == 1 && steps[ 0 ].m_step.m_row == back[ 0 ].m_step.m_row;
		}

		bool same_effects( const std::vector< effect_t >& left, const std::vector< effect_t >& right ) {
			if( left.size( ) != right.size( ) )
				return false;

			for( std::size_t index = 0; index < left.size( ); ++index ) {
				if( left[ index ].m_kind != right[ index ].m_kind || left[ index ].m_name != right[ index ].m_name ||
				    left[ index ].m_value != right[ index ].m_value )
					return false;
			}

			return true;
		}
	}

	part_t Planner::definition_part( const std::vector< std::string >& words, std::int32_t code ) {
		script_t          copy = m_script;
		Interpreter       player{ copy, m_reader };
		const std::string word = lowercase( words[ 0 ] );
		const std::string name = words[ 0 ];
		const std::string from = origin_text( m_script.m_definitions.at( word ).m_origin );

		// a + alias is a press and a release.
		if( word[ 0 ] == '+' )
			return held_part( words, code, from );

		// press it three times: once says what it does, the others whether it toggles.
		const std::vector< effect_t > first  = player.press( join_cfg_words( words ) );
		bool                          sar    = player.used_sar( );
		const std::vector< effect_t > second = player.press( join_cfg_words( words ) );
		sar                                  = sar || player.used_sar( );
		const std::vector< effect_t > third  = player.press( join_cfg_words( words ) );
		const outcome_t               on     = outcome_of( first );
		const outcome_t               off    = outcome_of( second );

		if( !same_effects( first, third ) )
			return skipped( "It goes through more than two states, which no client bind does." );

		if( same_effects( first, second ) )
			return press_part( name, on, sar, from );

		// two states: a key of the client's that switches them, or a toggle.
		const part_t switched = switch_part( first, second );
		if( switched.m_kind != part_t::kind_t::keep )
			return switched;

		return toggle_part( name, on, off, sar, from );
	}

	// the game's toggle command: the row's own toggle or values, when the client has one for the cvar.
	part_t Planner::toggle_command_part( const std::vector< std::string >& words ) const {
		// "toggle <cvar>" goes between 0 and 1, "toggle <cvar> <first> <second>" between the two.
		const bool values = words.size( ) == 4;
		if( words.size( ) != 2 && !values )
			return { };

		const std::string             cvar = lowercase( words[ 1 ] );
		const std::vector< effect_t > off{ { effect_t::kind_t::cvar, cvar, values ? words[ 2 ] : "0" } };
		const std::vector< effect_t > on{ { effect_t::kind_t::cvar, cvar, values ? words[ 3 ] : "1" } };

		const part_t switched = switch_part( on, off );
		if( switched.m_kind != part_t::kind_t::keep )
			return switched;

		// the game still toggles a cvar of its own without a row; SAR's are gone.
		const bool sar = starts_with( cvar, "sar_" ) || find_sar_cvar( cvar );

		return toggle_part( cvar, outcome_of( on ), outcome_of( off ), sar, { } );
	}

	// a cvar switched between two values that a key of the client's switches; keep when there is none.
	part_t Planner::switch_part( const std::vector< effect_t >& first, const std::vector< effect_t >& second ) const {
		if( first.size( ) != 1 || second.size( ) != 1 )
			return { };

		// the same cvar both times?
		const effect_t& one   = first[ 0 ];
		const effect_t& other = second[ 0 ];
		const bool      cvars = one.m_kind == effect_t::kind_t::cvar && other.m_kind == effect_t::kind_t::cvar;
		if( !cvars || one.m_name != other.m_name )
			return { };

		double from{ }, to{ };
		if( !parse_decimal( one.m_value, from ) || !parse_decimal( other.m_value, to ) )
			return { };

		// which of the two robots the keyboard and mouse play.
		if( one.m_name == "in_forceuser" )
			return key_part( coop::switch_command );

		return one.m_name == "host_timescale" ? timescale_part( from, to ) : part_t{ };
	}

	// the client's key goes between normal speed and its own row's, which takes the other value.
	part_t Planner::timescale_part( double one, double other ) const {
		if( one != 1.0 && other != 1.0 )
			return { };

		const double      speed = one == 1.0 ? other : one;
		const step_row_t* found = row( step_kind_t::setting, timescale_row );
		if( !found || speed < found->m_minimum || speed > found->m_maximum )
			return { };

		part_t part = key_part( timescale_command );
		side( part, timescale_row, settings::value_text( speed ), "the timescale in the bind" );

		return part;
	}

	part_t Planner::held_part( const std::vector< std::string >& words, std::int32_t code, const std::string& from ) {
		script_t          copy = m_script;
		Interpreter       player{ copy, m_reader };
		const std::string key = " " + std::to_string( code );

		// press it, then let go of it.
		const std::vector< effect_t > pressed = player.press( join_cfg_words( words ) + key );
		bool                          sar     = player.used_sar( );
		std::vector< std::string >    release = words;
		release[ 0 ][ 0 ]                     = '-';
		const std::vector< effect_t > let_go  = player.press( join_cfg_words( release ) + key );
		sar                                   = sar || player.used_sar( );

		return hold_part( words[ 0 ].substr( 1 ), outcome_of( pressed ), outcome_of( let_go ), sar, from );
	}

	// an alias that only runs commands: the commands themselves.
	part_t Planner::commands_part( const outcome_t& outcome ) const {
		std::vector< std::string > commands = outcome.m_commands;
		commands.insert( commands.end( ), outcome.m_presses.begin( ), outcome.m_presses.end( ) );

		std::string text;
		std::string what;

		for( const std::string& command : commands ) {
			const char* separator = text.empty( ) ? "" : "; ";
			text += separator + command;
			what += separator + action_label( command );
		}

		return replaced( text, what );
	}

	// every step of an outcome, then the game action it presses.
	std::vector< step_t > Planner::action_steps( const outcome_t& outcome ) {
		std::vector< step_t > out;

		for( const mapped_t& step : outcome.m_steps )
			out.push_back( step.m_step );

		for( const std::string& action : outcome.m_presses )
			out.push_back( { step_kind_t::game_action, action, {} } );

		return out;
	}

	part_t Planner::press_part( const std::string& name, const outcome_t& outcome, bool sar,
	                            const std::string& from ) const {
		// an alias of the game's own with nothing of the client's in it still works.
		const std::vector< mapped_t > steps = primary( outcome );
		if( !sar && steps.empty( ) && !outcome.m_client )
			return { };

		if( !outcome.m_unmapped.empty( ) )
			return skipped( outcome.m_unmapped );

		if( remaps( outcome ) )
			return skipped( "It rebinds a key for good; a client bind changes another key only while held or "
			                "switched on." );

		if( steps.empty( ) )
			return outcome.m_commands.empty( ) && outcome.m_presses.empty( )
			           ? skipped( "It does nothing the client can do." )
			           : commands_part( outcome );

		if( !outcome.m_commands.empty( ) || outcome.m_presses.size( ) > 1 )
			return skipped(
			    "It mixes settings with game commands; a custom action holds settings and one game action." );

		return action_part( name, custom_actions::mode_t::press, action_steps( outcome ), from );
	}

	part_t Planner::toggle_part( const std::string& name, const outcome_t& on, const outcome_t& off, bool sar,
	                             const std::string& from ) const {
		const std::vector< mapped_t > steps = primary( on );
		const std::vector< mapped_t > back  = primary( off );

		if( !sar && steps.empty( ) )
			return { };

		if( !on.m_unmapped.empty( ) || !off.m_unmapped.empty( ) )
			return skipped( !on.m_unmapped.empty( ) ? on.m_unmapped : off.m_unmapped );

		if( !on.m_commands.empty( ) || !off.m_commands.empty( ) )
			return skipped( "It runs game commands on and off, which a client toggle can't." );

		std::string why;

		if( !remaps_undone( on, off, why ) )
			return skipped( why );

		// one row: the row's own toggle or two values.
		if( same_row( steps, back ) && on.m_presses.empty( ) && !remaps( on ) ) {
			part_t part = one_row( steps[ 0 ].m_step, back[ 0 ].m_step.m_value, false );
			add_sides( part, on );

			return part;
		}

		if( on.m_presses.size( ) > 1 )
			return skipped( "It holds more than one game action; the rules allow one per key press." );

		const std::vector< step_t > out = action_steps( on );

		if( out.empty( ) )
			return skipped( "It does nothing the client can do." );

		return action_part( name, custom_actions::mode_t::toggle, out, from );
	}

	part_t Planner::hold_part( const std::string& name, const outcome_t& down, const outcome_t& up, bool sar,
	                           const std::string& from ) const {
		const std::vector< mapped_t > steps = primary( down );
		const std::vector< mapped_t > back  = primary( up );

		if( !sar && steps.empty( ) )
			return { };

		if( !down.m_unmapped.empty( ) || !up.m_unmapped.empty( ) )
			return skipped( !down.m_unmapped.empty( ) ? down.m_unmapped : up.m_unmapped );

		if( !down.m_commands.empty( ) )
			return skipped( "It runs game commands while held, which a client bind can't." );

		std::string why;

		if( !remaps_undone( down, up, why ) )
			return skipped( why );

		// only a game action: that action itself.
		if( steps.empty( ) && down.m_presses.size( ) == 1 )
			return replaced( down.m_presses[ 0 ], action_label( down.m_presses[ 0 ] ) );

		if( same_row( steps, back ) && down.m_presses.empty( ) && !remaps( down ) ) {
			part_t part = one_row( steps[ 0 ].m_step, back[ 0 ].m_step.m_value, true );
			add_sides( part, down );

			return part;
		}

		if( down.m_presses.size( ) > 1 )
			return skipped( "It holds more than one game action; the rules allow one per key press." );

		const std::vector< step_t > out = action_steps( down );

		if( out.empty( ) )
			return skipped( "It does nothing the client can do." );

		return action_part( name, custom_actions::mode_t::hold, out, from );
	}

	void Planner::add_sides( part_t& part, const outcome_t& outcome ) const {
		for( const mapped_t& step : outcome.m_steps ) {
			setting_change_t change;

			if( step.m_side && make_change( step.m_step, "the alias", change ) ) {
				change.m_follows = true;
				part.m_side.push_back( change );
			}
		}
	}

	bool Planner::remaps( const outcome_t& outcome ) {
		for( const mapped_t& step : outcome.m_steps ) {
			if( step.m_step.m_kind == step_kind_t::key_remap )
				return true;
		}

		return false;
	}

	// the key's bind at the game's start, as the files leave it.
	std::string Planner::start_bind( const std::string& key ) const {
		const std::int32_t code = settings::key_named( key.c_str( ) );

		for( const bound_key_t& known : m_keys ) {
			if( known.m_code == code )
				return trim( known.m_bind );
		}

		return { };
	}

	// a client action puts a remapped key's own bind back when let go or
	// switched off, so SAR's alias must do the same to come over.
	bool Planner::remaps_undone( const outcome_t& on, const outcome_t& off, std::string& why ) const {
		// where the alias binds a remapped key again when let go, that has to be the key's own bind.
		for( const mapped_t& step : on.m_steps ) {
			if( step.m_step.m_kind != step_kind_t::key_remap )
				continue;

			const std::string own  = start_bind( step.m_step.m_row );
			std::string       back = own;

			for( const mapped_t& undo : off.m_steps ) {
				if( undo.m_step.m_kind == step_kind_t::key_remap && undo.m_step.m_row == step.m_step.m_row )
					back = trim( undo.m_step.m_value );
			}

			if( !equal_without_case( back, own.c_str( ) ) ) {
				why = "It binds " + step.m_step.m_row + " back to " +
				      ( back.empty( ) ? std::string{ "nothing" } : back ) + ", not to its own bind (" +
				      ( own.empty( ) ? std::string{ "nothing" } : own ) +
				      "); a client action puts a key's own bind back.";

				return false;
			}
		}

		return true;
	}

	// one row toggled (or held) between a value and the one it goes back to.
	part_t Planner::one_row( const step_t& step, const std::string& back, bool hold ) const {
		using settings::bind_kind_t;

		if( step.m_kind == step_kind_t::setting && step.m_row == slow_walk_row )
			return step.m_value == "1" ? slow_walk_part( !hold )
			                           : skipped( "The client's Slow walk is a key that walks slowly while held." );

		const step_row_t* found = row( step.m_kind, step.m_row );
		if( !found )
			return skipped( "The client has no row for " + step.m_row + "." );

		if( found->m_value_kind == value_kind_t::toggle ) {
			if( !hold )
				return setting_part( bind_kind_t::toggle, step.m_row );

			return setting_part( step.m_value == "1" ? bind_kind_t::hold_on : bind_kind_t::hold_off, step.m_row );
		}

		if( found->m_value_kind == value_kind_t::number )
			return values_part( hold ? bind_kind_t::hold_second : bind_kind_t::values, step.m_row, back, step.m_value );

		return skipped( "The client binds only on/off and number rows to a key." );
	}

	// -- the aliases no key runs --

	void Planner::plan_unbound( ) {
		// what a key runs is over already, in the key's own change.
		std::set< std::string > over;
		for( const bound_key_t& key : m_keys )
			add_run( key.m_bind, over );

		// the ones another of them runs.
		std::set< std::string > inner;
		for( const auto& [ name, definition ] : m_script.m_definitions ) {
			if( !over.count( name ) )
				add_run( definition.m_body, inner );
		}

		// they go last: one comes over inside the alias that runs it, and on its own when that one can't.
		for( const bool last : { false, true } ) {
			for( const auto& [ name, definition ] : m_script.m_definitions ) {
				const bool own = !definition.m_srconfigs && name[ 0 ] != '-';
				if( !own || over.count( name ) || ( inner.count( name ) != 0 ) != last )
					continue;

				if( plan_alias( name, definition ) )
					add_run( definition.m_body, over );
			}
		}
	}

	// false when nothing of it came over.
	bool Planner::plan_alias( const std::string& name, const definition_t& definition ) {
		const std::string from = origin_text( definition.m_origin );

		if( definition.m_function && definition.m_body.find( "$1" ) != std::string::npos ) {
			skip( name, "It takes words from the key that runs it, and no key does.", from );
			return false;
		}

		part_t part = convert( { name }, 0, settings::only_in::anywhere, 0 );

		// the game's own alias keeps working.
		if( part.m_kind == part_t::kind_t::keep )
			return false;

		if( part.m_kind == part_t::kind_t::replace )
			part = as_action( part );

		if( part.m_kind != part_t::kind_t::action ) {
			skip( name, part.m_why.empty( ) ? "It runs commands a custom action can't hold; bind it to a key to bring it over." : part.m_why, from );
			return false;
		}

		for( const setting_change_t& side : part.m_side )
			add_change( side );

		// it goes by the alias's name, as the player knows it.
		const std::string known       = name[ 0 ] == '+' ? name.substr( 1 ) : name;
		part.m_action.m_action.m_name = known.substr( 0, custom_actions::CustomActions::max_name );
		part.m_action.m_from          = from;
		m_plan.m_actions.push_back( part.m_action );

		return true;
	}

	void Planner::add_run( const std::string& commands, std::set< std::string >& run ) const {
		// every word, however deep in quotes; only the ones that are a definition's name count.
		std::string flat = lowercase( commands );
		std::replace_if( flat.begin( ), flat.end( ), []( char letter ) { return letter == '"' || letter == ';'; }, ' ' );

		std::istringstream words{ flat };
		std::string        before;
		std::string        word;

		while( words >> word ) {
			// the name right after alias is made there, not run.
			const bool made = before == "alias" || before == "sar_alias" || before == "sar_function";
			before          = word;

			const auto found = m_script.m_definitions.find( word );
			if( made || found == m_script.m_definitions.end( ) || !run.insert( word ).second )
				continue;

			add_run( found->second.m_body, run );

			// a held one is let go of too.
			if( word[ 0 ] == '+' )
				add_run( "-" + word.substr( 1 ), run );
		}
	}
}
