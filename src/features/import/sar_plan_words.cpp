#include "player_size.h"
#include "display_format.h"
#include "sar_planner.h"

#include "cfg_text.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cmath>

// what takes the place of one command of a key's bind.
namespace p2sr::sar_import {
	namespace {
		// the srconfigs words that run a command in one place only.
		bool wraps_place( srconfigs_word_t word ) noexcept {
			return word == srconfigs_word_t::cm_only || word == srconfigs_word_t::non_cm_only ||
			       word == srconfigs_word_t::cat_only;
		}
	}

	part_t Planner::skipped( const std::string& why ) {
		part_t part;
		part.m_kind = part_t::kind_t::skip;
		part.m_why  = why;

		return part;
	}

	part_t Planner::replaced( const std::string& text, const std::string& what ) {
		part_t part;
		part.m_kind = part_t::kind_t::replace;
		part.m_text = text;
		part.m_what = what;

		return part;
	}

	// a command Keys & mouse has a row for, worded as there.
	part_t Planner::key_part( const char* command ) const {
		return replaced( command, action_label( command ) );
	}

	part_t Planner::action_part( const std::string& name, custom_actions::mode_t mode, std::vector< step_t > steps,
	                             const std::string& from ) const {
		for( const step_t& step : steps ) {
			if( step.m_kind == step_kind_t::setting && step.m_row == slow_walk_row )
				return skipped(
				    "The client's Slow walk is a key of its own on Keys & mouse; a custom action can't hold it." );
		}

		part_t part;
		part.m_kind                    = part_t::kind_t::action;
		part.m_action.m_action.m_name  = name.substr( 0, custom_actions::CustomActions::max_name );
		part.m_action.m_action.m_mode  = mode;
		part.m_action.m_action.m_steps = std::move( steps );
		part.m_action.m_from           = from;
		part.m_action.m_summary        = action_summary( part.m_action.m_action );
		part.m_what                    = std::string{ "Custom action " } + part.m_action.m_action.m_name;

		return part;
	}

	std::string Planner::action_summary( const custom_actions::action_t& action ) const {
		std::string out = custom_actions::mode_label( action.m_mode );

		for( const step_t& step : action.m_steps ) {
			out += display::middle_dot;

			switch( step.m_kind ) {
			case step_kind_t::key_remap: {
				const std::int32_t code  = settings::key_named( step.m_row.c_str( ) );
				const char*        label = settings::key_display_name( code );
				out += std::string{ label ? label : step.m_row.c_str( ) } + " does " + action_label( step.m_value );
				break;
			}
			case step_kind_t::game_action:
				out += action_label( step.m_row );
				break;
			default: {
				const step_row_t* found = row( step.m_kind, step.m_row );
				out += found ? found->m_label + " " + custom_actions::value_label( *found, step.m_value )
				             : step.m_row + " " + step.m_value;
				break;
			}
			}
		}

		return out;
	}

	// a command as Keys & mouse names it ("Jump" for +jump); itself without a row there.
	std::string Planner::action_label( const std::string& command ) const {
		if( const step_row_t* found = row( step_kind_t::game_action, command ) )
			return found->m_label;

		const char* label = client_key_label( command );
		return label ? label : command;
	}

	// a setting bind, worded as the Keys & mouse page does.
	std::string Planner::bind_what( settings::bind_kind_t kind, const std::string& setting ) const {
		settings::value_pair_t pair;

		if( settings::number_bind( kind ) && settings::parse_value_pair( setting, pair ) )
			return row_label( pair.m_name ) + display::middle_dot + settings::values_label( kind, pair );

		return row_label( setting ) + display::middle_dot + settings::bind_kind_label( kind );
	}

	part_t Planner::setting_part( settings::bind_kind_t kind, const std::string& setting ) const {
		return replaced( settings::setting_bind( kind, setting.c_str( ) ), bind_what( kind, setting ) );
	}

	// a number toggling or held between its value now and another.
	part_t Planner::values_part( settings::bind_kind_t kind, const std::string& name, const std::string& now,
	                             const std::string& other ) const {
		double first{ }, second{ };

		if( !any_row( name ) )
			return skipped( "The client has no row for " + name + "." );

		if( !parse_decimal( now, first ) || !parse_decimal( other, second ) )
			return skipped( "Its values aren't numbers the client can use." );

		return setting_part( kind, settings::value_pair( { name, first, second } ) );
	}

