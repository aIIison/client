#include "player_size.h"
#include "sar_planner.h"

#include "cfg_text.h"
#include "settings/session_rows.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <map>

// what a SAR setup's cvars, svars and bound effects set in the client.
namespace p2sr::sar_import {
	namespace {
		// a command or cvar effect as the line that does it.
		std::string effect_line( const effect_t& effect ) {
			return effect.m_value.empty( ) ? effect.m_name : effect.m_name + " " + effect.m_value;
		}

		bool restarts( const effect_t& effect ) {
			const char* client = find_client_command( effect_line( effect ) );
			return client && equal_without_case( client, restart_command );
		}
	}

	// a SAR cvar through the table; false with why.
	bool Planner::map_sar_cvar( const sar_cvar_t* known, const std::string& value, std::vector< mapped_t >& out,
	                            std::string& why ) const {
		if( !known ) {
			why = "No client setting does what this SAR setting did.";
			return false;
		}

		if( !known->m_setting ) {
			why = known->m_note;
			return false;
		}

		// a Settings row, else a game option (sar_force_fov's cl_fov).
		const step_row_t* target = any_row( known->m_setting );
		std::string       mapped;

		if( !target ) {
			why = "The client's row for it isn't available here.";
			return false;
		}

		// the value in the row's terms.
		if( !sar_cvar_value( *known, value, { target->m_minimum, target->m_maximum, target->m_whole }, mapped ) ) {
			why = "This value sets nothing in the client.";
			return false;
		}

		out.push_back( { { target->m_kind, known->m_setting, mapped }, false } );
		return true;
	}

	// the client steps for a cvar set to a value; false with why.
	bool Planner::map_cvar( const std::string& name, const std::string& value, std::vector< mapped_t >& out,
	                        std::string& why ) const {
		double     number{ };
		const bool numeric = parse_decimal( value, number );

		// SAR's own, sar_ and the few it names otherwise (cl_crosshairalpha).
		const sar_cvar_t* known = find_sar_cvar( name );
		if( known || starts_with( name, "sar_" ) )
			return map_sar_cvar( known, value, out, why );

		// the game cvars that have a client row under another name.
		if( name == "sv_player_funnel_into_portals" && numeric ) {
			out.push_back( { { step_kind_t::setting, funnel_row, number != 0.0 ? "1" : "0" }, false } );
			return true;
		}

		const bool ambient = name == "mat_ambient_light_r" || name == "mat_ambient_light_g" ||
		                     name == "mat_ambient_light_b";

		if( ambient && numeric ) {
			out.push_back( { { step_kind_t::setting, fullbright_row, number > 0.0 ? "1" : "0" }, false } );

			if( number > 0.0 && number <= 1.0 )
				out.push_back( { { step_kind_t::setting, brightness_row, settings::value_text( number ) }, true } );

			return true;
		}

		// Slow walk has no row of its own, only its key: its step
		// makes a bind (one_row) and is no plain change.
		const bool walk_cvar = name == "cl_forwardspeed" || name == "cl_backspeed" || name == "cl_sidespeed";

		if( walk_cvar && numeric ) {
			out.push_back( { { step_kind_t::setting, slow_walk_row, number < walk_speed ? "1" : "0" }, false } );

			if( number < walk_speed && number >= 0.0 )
				out.push_back(
				    { { step_kind_t::setting, slow_speed_row, settings::value_text( std::round( number ) ) }, true } );

			return true;
		}

		if( row( step_kind_t::option, name ) ) {
			out.push_back( { { step_kind_t::option, name, value }, false } );
			return true;
		}

		why = "The client has no row for " + name + ".";
		return false;
	}

	// "cl_forwardspeed 90 42": a cvar with more words after its value
	// (a sar_alias passes a key's code on), which the game sets to
	// the first. false when the name is no row's cvar.
	bool Planner::cvar_with_more( const effect_t& effect, outcome_t& out ) const {
		// one command only: more words are fine, a second command isn't.
		const std::vector< cfg_command_t > words = split_cfg( effect.m_value );
		std::vector< mapped_t >            steps;
		std::string                        why;

		if( words.size( ) != 1 || !map_cvar( effect.m_name, words[ 0 ].m_words[ 0 ], steps, why ) )
			return false;

		merge_steps( steps, out );
		return true;
	}

