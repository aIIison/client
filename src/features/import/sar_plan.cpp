#include "sar_plan.h"

#include "cfg_text.h"
#include "game_options/remembered_cvar.h"
#include "sar_condition.h"
#include "sar_tables.h"
#include "settings/setting_binds.h"
#include "settings/session_rows.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace p2sr::sar_import {
	namespace {
		using custom_actions::step_kind_t;
		using custom_actions::step_row_t;
		using custom_actions::step_t;
		using custom_actions::value_kind_t;

		std::string number_text( double value ) {
			return settings::value_text( value );
		}

		// the client rows' names the import sets.
		constexpr const char* fullbright_row{ "fullbright" };
		constexpr const char* brightness_row{ "fullbright_brightness" };
		constexpr const char* slow_walk_row{ "slow_walk" };
		constexpr const char* slow_speed_row{ "slow_walk_speed" };
		constexpr const char* funnel_row{ "feature_funnel_into_portals" };
		constexpr const char* dialogue_row{ "feature_dialogue_mute" };
		constexpr const char* split_screen_row{ "feature_ss_fullscreen_active" };
		constexpr const char* notify_row{ "console_notify_lines" };
		constexpr double      normal_speed{ 175.0 };

		// a row a step sets, and whether it only goes with the bind's (the
		// brightness that goes with Fullbright) as a plain setting.
		struct mapped_t {
			step_t m_step;
			bool   m_side{ };
		};

		// what one press of a bind does in the client's terms.
		struct outcome_t {
			std::vector< mapped_t >    m_steps;
			std::vector< std::string > m_presses;   // game actions held: "+jump"
			std::vector< std::string > m_releases;  // and let go of: "-jump"
			std::vector< std::string > m_commands;  // other game commands, with their words
			std::string                m_unmapped;  // why a part can't come over; empty when all can
		};

		std::vector< mapped_t > primary( const outcome_t& outcome ) {
			std::vector< mapped_t > out;

			for( const mapped_t& step : outcome.m_steps ) {
				if( !step.m_side )
					out.push_back( step );
			}

			return out;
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

		// what one part of a key's bind becomes.
		struct part_t {
			enum class kind_t : std::uint8_t {
				keep,     // stays as it is
				replace,  // m_text instead
				action,   // m_action's bind instead
				skip,     // stays, and m_why is listed
			};

			kind_t                          m_kind{ kind_t::keep };
			std::string                     m_text;
			action_plan_t                   m_action;
			std::string                     m_what;
			std::string                     m_why;
			std::vector< setting_change_t > m_side;  // plain settings that go with it
		};

		class Planner {
		public:
			Planner( const script_t& script, const reader_t& reader, const plan_sources_t& sources )
			    : m_script( script ), m_reader( reader ), m_sources( sources ) {
			}

			plan_t make( ) {
				m_plan.m_files     = m_script.m_files;
				m_plan.m_srconfigs = m_script.m_srconfigs;
				read_binds( );
				plan_binds( );
				plan_cvars( );
				plan_svars( );
				plan_loads( );
				plan_triggers( );
				plan_skipped( );

				return std::move( m_plan );
			}

		private:
			// ---- rows ---------------------------------------------------------

			const step_row_t* row( step_kind_t kind, const std::string& name ) const {
				return m_sources.m_rows ? custom_actions::find_row( *m_sources.m_rows, kind, name ) : nullptr;
			}

			// a Settings row or else a game option by that name.
			const step_row_t* any_row( const std::string& name ) const {
				const step_row_t* found = row( step_kind_t::setting, name );
				return found ? found : row( step_kind_t::option, name );
			}

			std::string row_label( const std::string& name ) const {
				const step_row_t* found = any_row( name );
				return found ? found->m_label : name;
			}

			std::string current( const std::string& name ) const {
				const step_row_t* found = any_row( name );
				return found ? found->m_value : std::string{ };
			}

			std::string cvar_now( const std::string& name ) const {
				const auto found = m_script.m_cvars.find( name );
				if( found != m_script.m_cvars.end( ) )
					return found->second;

				std::string value;

				if( m_reader.m_cvar && m_reader.m_cvar( m_reader.m_context, name, value ) )
					return value;

				const step_row_t* option = row( step_kind_t::option, name );
				return option ? option->m_value : std::string{ };
			}

			std::string svar( const char* name ) const {
				const auto found = m_script.m_svars.find( name );
				return found == m_script.m_svars.end( ) ? std::string{ } : found->second;
			}

			// an svar the player set themselves, not srconfigs' default; empty for none.
			std::string player_svar( const char* name ) const {
				return m_script.m_player_svars.count( name ) ? svar( name ) : std::string{ };
			}

			// a row to a value as a plain change, when the row is there.
			bool make_change( const step_t& step, const std::string& from, setting_change_t& change ) const {
				const step_row_t* found = row( step.m_kind, step.m_row );
				if( !found )
					return false;

				change                = { };
				change.m_step         = step;
				change.m_label        = found->m_label;
				change.m_where        = found->m_where;
				change.m_before       = found->m_value;
				change.m_before_label = custom_actions::value_label( *found, found->m_value );
				change.m_after_label  = custom_actions::value_label( *found, step.m_value );
				change.m_from         = from;

				return true;
			}

			// keeps the latest change of each row, unless it changes nothing.
			void add_change( const setting_change_t& change ) {
				for( auto at = m_plan.m_settings.begin( ); at != m_plan.m_settings.end( ); ++at ) {
					if( at->m_step.m_kind == change.m_step.m_kind && at->m_step.m_row == change.m_step.m_row ) {
						m_plan.m_settings.erase( at );
						break;
					}
				}

				if( same_value( change.m_before, change.m_step.m_value ) )
					return;

				m_plan.m_settings.push_back( change );
			}

			static bool same_value( const std::string& left, const std::string& right ) {
				double first{ }, second{ };
				if( parse_decimal( left, first ) && parse_decimal( right, second ) )
					return std::fabs( first - second ) < 1e-6;

				return left == right;
			}

			void skip( const std::string& what, const std::string& reason, const std::string& from ) {
				for( const skip_t& known : m_plan.m_skipped ) {
					if( known.m_what == what && known.m_reason == reason )
						return;
				}

				m_plan.m_skipped.push_back( { what, reason, from } );
			}

			// ---- cvars to rows ------------------------------------------------

			// the client steps for a cvar set to a value; false with why.
			bool map_cvar( const std::string& name, const std::string& value, std::vector< mapped_t >& out,
			               std::string& why ) const {
				double     number{ };
				const bool numeric = parse_decimal( value, number );

				// SAR's own, sar_ and the few it names otherwise (cl_crosshairalpha).
				const sar_cvar_t* known = find_sar_cvar( name );
				if( known || starts_with( name, "sar_" ) ) {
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

					if( !sar_cvar_value( *known, value, { target->m_minimum, target->m_maximum, target->m_whole },
					                     mapped ) ) {
						why = "This value sets nothing in the client.";
						return false;
					}

					out.push_back( { { target->m_kind, known->m_setting, mapped }, false } );
					return true;
				}

				if( name == "sv_player_funnel_into_portals" && numeric ) {
					out.push_back( { { step_kind_t::setting, funnel_row, number != 0.0 ? "1" : "0" }, false } );
					return true;
				}

				if( ( name == "mat_ambient_light_r" || name == "mat_ambient_light_g" ||
				      name == "mat_ambient_light_b" ) &&
				    numeric ) {
					out.push_back( { { step_kind_t::setting, fullbright_row, number > 0.0 ? "1" : "0" }, false } );

					if( number > 0.0 && number <= 1.0 )
						out.push_back( { { step_kind_t::setting, brightness_row, number_text( number ) }, true } );

					return true;
				}

				// Slow walk has no row of its own, only its key: its step
				// makes a bind (one_row) and is no plain change.
				if( ( name == "cl_forwardspeed" || name == "cl_backspeed" || name == "cl_sidespeed" ) && numeric ) {
					out.push_back(
					    { { step_kind_t::setting, slow_walk_row, number < normal_speed ? "1" : "0" }, false } );

					if( number < normal_speed && number >= 0.0 )
						out.push_back(
						    { { step_kind_t::setting, slow_speed_row, number_text( std::round( number ) ) }, true } );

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
			bool cvar_with_more( const effect_t& effect, outcome_t& out ) const {
				const std::vector< cfg_command_t > words = split_cfg( effect.m_value );
				std::vector< mapped_t >            steps;
				std::string                        why;

				if( words.size( ) != 1 || !map_cvar( effect.m_name, words[ 0 ].m_words[ 0 ], steps, why ) )
					return false;

				merge_steps( steps, out );
				return true;
			}

			static void merge_steps( const std::vector< mapped_t >& steps, outcome_t& out ) {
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

			// a press's effects as the client's steps; the same row set twice
			// (mat_ambient_light_r, _g and _b) counts once.
			outcome_t outcome_of( const std::vector< effect_t >& effects ) const {
				outcome_t out;

				for( const effect_t& effect : effects ) {
					if( effect.m_kind == effect_t::kind_t::rebind ) {
						const std::int32_t code = settings::key_named( effect.m_name.c_str( ) );
						if( code == settings::key_none ) {
							if( out.m_unmapped.empty( ) )
								out.m_unmapped = "It binds " + effect.m_name + ", a key the client doesn't know.";

							continue;
						}

						merge_steps(
						    { { { step_kind_t::key_remap, settings::engine_key_name( code ), trim( effect.m_value ) },
						        false } },
						    out );
						continue;
					}

					if( effect.m_kind == effect_t::kind_t::command ) {
						if( effect.m_name[ 0 ] == '+' )
							out.m_presses.push_back( effect.m_name );
						else if( effect.m_name[ 0 ] == '-' )
							out.m_releases.push_back( effect.m_name );
						else if( starts_with( effect.m_name, "sar_" ) || starts_with( effect.m_name, "svar_" ) ||
						         starts_with( effect.m_name, "ghost_" ) || starts_with( effect.m_name, "cond" ) )
							out.m_unmapped = "Runs a SAR command the client has nothing like (" + effect.m_name + ").";
						else if( !cvar_with_more( effect, out ) )
							out.m_commands.push_back( effect.m_value.empty( ) ? effect.m_name
							                                                  : effect.m_name + " " + effect.m_value );

						continue;
					}

					std::vector< mapped_t > steps;
					std::string             why;

					if( !map_cvar( effect.m_name, effect.m_value, steps, why ) ) {
						if( out.m_unmapped.empty( ) )
							out.m_unmapped = why;

						continue;
					}

					merge_steps( steps, out );
				}

				return out;
			}

			// ---- binds --------------------------------------------------------

			// every key's bind at the game's next start: the files' binds over
			// the game's.
			void read_binds( ) {
				for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
					const char* name = settings::engine_key_name( code );
					if( !name )
						continue;

					std::string bind;
					std::string file;
					std::size_t line = 0;

					const auto made = m_script.m_binds.find( lowercase( name ) );
					if( made != m_script.m_binds.end( ) ) {
						bind = made->second.m_command;
						file = made->second.m_origin.m_file;
						line = made->second.m_origin.m_line;
					}
					else if( !m_script.m_unbind_all && m_sources.m_binding ) {
						const char* game = m_sources.m_binding( m_sources.m_context, code );
						bind             = game ? game : "";
					}

					if( !trim( bind ).empty( ) )
						m_keys.push_back( { code, bind, file, line } );
				}
			}

			// the keys whose bind holds a word (+scrollup) as one of its commands.
			std::vector< std::int32_t > keys_with( const char* word ) const {
				std::vector< std::int32_t > codes;

				for( const key_t& key : m_keys ) {
					for( const cfg_command_t& command : split_cfg( key.m_bind ) ) {
						if( equal_without_case( command.m_words[ 0 ], word ) ) {
							codes.push_back( key.m_code );
							break;
						}
					}
				}

				return codes;
			}

			void plan_binds( ) {
				for( const key_t& key : m_keys ) {
					bind_change_t change;
					change.m_code                      = key.m_code;
					change.m_before                    = key.m_bind;
					bool                       changed = false;
					bool                       skipped = false;
					std::vector< std::string > whats;

					for( const cfg_command_t& command : split_cfg( key.m_bind ) ) {
						part_t part = convert( command.m_words, key.m_code, settings::only_in::anywhere, 0 );
						for( const setting_change_t& side : part.m_side )
							add_change( side );

						switch( part.m_kind ) {
						case part_t::kind_t::keep:
							change.m_parts.push_back( join_cfg_words( command.m_words ) );
							break;
						case part_t::kind_t::skip:
							change.m_parts.push_back( join_cfg_words( command.m_words ) );
							skip( std::string{ "Key " } + settings::key_display_name( key.m_code ) + ": " +
							          join_cfg_words( command.m_words ),
							      part.m_why, key.m_file.empty( ) ? "Game binds" : key.m_file );
							skipped = true;
							break;
						case part_t::kind_t::replace:
							change.m_parts.push_back( part.m_text );
							whats.push_back( part.m_what );
							changed = true;
							break;
						case part_t::kind_t::action:
							if( change.m_action >= 0 ) {
								skip( std::string{ "Key " } + settings::key_display_name( key.m_code ) + ": " +
								          join_cfg_words( command.m_words ),
								      "A key starts one custom action.", key.m_file );
								change.m_parts.push_back( join_cfg_words( command.m_words ) );
								break;
							}

							change.m_action = static_cast< std::int32_t >( m_plan.m_actions.size( ) );
							m_plan.m_actions.push_back( part.m_action );
							change.m_parts.emplace_back( );
							whats.push_back( part.m_what );
							changed = true;
							break;
						}
					}

					if( !changed )
						continue;

					// a held command goes last: the engine runs its release from the bind's start.
					std::stable_partition(
					    change.m_parts.begin( ), change.m_parts.end( ),
					    []( const std::string& part ) { return !part.empty( ) && part[ 0 ] != '+'; } );

					for( std::size_t index = 0; index < whats.size( ); ++index )
						change.m_what += ( index ? "; " : "" ) + whats[ index ];

					if( skipped )
						change.m_what += "; the rest stays";

					change.m_file = key.m_file;
					change.m_line = key.m_line;
					m_plan.m_binds.push_back( std::move( change ) );
				}
			}

			static part_t skipped( const std::string& why ) {
				part_t part;
				part.m_kind = part_t::kind_t::skip;
				part.m_why  = why;

				return part;
			}

			static part_t replaced( const std::string& text, const std::string& what ) {
				part_t part;
				part.m_kind = part_t::kind_t::replace;
				part.m_text = text;
				part.m_what = what;

				return part;
			}

			part_t action_part( const std::string& name, custom_actions::mode_t mode, std::vector< step_t > steps,
			                    const std::string& from ) const {
				for( const step_t& step : steps ) {
					if( step.m_kind == step_kind_t::setting && step.m_row == slow_walk_row )
						return skipped(
						    "The client's Slow walk is a key of its own on Controls; a custom action can't hold it." );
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

			std::string action_summary( const custom_actions::action_t& action ) const {
				std::string out = custom_actions::mode_label( action.m_mode );

				for( const step_t& step : action.m_steps ) {
					out += " \xC2\xB7 ";

					switch( step.m_kind ) {
					case step_kind_t::key_remap: {
						const std::int32_t code  = settings::key_named( step.m_row.c_str( ) );
						const char*        label = settings::key_display_name( code );
						out += std::string{ label ? label : step.m_row.c_str( ) } + " does " +
						       action_label( step.m_value );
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

			// a game action as Controls names it ("Jump" for +jump).
			std::string action_label( const std::string& command ) const {
				const step_row_t* found = row( step_kind_t::game_action, command );
				return found ? found->m_label : command;
			}

			// a setting bind, worded as the Controls page does.
			std::string bind_what( settings::bind_kind_t kind, const std::string& setting ) const {
				settings::value_pair_t pair;

				if( settings::number_bind( kind ) && settings::parse_value_pair( setting, pair ) )
					return row_label( pair.m_name ) + " \xC2\xB7 " + settings::values_label( kind, pair );

				return row_label( setting ) + " \xC2\xB7 " + settings::bind_kind_label( kind );
			}

			part_t setting_part( settings::bind_kind_t kind, const std::string& setting ) const {
				return replaced( settings::setting_bind( kind, setting.c_str( ) ), bind_what( kind, setting ) );
			}

			// a number toggling or held between its value now and another.
			part_t values_part( settings::bind_kind_t kind, const std::string& name, const std::string& now,
			                    const std::string& other ) const {
				double first{ }, second{ };

				if( !any_row( name ) )
					return skipped( "The client has no row for " + name + "." );

				if( !parse_decimal( now, first ) || !parse_decimal( other, second ) )
					return skipped( "Its values aren't numbers the client can use." );

				return setting_part( kind, settings::value_pair( { name, first, second } ) );
			}

			// the bind's place, the srconfigs words and SAR's own words, then
			// what an alias or function does when pressed.
			part_t convert( const std::vector< std::string >& words, std::int32_t code, settings::condition_t place,
			                std::size_t depth ) {
				if( words.empty( ) || depth > 8 )
					return skipped( "Too many words wrapped round each other to follow." );

				const std::string word  = lowercase( words[ 0 ] );
				const auto        found = m_script.m_definitions.find( word );

				const bool mine = found != m_script.m_definitions.end( ) && !found->second.m_srconfigs;
				if( !mine && ( m_script.m_srconfigs || found != m_script.m_definitions.end( ) ) ) {
					if( const srconfigs_alias_t* alias = find_srconfigs_alias( word ) ) {
						// this first: it adds the word's own place to place.
						const part_t part = srconfigs_part( *alias, words, code, place, depth );

						return placed( part, place );
					}
				}

				// cond in the bind itself: only a place can come over.
				if( word == "cond" && words.size( ) >= 3 ) {
					condition_node_t  node;
					scope_t           scope;
					condition_world_t world;
					world.m_svars = &m_script.m_svars;
					world.m_cvars = &m_script.m_cvars;

					if( !parse_condition( words[ 1 ], node ) || !condition_scope( node, world, scope ) ||
					    !scope.m_maps.empty( ) )
						return skipped( "Its condition says more than where you play, which a key can't." );

					const auto inner = split_cfg( cfg_body( words, 2 ) );
					if( inner.size( ) != 1 )
						return skipped( "Its condition holds several commands; a custom action has one game action." );

					return convert( inner[ 0 ].m_words, code, place | scope.m_where, depth + 1 );
				}

				// sar_alias cm_only cond "cm": a place to put before a command.
				if( found != m_script.m_definitions.end( ) && found->second.m_sar && !found->second.m_function &&
				    words.size( ) >= 2 ) {
					const std::vector< cfg_command_t > body = split_cfg( found->second.m_body );
					if( body.size( ) == 1 && body[ 0 ].m_words.size( ) == 2 &&
					    equal_without_case( body[ 0 ].m_words[ 0 ], "cond" ) ) {
						std::vector< std::string > inner = body[ 0 ].m_words;
						inner.insert( inner.end( ), words.begin( ) + 1, words.end( ) );

						return convert( inner, code, place, depth + 1 );
					}
				}

				if( found != m_script.m_definitions.end( ) )
					return placed( definition_part( words, code ), place );

				if( starts_with( word, "sar_" ) || starts_with( word, "svar_" ) || word == "conds" ||
				    starts_with( word, "ghost_" ) )
					return skipped( "A SAR command the client has nothing like." );

				// a game command: as it is, or in a custom action for its place.
				part_t part;

				if( place != settings::only_in::anywhere )
					part = replaced( join_cfg_words( words ), join_cfg_words( words ) );

				return placed( part, place );
			}

			// a part with a place: a custom action that holds it.
			part_t placed( part_t part, settings::condition_t place ) const {
				if( place == settings::only_in::anywhere || part.m_kind == part_t::kind_t::skip )
					return part;

				char tag[ 96 ]{ };
				settings::condition_tag( place, tag, sizeof( tag ) );

				if( part.m_kind == part_t::kind_t::action ) {
					part.m_action.m_action.m_condition = place;
					part.m_what += std::string{ ", only in " } + tag;

					return part;
				}

				if( part.m_kind == part_t::kind_t::keep )
					return part;

				// a setting bind becomes the action its kind is.
				settings::bind_kind_t kind{ };
				std::string           setting;
				part_t                out;

				if( settings::parse_setting_bind( part.m_text.c_str( ), kind, setting ) ) {
					settings::value_pair_t pair;
					const bool number = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair );
					const std::string      name   = number ? pair.m_name : setting;
					const step_kind_t      target = row( step_kind_t::setting, name ) ? step_kind_t::setting
					                                                                  : step_kind_t::option;
					custom_actions::mode_t mode{ custom_actions::mode_t::toggle };
					std::string            value;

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
						value = number_text( pair.m_second );
						break;
					case settings::bind_kind_t::hold_second:
						mode  = custom_actions::mode_t::hold;
						value = number_text( pair.m_second );
						break;
					case settings::bind_kind_t::hold_first:
						mode  = custom_actions::mode_t::hold;
						value = number_text( pair.m_first );
						break;
					}

					out = action_part( row_label( name ), mode, { { target, name, value } }, { } );
				}
				else if( part.m_text[ 0 ] == '+' && split_cfg( part.m_text ).size( ) == 1 ) {
					const std::string action = split_cfg( part.m_text )[ 0 ].m_words[ 0 ];
					out                      = action_part( action_label( action ), custom_actions::mode_t::press,
					                                        { { step_kind_t::game_action, action, {} } }, { } );
				}
				else {
					return skipped( std::string{ "Only in " } + tag +
					                " can't hold a game command; a custom action holds settings and one game action." );
				}

				out.m_side                        = part.m_side;
				out.m_action.m_action.m_condition = place;
				out.m_what += std::string{ ", only in " } + tag;

				return out;
			}

			// ---- srconfigs ----------------------------------------------------

			part_t srconfigs_part( const srconfigs_alias_t& alias, const std::vector< std::string >& words,
			                       std::int32_t code, settings::condition_t& place, std::size_t depth ) {
				using settings::bind_kind_t;
				const std::vector< std::string > arguments( words.begin( ) + 1, words.end( ) );
				const std::string                argument  = arguments.empty( ) ? std::string{ } : arguments[ 0 ];
				const bool                       invert    = svar( "useswap_invert" ) == "1";
				const bool                       both      = svar( "useswap_both" ) == "1";
				const bool                       down      = svar( "useswap_down" ) == "1";
				const bool                       swap_up   = !down || both;
				const bool                       swap_down = down || both;

				switch( alias.m_kind ) {
				case srconfigs_word_t::scroll_up:
					return replaced( invert && swap_up ? "+use" : "+jump",
					                 action_label( invert && swap_up ? "+use" : "+jump" ) );
				case srconfigs_word_t::scroll_down:
					return replaced( invert && swap_down ? "+use" : "+jump",
					                 action_label( invert && swap_down ? "+use" : "+jump" ) );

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
					part_t part =
					    needs( fullbright_row,
					           setting_part( alias.m_kind == srconfigs_word_t::fullbright_toggle ? bind_kind_t::toggle
					                                                                             : bind_kind_t::hold_on,
					                         fullbright_row ) );
					side( part, brightness_row, svar( fullbright_amount_svar ), "srconfigs' fullbright_amount" );

					return part;
				}

				case srconfigs_word_t::sens_toggle:
				case srconfigs_word_t::sens_hold:
				case srconfigs_word_t::lowsens_toggle:
				case srconfigs_word_t::lowsens_hold: {
					const bool low = alias.m_kind == srconfigs_word_t::lowsens_toggle ||
					                 alias.m_kind == srconfigs_word_t::lowsens_hold;
					const bool hold = alias.m_kind == srconfigs_word_t::sens_hold ||
					                  alias.m_kind == srconfigs_word_t::lowsens_hold;

					const std::string other = low ? std::string{ "0.01" } : argument;
					if( other.empty( ) )
						return skipped( "It needs the sensitivity to switch to." );

					return values_part( hold ? bind_kind_t::hold_second : bind_kind_t::values, "sensitivity",
					                    cvar_now( "sensitivity" ), other );
				}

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
					                    notify_row, "0", number_text( lines ) );
				}

				case srconfigs_word_t::slowwalk_toggle:
				case srconfigs_word_t::slowwalk_hold: {
					part_t part = slow_walk_part( alias.m_kind == srconfigs_word_t::slowwalk_toggle );
					double speed{ };
					if( !argument.empty( ) && parse_decimal( argument, speed ) && speed >= 0.0 && speed < normal_speed )
						side( part, slow_speed_row, number_text( std::round( speed ) ), "the speed in the bind" );

					return part;
				}

				case srconfigs_word_t::toggleduck:
					return action_part( "Toggle duck", custom_actions::mode_t::toggle,
					                    { { step_kind_t::game_action, "+duck", {} } }, "srconfigs' toggleduck" );

				case srconfigs_word_t::swapsplit: {
					part_t            part       = replaced( "p2sr_switch_robot", "Switch robot" );
					const std::string fullscreen = player_svar( solocoop_fullscreen_svar );
					if( !fullscreen.empty( ) )
						side( part, split_screen_row, fullscreen == "1" ? "1" : "0", "srconfigs' solocoop_fullscreen" );

					return part;
				}

				case srconfigs_word_t::viewsnap_next:
					return replaced( "p2sr_viewsnap next", "Arm next snap" );
				case srconfigs_word_t::viewsnap_prev:
					return replaced( "p2sr_viewsnap prev", "Previous snap" );
				case srconfigs_word_t::viewsnap_reset:
					return replaced( "p2sr_viewsnap reset", "Reset mouse" );

				case srconfigs_word_t::do_reset:
					return replaced( "p2sr_restart", "Restart" );
				case srconfigs_word_t::chat:
					return replaced( "say", "Chat" );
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
				case srconfigs_word_t::supershoot_hold: {
					const bool useswap = alias.m_kind == srconfigs_word_t::useswap_toggle ||
					                     alias.m_kind == srconfigs_word_t::useswap_hold;
					const bool hold = alias.m_kind == srconfigs_word_t::useswap_hold ||
					                  alias.m_kind == srconfigs_word_t::supershoot_hold;

					const bool  orange = !useswap && svar( "supershoot_use_orange" ) == "1";
					std::string does   = useswap ? ( invert ? "+jump" : "+use" ) : ( orange ? "+attack2" : "+attack" );
					std::vector< std::int32_t > keys;

					if( !useswap || swap_up )
						keys = keys_with( "+scrollup" );

					if( !useswap || swap_down ) {
						for( const std::int32_t key : keys_with( "+scrolldown" ) )
							keys.push_back( key );
					}

					if( keys.empty( ) )
						return skipped( "No key is bound to +scrollup or +scrolldown for it to change." );

					std::vector< step_t > steps;

					for( const std::int32_t key : keys ) {
						if( steps.size( ) < custom_actions::CustomActions::max_steps )
							steps.push_back( { step_kind_t::key_remap, settings::engine_key_name( key ), does } );
					}

					return action_part( useswap ? "Use-swap" : "Supershoot",
					                    hold ? custom_actions::mode_t::hold : custom_actions::mode_t::toggle, steps,
					                    std::string{ "srconfigs' " } + alias.m_word );
				}

				case srconfigs_word_t::cm_only:
				case srconfigs_word_t::non_cm_only:
				case srconfigs_word_t::cat_only: {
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
					std::vector< std::string > inner( words.begin( ) + static_cast< std::ptrdiff_t >( first ),
					                                  words.end( ) );

					if( words[ 0 ][ 0 ] == '+' )
						inner[ 0 ] = "+" + inner[ 0 ];

					place |= where;
					return convert( inner, code, settings::only_in::anywhere, depth + 1 );
				}
				case srconfigs_word_t::non_cat_only:
					return skipped( "\"Not in a category\" has no place in the client." );

				case srconfigs_word_t::unsupported:
					break;
				}

				return skipped( alias.m_note ? alias.m_note : "The client has nothing like it." );
			}

			// Slow walk is a key held on Controls, never a switch: a
			// SAR switch for it comes over as that key, and the review says so.
			part_t slow_walk_part( bool switched ) const {
				const std::string bind = settings::setting_bind( settings::bind_kind_t::hold_on, slow_walk_row );
				return needs( slow_speed_row,
				              replaced( bind, switched ? "Slow walk \xC2\xB7 held, as the client has no switch for it"
				                                       : "Slow walk \xC2\xB7 On while held" ) );
			}

			part_t needs( const char* setting, part_t part ) const {
				return row( step_kind_t::setting, setting )
				           ? part
				           : skipped( "The client's row for it isn't available here." );
			}

			// a plain setting that goes with a bind (Fullbright's brightness).
			void side( part_t& part, const char* setting, const std::string& value, const char* from ) const {
				setting_change_t change;

				if( !value.empty( ) && make_change( { step_kind_t::setting, setting, value }, from, change ) ) {
					change.m_follows = true;
					part.m_side.push_back( change );
				}
			}

			// ---- the player's own aliases -------------------------------------

			part_t definition_part( const std::vector< std::string >& words, std::int32_t code ) {
				script_t          copy = m_script;
				Interpreter       player{ copy, m_reader };
				const std::string word = lowercase( words[ 0 ] );
				const std::string name = words[ 0 ];
				const std::string from = origin_text( m_script.m_definitions.at( word ).m_origin );

				if( word[ 0 ] == '+' ) {
					const std::string             key     = " " + std::to_string( code );
					const std::vector< effect_t > pressed = player.press( join_cfg_words( words ) + key );
					bool                          sar     = player.used_sar( );
					std::vector< std::string >    release = words;
					release[ 0 ][ 0 ]                     = '-';
					const std::vector< effect_t > let_go  = player.press( join_cfg_words( release ) + key );
					sar                                   = sar || player.used_sar( );
					const outcome_t down                  = outcome_of( pressed );
					const outcome_t up                    = outcome_of( let_go );

					return hold_part( name.substr( 1 ), down, up, sar, from );
				}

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

				return toggle_part( name, on, off, sar, from );
			}

			// game commands a SAR alias ran: the commands themselves.
			part_t commands_part( const outcome_t& outcome ) const {
				std::string text;

				for( const std::string& command : outcome.m_commands )
					text += ( text.empty( ) ? "" : "; " ) + command;

				for( const std::string& action : outcome.m_presses )
					text += ( text.empty( ) ? "" : "; " ) + action;

				return replaced( text, text );
			}

			part_t press_part( const std::string& name, const outcome_t& outcome, bool sar,
			                   const std::string& from ) const {
				const std::vector< mapped_t > steps = primary( outcome );
				if( !sar && steps.empty( ) )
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

				std::vector< step_t > out;

				for( const mapped_t& step : outcome.m_steps )
					out.push_back( step.m_step );

				for( const std::string& action : outcome.m_presses )
					out.push_back( { step_kind_t::game_action, action, {} } );

				return action_part( name, custom_actions::mode_t::press, out, from );
			}

			part_t toggle_part( const std::string& name, const outcome_t& on, const outcome_t& off, bool sar,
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
				if( steps.size( ) == 1 && back.size( ) == 1 && on.m_presses.empty( ) && !remaps( on ) &&
				    steps[ 0 ].m_step.m_row == back[ 0 ].m_step.m_row ) {
					part_t part = one_row( steps[ 0 ].m_step, back[ 0 ].m_step.m_value, false );
					add_sides( part, on );

					return part;
				}

				if( on.m_presses.size( ) > 1 )
					return skipped( "It holds more than one game action; the rules allow one per key press." );

				std::vector< step_t > out;

				for( const mapped_t& step : on.m_steps )
					out.push_back( step.m_step );

				for( const std::string& action : on.m_presses )
					out.push_back( { step_kind_t::game_action, action, {} } );

				if( out.empty( ) )
					return skipped( "It does nothing the client can do." );

				return action_part( name, custom_actions::mode_t::toggle, out, from );
			}

			part_t hold_part( const std::string& name, const outcome_t& down, const outcome_t& up, bool sar,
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

				if( steps.size( ) == 1 && back.size( ) == 1 && down.m_presses.empty( ) && !remaps( down ) &&
				    steps[ 0 ].m_step.m_row == back[ 0 ].m_step.m_row ) {
					part_t part = one_row( steps[ 0 ].m_step, back[ 0 ].m_step.m_value, true );
					add_sides( part, down );

					return part;
				}

				if( down.m_presses.size( ) > 1 )
					return skipped( "It holds more than one game action; the rules allow one per key press." );

				std::vector< step_t > out;

				for( const mapped_t& step : down.m_steps )
					out.push_back( step.m_step );

				for( const std::string& action : down.m_presses )
					out.push_back( { step_kind_t::game_action, action, {} } );

				if( out.empty( ) )
					return skipped( "It does nothing the client can do." );

				return action_part( name, custom_actions::mode_t::hold, out, from );
			}

			void add_sides( part_t& part, const outcome_t& outcome ) const {
				for( const mapped_t& step : outcome.m_steps ) {
					setting_change_t change;

					if( step.m_side && make_change( step.m_step, "the alias", change ) ) {
						change.m_follows = true;
						part.m_side.push_back( change );
					}
				}
			}

			static bool remaps( const outcome_t& outcome ) {
				for( const mapped_t& step : outcome.m_steps ) {
					if( step.m_step.m_kind == step_kind_t::key_remap )
						return true;
				}

				return false;
			}

			// the key's bind at the game's start, as the files leave it.
			std::string start_bind( const std::string& key ) const {
				const std::int32_t code = settings::key_named( key.c_str( ) );

				for( const key_t& known : m_keys ) {
					if( known.m_code == code )
						return trim( known.m_bind );
				}

				return { };
			}

			// a client action puts a remapped key's own bind back when let go or
			// switched off, so SAR's alias must do the same to come over.
			bool remaps_undone( const outcome_t& on, const outcome_t& off, std::string& why ) const {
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
			part_t one_row( const step_t& step, const std::string& back, bool hold ) const {
				using settings::bind_kind_t;

				if( step.m_kind == step_kind_t::setting && step.m_row == slow_walk_row )
					return step.m_value == "1"
					           ? slow_walk_part( !hold )
					           : skipped( "The client's Slow walk is a key that walks slowly while held." );

				const step_row_t* found = row( step.m_kind, step.m_row );
				if( !found )
					return skipped( "The client has no row for " + step.m_row + "." );

				if( found->m_value_kind == value_kind_t::toggle ) {
					if( !hold )
						return setting_part( bind_kind_t::toggle, step.m_row );

					return setting_part( step.m_value == "1" ? bind_kind_t::hold_on : bind_kind_t::hold_off,
					                     step.m_row );
				}

				if( found->m_value_kind == value_kind_t::number )
					return values_part( hold ? bind_kind_t::hold_second : bind_kind_t::values, step.m_row, back,
					                    step.m_value );

				return skipped( "The client binds only on/off and number rows to a key." );
			}

			// ---- settings -----------------------------------------------------

			void plan_cvars( ) {
				std::map< std::string, bool > kept;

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
						if( !line.m_srconfigs ) {
							if( !sar )
								why = "Only SAR set this, and SAR doesn't run any more; the client has no row for it.";

							skip( line.m_name + " " + line.m_value, why, origin_text( line.m_origin ) );
						}
						else {
							++m_srconfigs_skipped;
						}

						continue;
					}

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
			void plan_svars( ) {
				if( !m_script.m_srconfigs )
					return;

				setting_change_t  change;
				const std::string amount = player_svar( fullbright_amount_svar );
				double            value{ };
				double            number{ };

				if( parse_decimal( amount, value ) && value >= 0.0 && value <= 1.0 &&
				    make_change( { step_kind_t::setting, brightness_row, number_text( value ) },
				                 "srconfigs' fullbright_amount", change ) )
					add_change( change );

				const std::string fullscreen = player_svar( solocoop_fullscreen_svar );
				if( !fullscreen.empty( ) &&
				    make_change( { step_kind_t::setting, split_screen_row, fullscreen == "1" ? "1" : "0" },
				                 "srconfigs' solocoop_fullscreen", change ) )
					add_change( change );

				// the viewsnaps: the player's own values for srconfigs' svars.
				for( const viewsnap_svar_t& known : viewsnap_svars ) {
					const std::string given = player_svar( known.m_svar );

					if( known.m_choice ) {
						plan_route_pick( known.m_svar, given );
						continue;
					}

					if( !known.m_row ) {
						if( !given.empty( ) )
							skip( std::string{ "srconfigs' " } + known.m_svar,
							      "Nothing to set: with Viewsnaps on, a challenge mode load always arms the first "
							      "snap, and nothing else arms at a load.",
							      "" );

						continue;
					}

					const step_row_t* found = any_row( known.m_row );
					if( given.empty( ) || !found )
						continue;

					if( !parse_decimal( given, number ) || ( known.m_number && number <= 0.0 ) )
						continue;

					const std::string text =
					    known.m_number
					        ? number_text( std::clamp( std::round( number ), found->m_minimum, found->m_maximum ) )
					        : ( number != 0.0 ? "1" : "0" );
					if( make_change( { step_kind_t::setting, known.m_row, text },
					                 std::string{ "srconfigs' " } + known.m_svar, change ) )
						add_change( change );
				}
			}

			// a route choice svar's value: the route row offering "<svar>=<value>".
			void plan_route_pick( const char* svar, const std::string& given ) {
				if( given.empty( ) || !m_sources.m_rows )
					return;

				const std::string id = std::string{ svar } + "=" + lowercase( given );

				for( const step_row_t& found : *m_sources.m_rows ) {
					const bool offers =
					    found.m_kind == step_kind_t::setting && settings::route_row( found.m_row.c_str( ) ) &&
					    std::any_of( found.m_choices.begin( ), found.m_choices.end( ),
					                 [ & ]( const custom_actions::row_choice_t& item ) { return item.m_id == id; } );
					setting_change_t change;

					if( offers && make_change( { step_kind_t::setting, found.m_row, id },
					                           std::string{ "srconfigs' " } + svar, change ) )
						add_change( change );
				}
			}

			// ---- values by place ----------------------------------------------

			struct branch_t {
				condition_node_t m_condition;
				std::string      m_command;
			};

			void plan_loads( ) {
				std::vector< std::string >    conditioned;
				std::vector< place_change_t > places;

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

					for( const cfg_command_t& command : split_cfg( load.m_command ) ) {
						std::vector< branch_t > branches;

						if( !load_branches( command.m_words, branches ) ) {
							skip( "sar_on_load " + join_cfg_words( command.m_words ),
							      "SAR couldn't read its condition either.", from );
							continue;
						}

						for( const branch_t& branch : branches )
							load_branch( branch, from, places, conditioned );
					}
				}

				// a switch that is on only in a place is off elsewhere already.
				for( const place_change_t& place : places ) {
					const bool taken = std::find( conditioned.begin( ), conditioned.end( ), place.m_step.m_row ) !=
					                   conditioned.end( );
					if( !( taken && !place.m_normal_off && place.m_place.m_maps.empty( ) &&
					       place.m_step.m_value == "0" ) )
						m_plan.m_places.push_back( place );
				}
			}

			// cond C x: x where C; conds C1 x1 C2 x2 e: x1 where C1, x2 where
			// not C1 and C2, e where neither; a plain command at every load.
			static bool load_branches( const std::vector< std::string >& words, std::vector< branch_t >& branches ) {
				using kind_t           = condition_node_t::kind_t;
				const std::string word = lowercase( words[ 0 ] );
				condition_node_t  always;
				always.m_kind = kind_t::all;

				if( word == "cond" ) {
					branch_t branch;

					if( words.size( ) < 3 || !parse_condition( words[ 1 ], branch.m_condition ) )
						return false;

					branch.m_command = cfg_body( words, 2 );
					branches.push_back( std::move( branch ) );

					return true;
				}

				if( word != "conds" ) {
					branches.push_back( { always, join_cfg_words( words ) } );
					return true;
				}

				condition_node_t before = always;  // none of the earlier held
				std::size_t      index  = 1;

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

				if( index < words.size( ) )
					branches.push_back( { before, words[ index ] } );

				return true;
			}

			void load_branch( const branch_t& branch, const std::string& from, std::vector< place_change_t >& places,
			                  std::vector< std::string >& conditioned ) {
				condition_world_t world;
				world.m_svars = &m_script.m_svars;
				world.m_cvars = &m_script.m_cvars;
				scope_t scope;

				if( !condition_scope( branch.m_condition, world, scope ) ) {
					skip( "sar_on_load " + branch.m_command,
					      "Its condition says more than which maps or where you play.", from );

					return;
				}

				script_t    copy = m_script;
				Interpreter player{ copy, m_reader };

				const outcome_t outcome = outcome_of( player.press( branch.m_command ) );
				if( !outcome.m_unmapped.empty( ) ) {
					skip( "sar_on_load " + branch.m_command, outcome.m_unmapped, from );
					return;
				}

				if( !outcome.m_commands.empty( ) || !outcome.m_presses.empty( ) ) {
					skip( "sar_on_load " + branch.m_command,
					      "It runs game commands at each load, which the client doesn't.", from );

					return;
				}

				const bool anywhere = scope.m_maps.empty( ) && scope.m_where == settings::only_in::anywhere &&
				                      scope.m_category.empty( );

				for( const mapped_t& step : outcome.m_steps ) {
					setting_change_t change;

					if( !make_change( step.m_step, from, change ) )
						continue;

					if( anywhere ) {
						add_change( change );
						continue;
					}

					// a place goes on the row's values by place: a Settings row's
					// switch or number, or a game option the client keeps in a
					// setting of its own (the FPS cap, the fields of view), for
					// maps, where the player plays or a fullgame category (amc,
					// ac and solocoop are coop's full game).
					step_t placed = step.m_step;
					if( placed.m_kind == step_kind_t::option ) {
						for( const game_options::kept_option_t& kept : game_options::kept_options ) {
							if( equal_without_case( placed.m_row, kept.m_option->m_cvar ) )
								placed = { step_kind_t::setting, kept.m_option->m_setting, placed.m_value };
						}
					}

					const bool placeable = placed.m_kind == step_kind_t::setting && m_sources.m_placeable &&
					                       m_sources.m_placeable( m_sources.m_context, placed.m_row.c_str( ) );
					if( !placeable ) {
						skip( "sar_on_load " + branch.m_command,
						      "The client has no row that changes by place for it; set it by hand.", from );
						continue;
					}

					const step_row_t* found = row( step.m_step.m_kind, step.m_step.m_row );
					place_change_t    place;
					place.m_place      = { scope.m_where, scope.m_maps };
					place.m_step       = placed;
					place.m_normal_off = scope.m_maps.empty( ) && step.m_step.m_kind == step_kind_t::setting && found &&
					                     found->m_value_kind == value_kind_t::toggle && step.m_step.m_value == "1";
					place.m_label       = change.m_label;
					place.m_value_label = change.m_after_label;
					place.m_from        = from;
					places.push_back( place );

					if( place.m_normal_off )
						conditioned.push_back( placed.m_row );
				}
			}

			// ---- triggers and the rest ----------------------------------------

			void plan_triggers( ) {
				if( m_script.m_triggers.empty( ) )
					return;

				std::string error;

				if( !triggers::import_sar( m_script.m_triggers.data( ), m_script.m_triggers.size( ), m_plan.m_triggers,
				                           error ) ) {
					m_plan.m_triggers.clear( );
					skip( "Trigger sets", "They couldn't be read: " + error + ".", "sar_speedrun_cc_start" );
				}
			}

			void plan_skipped( ) {
				for( const note_t& note : m_script.m_skipped ) {
					if( note.m_srconfigs )
						++m_srconfigs_skipped;
					else
						skip( note.m_what, note.m_reason, origin_text( note.m_origin ) );
				}

				if( m_srconfigs_skipped )
					skip( "srconfigs' own setup (" + std::to_string( m_srconfigs_skipped ) + " lines)",
					      "Category detection, toasts, ghost servers and demo names: the client does what runs need of "
					      "these itself. Its viewsnap routes are built into the client.",
					      "srconfigs/" );

				// srconfigs' mtriggers/ is a separate download the client ships already.
				for( const file_read_t& file : m_script.m_files ) {
					if( !file.m_found && !starts_without_case( file.m_name.c_str( ), "mtriggers/" ) )
						skip( "exec " + file.m_name, "The file isn't there.", file.m_name );
				}
			}

			struct key_t {
				std::int32_t m_code;
				std::string  m_bind;
				std::string  m_file;  // the file that binds it; empty for the game's own bind
				std::size_t  m_line;
			};

			const script_t&       m_script;
			reader_t              m_reader;
			const plan_sources_t& m_sources;
			plan_t                m_plan;
			std::vector< key_t >  m_keys;
			std::size_t           m_srconfigs_skipped{ };
		};
	}

	std::string origin_text( const origin_t& origin ) {
		if( origin.m_line == 0 )
			return origin.m_file;

		return origin.m_file + ", line " + std::to_string( origin.m_line );
	}

	std::string bind_text( const bind_change_t& change, std::uint32_t action_id ) {
		std::string out;

		for( const std::string& part : change.m_parts ) {
			const std::string text = part.empty( ) ? custom_actions::action_bind( action_id ) : part;
			out += ( out.empty( ) ? "" : "; " ) + text;
		}

		return out;
	}

	plan_t make_plan( const script_t& script, const reader_t& reader, const plan_sources_t& sources ) {
		Planner planner{ script, reader, sources };
		return planner.make( );
	}
}