	part_t Planner::cond_part( const std::vector< std::string >& words, std::int32_t code, settings::condition_t place,
	                           std::size_t depth ) {
		condition_node_t node;
		scope_t          scope;

		if( !parse_condition( words[ 1 ], node ) || !condition_scope( node, world( ), scope ) ||
		    !scope.m_maps.empty( ) )
			return skipped( "Its condition says more than where you play, which a key can't." );

		const auto inner = split_cfg( cfg_body( words, 2 ) );
		if( inner.size( ) != 1 )
			return skipped( "Its condition holds several commands; a custom action has one game action." );

		return convert( inner[ 0 ].m_words, code, place | scope.m_where, depth + 1 );
	}

	// the bind's place, the srconfigs words and SAR's own words, then
	// what an alias or function does when pressed.
	part_t Planner::convert( const std::vector< std::string >& words, std::int32_t code, settings::condition_t place,
	                         std::size_t depth ) {
		if( words.empty( ) || depth > 8 )
			return skipped( "Too many words wrapped round each other to follow." );

		const std::string word    = lowercase( words[ 0 ] );
		const auto        found   = m_script.m_definitions.find( word );
		const bool        defined = found != m_script.m_definitions.end( );

		// the client's own command for it. an alias by the same name goes first, as in the game, but do_reset
		// restarts the run whoever defines it.
		const char* client = find_client_command( join_cfg_words( words ) );
		if( client && ( !defined || word == reset_word ) )
			return placed( key_part( client ), place );

		// srconfigs' words, also when its files weren't among those read, unless the player's own alias has the name.
		const bool               mine  = defined && !found->second.m_srconfigs;
		const srconfigs_alias_t* alias = mine ? nullptr : find_srconfigs_alias( word );

		if( alias ) {
			// cm_only and its kind add a place to the command they wrap.
			if( wraps_place( alias->m_kind ) )
				return only_part( *alias, words, code, place, depth );

			return placed( srconfigs_part( *alias, words ), place );
		}

		// cond in the bind itself: only a place can come over.
		if( word == "cond" && words.size( ) >= 3 )
			return cond_part( words, code, place, depth );

		// sar_alias cm_only cond "cm": a place to put before a command.
		const bool sar_alias = defined && found->second.m_sar && !found->second.m_function;

		if( sar_alias && words.size( ) >= 2 ) {
			const std::vector< cfg_command_t > body = split_cfg( found->second.m_body );
			if( body.size( ) == 1 && body[ 0 ].m_words.size( ) == 2 &&
			    equal_without_case( body[ 0 ].m_words[ 0 ], "cond" ) ) {
				std::vector< std::string > inner = body[ 0 ].m_words;
				inner.insert( inner.end( ), words.begin( ) + 1, words.end( ) );

				return convert( inner, code, place, depth + 1 );
			}
		}

		if( defined )
			return placed( definition_part( words, code ), place );

		const bool sar_command = starts_with( word, "sar_" ) || starts_with( word, "svar_" ) ||
		                         starts_with( word, "ghost_" );

		if( sar_command || word == "conds" )
			return skipped( "A SAR command the client has nothing like." );

		// a cvar of a client row, switched by the game's toggle.
		part_t part;

		if( word == "toggle" )
			part = toggle_command_part( words );

		// any other game command: as it is, or in a custom action for its place.
		if( part.m_kind == part_t::kind_t::keep && place != settings::only_in::anywhere )
			part = replaced( join_cfg_words( words ), join_cfg_words( words ) );

		return placed( part, place );
	}

	// a part with a place: a custom action that holds it.
	part_t Planner::placed( part_t part, settings::condition_t place ) const {
		if( place == settings::only_in::anywhere || part.m_kind == part_t::kind_t::skip )
			return part;

		char tag[ 96 ]{ };
		settings::condition_tag( place, tag, sizeof( tag ) );

		if( part.m_kind == part_t::kind_t::action ) {
			part.m_action.m_action.m_place.m_where = place;
			part.m_what += std::string{ ", only in " } + tag;

			return part;
		}

		// an alias of the game's own works everywhere.
		if( part.m_kind == part_t::kind_t::keep )
			return skipped( std::string{ "Only in " } + tag + " can't hold an alias; bind what it does instead." );

		part_t out = as_action( part );

		if( out.m_kind != part_t::kind_t::action )
			return skipped( std::string{ "Only in " } + tag +
			                " can't hold a game command; a custom action holds settings and one game action." );

		out.m_action.m_action.m_place.m_where = place;
		out.m_what += std::string{ ", only in " } + tag;

		return out;
	}