	void Planner::merge_steps( const std::vector< mapped_t >& steps, outcome_t& out ) {
		for( const mapped_t& step : steps ) {
			bool merged = false;

			for( mapped_t& known : out.m_steps ) {
				if( known.m_step.m_kind == step.m_step.m_kind && known.m_step.m_row == step.m_step.m_row ) {
					known  = step;
					merged = true;
				}
			}

			if( !merged )
				out.m_steps.push_back( step );
		}
	}

	// the client's command for an effect, added once; false when there is none.
	bool Planner::add_client_command( const std::string& command, outcome_t& out ) {
		const char* client = find_client_command( command );
		if( !client )
			return false;

		if( std::find( out.m_commands.begin( ), out.m_commands.end( ), client ) == out.m_commands.end( ) )
			out.m_commands.push_back( client );

		out.m_client = true;

		return true;
	}

	// a key bound to another command, as a step of the client's.
	void Planner::add_rebind( const effect_t& effect, outcome_t& out ) {
		const std::int32_t code = settings::key_named( effect.m_name.c_str( ) );
		if( code == sdk::KEY_NONE ) {
			if( out.m_unmapped.empty( ) )
				out.m_unmapped = "It binds " + effect.m_name + ", a key the client doesn't know.";

			return;
		}

		const step_t remap{ step_kind_t::key_remap, settings::engine_key_name( code ), trim( effect.m_value ) };
		merge_steps( { { remap, false } }, out );
	}

	// a press's effects as the client's steps; the same row set twice
	// (mat_ambient_light_r, _g and _b) counts once.
	outcome_t Planner::outcome_of( const std::vector< effect_t >& effects ) const {
		outcome_t  out;
		const bool restart = std::any_of( effects.begin( ), effects.end( ), restarts );

		for( const effect_t& effect : effects ) {
			// a bind the alias makes: a key to another command, while it lasts.
			if( effect.m_kind == effect_t::kind_t::rebind ) {
				add_rebind( effect, out );
				continue;
			}

			// it asks where the player is, and the client's bind can't.
			if( effect.m_kind == effect_t::kind_t::place ) {
				out.m_unmapped = "What it does depends on where you play, which the import can't follow inside an "
				                 "alias.";
				continue;
			}

			// a command the client has its own for, or one its Restart does by itself.
			const std::string line = effect_line( effect );
			if( add_client_command( line, out ) || ( restart && part_of_restart( line ) ) )
				continue;

			// a command: held, let go of, one of SAR's, or a plain game command.
			if( effect.m_kind == effect_t::kind_t::command ) {
				const bool own_name    = starts_with( effect.m_name, "sar_" ) || starts_with( effect.m_name, "svar_" );
				const bool sar_command = own_name || starts_with( effect.m_name, "ghost_" ) ||
				                         starts_with( effect.m_name, "cond" );

				if( effect.m_name[ 0 ] == '+' )
					out.m_presses.push_back( effect.m_name );
				else if( effect.m_name[ 0 ] == '-' )
					out.m_releases.push_back( effect.m_name );
				else if( sar_command )
					out.m_unmapped = "Runs a SAR command the client has nothing like (" + effect.m_name + ").";
				else if( !cvar_with_more( effect, out ) )
					out.m_commands.push_back( line );

				continue;
			}

			// anything else is a cvar.
			std::vector< mapped_t > steps;
			std::string             why;

			if( !map_cvar( effect.m_name, effect.m_value, steps, why ) ) {
				// a game cvar set along with a restart (sv_cheats 0) stays a command beside it.
				const bool sar = starts_with( effect.m_name, "sar_" ) || find_sar_cvar( effect.m_name );

				if( restart && !sar )
					out.m_commands.push_back( line );
				else if( out.m_unmapped.empty( ) )
					out.m_unmapped = why;

				continue;
			}

			merge_steps( steps, out );
		}

		return out;
	}

