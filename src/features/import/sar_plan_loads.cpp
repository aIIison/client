#include "sar_planner.h"

#include "cfg_text.h"
#include "client.h"
#include "config.h"
#include "settings/feature_settings.h"
#include "text.h"

#include <algorithm>

// the sar_on_load rules as plain changes and values by place.
namespace p2sr::sar_import {
	void Planner::plan_loads( ) {
		loads_t loads;

		// srconfigs' own loads only count.
		for( const load_line_t& load : m_script.m_loads ) {
			if( load.m_srconfigs ) {
				++m_srconfigs_skipped;
				continue;
			}

			const std::string from = origin_text( load.m_origin );

			if( load.m_command.find( "__viewsnap_" ) != std::string::npos ) {
				skip( "sar_on_load " + load.m_command.substr( 0, 60 ),
				      "A viewsnap route of your own: the client keeps srconfigs' routes built in, and a route "
				      "you wrote has to be added in the viewsnap route editor.",
				      from );
				continue;
			}

			// each command of the line, and each way its condition can go.
			for( const cfg_command_t& command : split_cfg( load.m_command ) ) {
				std::vector< branch_t > branches;

				if( !load_branches( command.m_words, branches ) ) {
					skip( "sar_on_load " + join_cfg_words( command.m_words ), "SAR couldn't read its condition either.",
					      from );
					continue;
				}

				for( const branch_t& branch : branches )
					load_branch( branch, from, loads );
			}
		}

		// a switch that is on only in a place is off elsewhere already.
		for( const place_change_t& place : loads.m_places ) {
			const std::vector< std::string >& only = loads.m_switched_on;

			const bool taken = std::find( only.begin( ), only.end( ), place.m_step.m_row ) != only.end( );
			const bool off   = place.m_step.m_value == "0" && place.m_place.m_maps.empty( );

			if( taken && off && !place.m_normal_off )
				continue;

			m_plan.m_places.push_back( place );
		}
	}

	// cond C x: x where C; conds C1 x1 C2 x2 e: x1 where C1, x2 where
	// not C1 and C2, e where neither; a plain command at every load.
	bool Planner::load_branches( const std::vector< std::string >& words, std::vector< branch_t >& branches ) {
		using kind_t           = condition_node_t::kind_t;
		const std::string word = lowercase( words[ 0 ] );
		condition_node_t  always;
		always.m_kind = kind_t::all;

		// cond: one branch.
		if( word == "cond" ) {
			branch_t branch;

			if( words.size( ) < 3 || !parse_condition( words[ 1 ], branch.m_condition ) )
				return false;

			branch.m_command = cfg_body( words, 2 );
			branches.push_back( std::move( branch ) );

			return true;
		}

		// a plain command always runs.
		if( word != "conds" ) {
			branches.push_back( { always, join_cfg_words( words ) } );
			return true;
		}

		condition_node_t before = always;  // none of the earlier held
		std::size_t      index  = 1;

		// each pair of condition and command, where no earlier one held.
		for( ; index + 1 < words.size( ); index += 2 ) {
			condition_node_t condition;

			if( !parse_condition( words[ index ], condition ) )
				return false;

			condition_node_t both = before;
			both.m_children.push_back( condition );
			branches.push_back( { both, words[ index + 1 ] } );

			condition_node_t no;
			no.m_kind = kind_t::no;
			no.m_children.push_back( condition );
			before.m_children.push_back( no );
		}

		// a last word on its own is the else.
		if( index < words.size( ) )
			branches.push_back( { before, words[ index ] } );

		return true;
	}

	void Planner::load_branch( const branch_t& branch, const std::string& from, loads_t& loads ) {
		scope_t scope;

		if( !condition_scope( branch.m_condition, world( ), scope ) ) {
			skip( "sar_on_load " + branch.m_command, "Its condition says more than which maps or where you play.",
			      from );

			return;
		}

		// what the command does, run as at a load.
		script_t    copy = m_script;
		Interpreter player{ copy, m_reader };

		const outcome_t outcome = outcome_of( player.press( branch.m_command ) );
		if( !outcome.m_unmapped.empty( ) ) {
			skip( "sar_on_load " + branch.m_command, outcome.m_unmapped, from );
			return;
		}

		if( !outcome.m_commands.empty( ) || !outcome.m_presses.empty( ) ) {
			skip( "sar_on_load " + branch.m_command, "It runs game commands at each load, which the client doesn't.",
			      from );

			return;
		}

		// each row it sets: a plain change, or a value only in that place.
		const bool anywhere = scope.m_maps.empty( ) && scope.m_where == settings::only_in::anywhere &&
		                      scope.m_category.empty( );

		for( const mapped_t& step : outcome.m_steps ) {
			setting_change_t change;

			if( !make_change( step.m_step, from, change ) )
				continue;

			if( anywhere )
				add_change( change );
			else
				add_place( branch.m_command, scope, step.m_step, change, loads );
		}
	}

	// a place goes on the row's values by place: a Settings row's switch or number, or a game option the
	// client keeps in a setting of its own (the FPS cap, the fields of view), for maps, where the player
	// plays or a fullgame category (amc, ac and solocoop are coop's full game).
	void Planner::add_place( const std::string& command, const scope_t& scope, const step_t& step,
	                         const setting_change_t& change, loads_t& loads ) {
		step_t placed = step;
		if( placed.m_kind == step_kind_t::option ) {
			for( const game_options::kept_option_t& kept : game_options::kept_options ) {
				if( equal_without_case( placed.m_row, kept.m_option->m_cvar ) )
					placed = { step_kind_t::setting, kept.m_option->m_setting, placed.m_value };
			}
		}

		const setting_id_t setting   = m_client.config( ).find( placed.m_row.c_str( ) );
		const bool         placeable = placed.m_kind == step_kind_t::setting &&
		                       m_client.get< settings::FeatureSettings >( ).placeable( setting );
		if( !placeable ) {
			skip( "sar_on_load " + command, "The client has no row that changes by place for it; set it by hand.",
			      change.m_from );
			return;
		}

		// a switch turned on for no particular map is off everywhere else.
		const step_row_t* found    = row( step.m_kind, step.m_row );
		const bool        a_switch = step.m_kind == step_kind_t::setting && found &&
		                      found->m_value_kind == value_kind_t::toggle;

		place_change_t place;
		place.m_place       = { scope.m_where, scope.m_maps };
		place.m_step        = placed;
		place.m_normal_off  = scope.m_maps.empty( ) && a_switch && step.m_value == "1";
		place.m_label       = change.m_label;
		place.m_value_label = change.m_after_label;
		place.m_from        = change.m_from;
		loads.m_places.push_back( place );

		if( place.m_normal_off )
			loads.m_switched_on.push_back( placed.m_row );
	}
}