	// what a key would be bound to, as the custom action that does the same; keep when none can.
	part_t Planner::as_action( const part_t& part ) const {
		// a held command goes by its first word, without a key's code after it.
		const std::vector< cfg_command_t > commands = split_cfg( part.m_text );
		const bool                         held     = part.m_text[ 0 ] == '+' && commands.size( ) == 1;
		const std::string                  command  = held ? commands[ 0 ].m_words[ 0 ] : part.m_text;

		// a setting bind becomes the action its kind is, a held command or one of Keys & mouse's a press of it.
		settings::bind_kind_t kind{ };
		std::string           setting;
		part_t                out;

		if( settings::parse_setting_bind( part.m_text.c_str( ), kind, setting ) )
			out = bound_action( kind, setting );
		else if( held || client_key_label( command ) ) {
			out = action_part( action_label( command ), custom_actions::mode_t::press,
			                   { { step_kind_t::game_action, command, {} } }, { } );
		}

		out.m_side = part.m_side;
		return out;
	}

	// the custom action that does what a setting bind of this kind does.
	part_t Planner::bound_action( settings::bind_kind_t kind, const std::string& setting ) const {
		settings::value_pair_t pair;
		const bool             number = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair );
		const std::string      name   = number ? pair.m_name : setting;
		const step_kind_t      target = row( step_kind_t::setting, name ) ? step_kind_t::setting : step_kind_t::option;
		custom_actions::mode_t mode{ custom_actions::mode_t::toggle };
		std::string            value;

		// its mode, and the value it sets.
		switch( kind ) {
		case settings::bind_kind_t::toggle:
			value = "1";
			break;
		case settings::bind_kind_t::hold_on:
			mode  = custom_actions::mode_t::hold;
			value = "1";
			break;
		case settings::bind_kind_t::hold_off:
			mode  = custom_actions::mode_t::hold;
			value = "0";
			break;
		case settings::bind_kind_t::values:
			value = settings::value_text( pair.m_second );
			break;
		case settings::bind_kind_t::hold_second:
			mode  = custom_actions::mode_t::hold;
			value = settings::value_text( pair.m_second );
			break;
		case settings::bind_kind_t::hold_first:
			mode  = custom_actions::mode_t::hold;
			value = settings::value_text( pair.m_first );
			break;
		}