	// a cvar without a row: the review says why. srconfigs' own are only counted.
	void Planner::skip_line( const cvar_line_t& line, const std::string& why ) {
		if( line.m_srconfigs )
			++m_srconfigs_skipped;
		else
			skip( line.m_name + " " + line.m_value, why, origin_text( line.m_origin ) );
	}

	void Planner::plan_cvars( ) {
		std::map< std::string, bool > kept;

		// SAR's cvars, and game cvars SAR set, need a row; the rest stay as they are.
		for( const cvar_line_t& line : m_script.m_cvar_lines ) {
			const bool sar = starts_with( line.m_name, "sar_" ) || find_sar_cvar( line.m_name );
			if( !sar && !line.m_sar ) {
				// a cfg sets it itself, so it still does.
				if( !line.m_srconfigs )
					kept[ line.m_name ] = true;

				continue;
			}

			std::vector< mapped_t > steps;
			std::string             why;

			if( !map_cvar( line.m_name, line.m_value, steps, why ) ) {
				skip_line( line, sar ? why : "Only SAR set this, and SAR doesn't run any more; the client has no row for it." );
				continue;
			}

			// one change per row the value sets.
			for( const mapped_t& step : steps ) {
				setting_change_t change;

				if( make_change( step.m_step, origin_text( line.m_origin ), change ) ) {
					change.m_follows = step.m_side;
					add_change( change );
				}
			}
		}

		m_plan.m_kept = kept.size( );
	}

	// srconfigs' svars that set a client row.
	void Planner::plan_svars( ) {
		if( !m_script.m_srconfigs )
			return;

		setting_change_t  change;
		const std::string amount = player_svar( fullbright_amount_svar );
		double            value{ };

		const bool brightness = parse_decimal( amount, value ) && value >= 0.0 && value <= 1.0;

		if( brightness && make_change( { step_kind_t::setting, brightness_row, settings::value_text( value ) },
		                               "srconfigs' fullbright_amount", change ) )
			add_change( change );

		const std::string fullscreen = player_svar( solocoop_fullscreen_svar );
		if( !fullscreen.empty( ) &&
		    make_change( { step_kind_t::setting, split_screen_row, fullscreen == "1" ? "1" : "0" },
		                 "srconfigs' solocoop_fullscreen", change ) )
			add_change( change );

		plan_viewsnaps( );
	}

	// the viewsnaps: the player's own values for srconfigs' svars.
	void Planner::plan_viewsnaps( ) {
		for( const viewsnap_svar_t& known : viewsnap_svars ) {
			const std::string given = player_svar( known.m_svar );

			if( known.m_choice ) {
				plan_route_pick( known.m_svar, given );
				continue;
			}

			const step_row_t* found = any_row( known.m_row );
			double            number{ };

			if( given.empty( ) || !found )
				continue;

			if( !parse_decimal( given, number ) || ( known.m_number && number <= 0.0 ) )
				continue;

			// a number kept in the row's range, or else on and off.
			std::string text = number != 0.0 ? "1" : "0";
			if( known.m_number ) {
				const double kept = std::clamp( std::round( number ), found->m_minimum, found->m_maximum );
				text              = settings::value_text( kept );
			}

			setting_change_t change;

			if( make_change( { step_kind_t::setting, known.m_row, text }, std::string{ "srconfigs' " } + known.m_svar,
			                 change ) )
				add_change( change );
		}
	}

	// a route choice svar's value: the route row offering "<svar>=<value>".
	void Planner::plan_route_pick( const char* svar, const std::string& given ) {
		if( given.empty( ) || !m_sources.m_rows )
			return;

		const std::string id = std::string{ svar } + "=" + lowercase( given );

		for( const step_row_t& found : *m_sources.m_rows ) {
			const bool offers =
			    found.m_kind == step_kind_t::setting && settings::route_row( found.m_row.c_str( ) ) &&
			    std::any_of( found.m_choices.begin( ), found.m_choices.end( ),
			                 [ & ]( const custom_actions::row_choice_t& item ) { return item.m_id == id; } );
			setting_change_t change;

			if( offers &&
			    make_change( { step_kind_t::setting, found.m_row, id }, std::string{ "srconfigs' " } + svar, change ) )
				add_change( change );
		}
	}
}