		return action_part( row_label( name ), mode, { { target, name, value } }, { } );
	}

	// a scroll alias: jump, or use when useswap traded the two on that direction.
	part_t Planner::scroll_part( const srconfigs_alias_t& alias ) const {
		const bool invert = svar( "useswap_invert" ) == "1";
		const bool both   = svar( "useswap_both" ) == "1";
		const bool down   = svar( "useswap_down" ) == "1";
		const bool up     = alias.m_kind == srconfigs_word_t::scroll_up;

		// does useswap work this direction?
		const bool  swapped = up ? !down || both : down || both;
		const char* command = invert && swapped ? "+use" : "+jump";

		return key_part( command );
	}

	// sens and lowsens: the sensitivity switched or held at another value.
	part_t Planner::sensitivity_part( const srconfigs_alias_t& alias, const std::string& argument ) const {
		const bool low = alias.m_kind == srconfigs_word_t::lowsens_toggle ||
		                 alias.m_kind == srconfigs_word_t::lowsens_hold;
		const bool hold = alias.m_kind == srconfigs_word_t::sens_hold || alias.m_kind == srconfigs_word_t::lowsens_hold;

		const std::string other = low ? std::string{ "0.01" } : argument;
		if( other.empty( ) )
			return skipped( "It needs the sensitivity to switch to." );

		const settings::bind_kind_t kind = hold ? settings::bind_kind_t::hold_second : settings::bind_kind_t::values;
		return values_part( kind, "sensitivity", cvar_now( "sensitivity" ), other );
	}

	part_t Planner::srconfigs_part( const srconfigs_alias_t& alias, const std::vector< std::string >& words ) const {
		using settings::bind_kind_t;
		const std::vector< std::string > arguments( words.begin( ) + 1, words.end( ) );
		const std::string                argument = arguments.empty( ) ? std::string{ } : arguments[ 0 ];
		switch( alias.m_kind ) {
		case srconfigs_word_t::scroll_up:
		case srconfigs_word_t::scroll_down:
			return scroll_part( alias );

		case srconfigs_word_t::dialogue_toggle:
			return needs( dialogue_row, setting_part( bind_kind_t::toggle, dialogue_row ) );
		case srconfigs_word_t::dialogue_hold:
			return needs( dialogue_row, setting_part( bind_kind_t::hold_off, dialogue_row ) );
		case srconfigs_word_t::funnel_toggle:
			return needs( funnel_row, setting_part( bind_kind_t::toggle, funnel_row ) );
		case srconfigs_word_t::funnel_hold:
			return needs( funnel_row, setting_part( bind_kind_t::hold_on, funnel_row ) );

		case srconfigs_word_t::fullbright_toggle:
		case srconfigs_word_t::fullbright_hold: {
			part_t part = needs( fullbright_row, setting_part( alias.m_kind == srconfigs_word_t::fullbright_toggle
			                                                       ? bind_kind_t::toggle
			                                                       : bind_kind_t::hold_on,
			                                                   fullbright_row ) );
			side( part, brightness_row, svar( fullbright_amount_svar ), "srconfigs' fullbright_amount" );

			return part;
		}

		case srconfigs_word_t::sens_toggle:
		case srconfigs_word_t::sens_hold:
		case srconfigs_word_t::lowsens_toggle:
		case srconfigs_word_t::lowsens_hold:
			return sensitivity_part( alias, argument );

		case srconfigs_word_t::fps30_toggle:
		case srconfigs_word_t::fps30_hold:
			return values_part( alias.m_kind == srconfigs_word_t::fps30_hold ? bind_kind_t::hold_second
			                                                                 : bind_kind_t::values,
			                    "fps_max", cvar_now( "fps_max" ), "30" );

		case srconfigs_word_t::contimes_toggle:
		case srconfigs_word_t::contimes_hold: {
			double lines{ };
			if( !parse_decimal( current( notify_row ), lines ) || lines <= 0.0 )
				lines = 6.0;

			return values_part( alias.m_kind == srconfigs_word_t::contimes_hold ? bind_kind_t::hold_second
			                                                                    : bind_kind_t::values,
			                    notify_row, "0", settings::value_text( lines ) );
		}

		case srconfigs_word_t::slowwalk_toggle:
		case srconfigs_word_t::slowwalk_hold: {
			part_t     part = slow_walk_part( alias.m_kind == srconfigs_word_t::slowwalk_toggle );
			double     speed{ };
			const bool given = !argument.empty( ) && parse_decimal( argument, speed );

			if( given && speed >= 0.0 && speed < walk_speed )
				side( part, slow_speed_row, settings::value_text( std::round( speed ) ), "the speed in the bind" );

			return part;
		}

		case srconfigs_word_t::toggleduck:
			return action_part( "Toggle duck", custom_actions::mode_t::toggle,
			                    { { step_kind_t::game_action, "+duck", {} } }, "srconfigs' toggleduck" );

		case srconfigs_word_t::swapsplit: {
			part_t            part       = key_part( coop::switch_command );
			const std::string fullscreen = player_svar( solocoop_fullscreen_svar );
			if( !fullscreen.empty( ) )
				side( part, split_screen_row, fullscreen == "1" ? "1" : "0", "srconfigs' solocoop_fullscreen" );

			return part;
		}

		case srconfigs_word_t::viewsnap_next:
			return key_part( "p2sr_snap next" );
		case srconfigs_word_t::viewsnap_prev:
			return key_part( "p2sr_snap prev" );
		case srconfigs_word_t::viewsnap_reset:
			return key_part( "p2sr_snap reset" );

		case srconfigs_word_t::chat:
			return key_part( chat_command );
		case srconfigs_word_t::do_load:
			if( argument.empty( ) )
				return skipped( "It needs a save to load." );

			return replaced( "load " + cfg_word( argument ), "Load " + argument );
		case srconfigs_word_t::saveload:
			if( argument.empty( ) )
				return skipped( "It needs a save's name." );

			return replaced( "save " + cfg_word( argument ) + "; load " + cfg_word( argument ),
			                 "Save and load " + argument );

		case srconfigs_word_t::useswap_toggle:
		case srconfigs_word_t::useswap_hold:
		case srconfigs_word_t::supershoot_toggle:
		case srconfigs_word_t::supershoot_hold:
			return remap_part( alias );

		case srconfigs_word_t::non_cat_only:
			return skipped( "\"Not in a category\" has no place in the client." );

		// convert( ) unwraps the first three before it comes here.
		case srconfigs_word_t::cm_only:
		case srconfigs_word_t::non_cm_only:
		case srconfigs_word_t::cat_only:
		case srconfigs_word_t::unsupported:
			break;
		}

		return skipped( alias.m_note ? alias.m_note : "The client has nothing like it." );
	}

	// use-swap and supershoot: what the scroll keys do while held or switched on.
	part_t Planner::remap_part( const srconfigs_alias_t& alias ) const {
		const bool useswap = alias.m_kind == srconfigs_word_t::useswap_toggle ||
		                     alias.m_kind == srconfigs_word_t::useswap_hold;
		const bool hold = alias.m_kind == srconfigs_word_t::useswap_hold ||
		                  alias.m_kind == srconfigs_word_t::supershoot_hold;
		const bool down = svar( "useswap_down" ) == "1";
		const bool both = svar( "useswap_both" ) == "1";

		// what the keys do instead.
		std::string does = "+attack";
		if( useswap )
			does = svar( "useswap_invert" ) == "1" ? "+jump" : "+use";
		else if( svar( "supershoot_use_orange" ) == "1" )
			does = "+attack2";

		// which keys: supershoot takes both scroll directions.
		std::vector< std::int32_t > keys;

		if( !useswap || !down || both )
			keys = keys_with( "+scrollup" );

		if( !useswap || down || both ) {
			for( const std::int32_t key : keys_with( "+scrolldown" ) )
				keys.push_back( key );
		}

		if( keys.empty( ) )
			return skipped( "No key is bound to +scrollup or +scrolldown for it to change." );

		// a custom action that rebinds them.
		std::vector< step_t > steps;

		for( const std::int32_t key : keys ) {
			if( steps.size( ) < custom_actions::CustomActions::max_steps )
				steps.push_back( { step_kind_t::key_remap, settings::engine_key_name( key ), does } );
		}

		return action_part( useswap ? "Use-swap" : "Supershoot",
		                    hold ? custom_actions::mode_t::hold : custom_actions::mode_t::toggle, steps,
		                    std::string{ "srconfigs' " } + alias.m_word );
	}

	// cm_only and its kind: the command they wrap, in that place.
	part_t Planner::only_part( const srconfigs_alias_t& alias, const std::vector< std::string >& words,
	                           std::int32_t code, settings::condition_t place, std::size_t depth ) {
		std::size_t           first = 1;
		settings::condition_t where{ };

		if( alias.m_kind == srconfigs_word_t::cm_only )
			where = settings::only_in::challenge_mode;
		else if( alias.m_kind == srconfigs_word_t::non_cm_only )
			where = settings::only_in::fullgame;
		else if( words.size( ) < 2 || !category_where( words[ 1 ], where ) )
			return skipped( "The client has no place for this category." );
		else
			first = 2;

		if( words.size( ) <= first )
			return skipped( "It wraps no command." );

		// +cm_only jump is cm_only +jump.
		std::vector< std::string > inner( words.begin( ) + static_cast< std::ptrdiff_t >( first ), words.end( ) );

		if( words[ 0 ][ 0 ] == '+' )
			inner[ 0 ] = "+" + inner[ 0 ];

		return convert( inner, code, place | where, depth + 1 );
	}

	// Slow walk is a key held on Keys & mouse, never a switch: a
	// SAR switch for it comes over as that key, and the review says so.
	part_t Planner::slow_walk_part( bool switched ) const {
		const std::string bind = settings::setting_bind( settings::bind_kind_t::hold_on, slow_walk_row );
		return needs( slow_speed_row,
		              replaced( bind, switched ? "Slow walk \xC2\xB7 held, as the client has no switch for it"
		                                       : "Slow walk \xC2\xB7 On while held" ) );
	}

	part_t Planner::needs( const char* setting, part_t part ) const {
		return row( step_kind_t::setting, setting ) ? part : skipped( "The client's row for it isn't available here." );
	}

	// a plain setting that goes with a bind (Fullbright's brightness).
	void Planner::side( part_t& part, const char* setting, const std::string& value, const char* from ) const {
		setting_change_t change;

		if( !value.empty( ) && make_change( { step_kind_t::setting, setting, value }, from, change ) ) {
			change.m_follows = true;
			part.m_side.push_back( change );
		}
	}
}
