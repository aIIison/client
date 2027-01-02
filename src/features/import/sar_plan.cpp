#include "sar_planner.h"

#include "bridge/engine_bridge.h"
#include "cfg_text.h"
#include "client.h"
#include "game_options/game_options_screen.h"
#include "game_options/old_keys.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace p2sr::sar_import {
	namespace {
		bool restarts( const part_t& part ) {
			return part.m_kind == part_t::kind_t::replace && part.m_text == restart_command;
		}
	}

	std::string origin_text( const origin_t& origin ) {
		if( origin.m_line == 0 )
			return origin.m_file;

		return origin.m_file + ", line " + std::to_string( origin.m_line );
	}

	origin_t read_origin( const std::string& text ) {
		const std::size_t at = text.rfind( ", line " );
		if( at == std::string::npos )
			return { text, 0 };

		return { text.substr( 0, at ),
		         static_cast< std::size_t >( std::strtoul( text.c_str( ) + at + 7, nullptr, 10 ) ) };
	}

	std::string bind_text( const bind_change_t& change, std::uint32_t action_id ) {
		std::string out;

		for( const std::string& part : change.m_parts ) {
			if( part.empty( ) && change.m_own_key )
				continue;

			const std::string text = part.empty( ) ? custom_actions::action_bind( action_id ) : part;
			out += ( out.empty( ) ? "" : "; " ) + text;
		}

		return out;
	}

	plan_t make_plan( const script_t& script, const reader_t& reader, Client& client, bool all_aliases ) {
		Planner planner{ script, reader, client };
		return planner.make( all_aliases );
	}

	Planner::Planner( const script_t& script, const reader_t& reader, Client& client )
	    : m_script( script ), m_reader( reader ), m_client( client ) {
		const game_options::GameOptionsModel& options = client.get< game_options::GameOptionsScreen >( ).model( );

		m_rows = custom_actions::step_rows( client.config( ), options );
	}

	plan_t Planner::make( bool all_aliases ) {
		m_plan.m_files     = m_script.m_files;
		m_plan.m_srconfigs = m_script.m_srconfigs;

		// the binds first, then what runs outside of them.
		read_binds( );
		plan_binds( );

		if( all_aliases )
			plan_unbound( );

		plan_cvars( );
		plan_svars( );
		plan_loads( );
		plan_triggers( );
		plan_skipped( );
		count_lines( );

		return std::move( m_plan );
	}

	// the counts of the file a line comes from. srconfigs' svars name no file.
	line_counts_t& Planner::counts( const std::string& from ) {
		const bool svar = starts_with( from, "srconfigs' " );

		return m_plan.m_counts[ svar ? "srconfigs/srconfigs.cfg" : lowercase( read_origin( from ).m_file ) ];
	}

	// what every file read changes. the lines that change nothing were counted on the way.
	void Planner::count_lines( ) {
		for( const file_read_t& file : m_script.m_files ) {
			if( file.m_found )
				counts( file.m_name ).m_srconfigs = file.m_srconfigs || file.m_copy;
		}

		for( const bind_change_t& change : m_plan.m_binds )
			++counts( change.m_file ).m_changes;

		for( const setting_change_t& change : m_plan.m_settings )
			++counts( change.m_from ).m_changes;

		for( const action_plan_t& action : m_plan.m_actions )
			++counts( action.m_from ).m_changes;

		for( const place_change_t& change : m_plan.m_places )
			++counts( change.m_from ).m_changes;

		if( m_plan.m_triggers.empty( ) )
			return;

		for( const std::string& file : m_script.m_trigger_files )
			++counts( file ).m_changes;
	}

	const step_row_t* Planner::row( step_kind_t kind, const std::string& name ) const {
		return custom_actions::find_row( m_rows, kind, name );
	}

	// a Settings row or else a game option by that name.
	const step_row_t* Planner::any_row( const std::string& name ) const {
		const step_row_t* found = row( step_kind_t::setting, name );
		return found ? found : row( step_kind_t::option, name );
	}

	std::string Planner::row_label( const std::string& name ) const {
		const step_row_t* found = any_row( name );
		return found ? found->m_label : name;
	}

	std::string Planner::current( const std::string& name ) const {
		const step_row_t* found = any_row( name );
		return found ? found->m_value : std::string{ };
	}

	std::string Planner::cvar_now( const std::string& name ) const {
		const auto found = m_script.m_cvars.find( name );
		if( found != m_script.m_cvars.end( ) )
			return found->second;

		const step_row_t* option = row( step_kind_t::option, name );
		return option ? option->m_value : std::string{ };
	}

	std::string Planner::svar( const char* name ) const {
		const auto found = m_script.m_svars.find( name );
		return found == m_script.m_svars.end( ) ? std::string{ } : found->second;
	}

	// an svar the player set themselves, not srconfigs' default; empty for none.
	std::string Planner::player_svar( const char* name ) const {
		return m_script.m_player_svars.count( name ) ? svar( name ) : std::string{ };
	}

	// a row to a value as a plain change, when the row is there.
	bool Planner::make_change( const step_t& step, const std::string& from, setting_change_t& change ) const {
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
	void Planner::add_change( const setting_change_t& change ) {
		// drop the row's earlier change.
		for( auto at = m_plan.m_settings.begin( ); at != m_plan.m_settings.end( ); ++at ) {
			if( at->m_step.m_kind == change.m_step.m_kind && at->m_step.m_row == change.m_step.m_row ) {
				m_plan.m_settings.erase( at );
				break;
			}
		}

		if( same_value( change.m_before, change.m_step.m_value ) ) {
			// two keys may set the same row from the same line.
			if( m_same.insert( change.m_from + change.m_step.m_row ).second )
				++counts( change.m_from ).m_same;

			return;
		}

		m_plan.m_settings.push_back( change );
	}

	bool Planner::same_value( const std::string& left, const std::string& right ) {
		double first{ }, second{ };
		if( parse_decimal( left, first ) && parse_decimal( right, second ) )
			return std::fabs( first - second ) < 1e-6;

		return left == right;
	}

	void Planner::skip( const std::string& what, const std::string& reason, const std::string& from ) {
		for( const skip_t& known : m_plan.m_skipped ) {
			if( known.m_what == what && known.m_reason == reason )
				return;
		}

		m_plan.m_skipped.push_back( { what, reason, from } );
		++counts( from ).m_lost;
	}

	// every key's bind at the game's next start: the files' binds over
	// the game's.
	void Planner::read_binds( ) {
		// the key's bind: a file's, or else the game's unless unbindall ran.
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
			else if( !m_script.m_unbind_all ) {
				const char* game = m_client.game( ).key_binding( code );
				bind             = game ? game : "";
			}

			if( !trim( bind ).empty( ) )
				m_keys.push_back( { code, bind, file, line } );
		}
	}

	// the keys whose bind holds a word (+scrollup) as one of its commands.
	std::vector< std::int32_t > Planner::keys_with( const char* word ) const {
		std::vector< std::int32_t > codes;

		for( const bound_key_t& key : m_keys ) {
			for( const cfg_command_t& command : split_cfg( key.m_bind ) ) {
				if( equal_without_case( command.m_words[ 0 ], word ) ) {
					codes.push_back( key.m_code );
					break;
				}
			}
		}

		return codes;
	}

	std::string Planner::key_line( std::int32_t code, const std::vector< std::string >& words ) {
		return std::string{ "Key " } + settings::key_display_name( code ) + ": " + join_cfg_words( words );
	}

	// one command of a key's bind and what takes its place; whats gets what the key now does.
	void Planner::add_part( const bound_key_t& key, const cfg_command_t& command, const part_t& part,
	                        bind_change_t& change, std::vector< std::string >& whats, bool& any_skipped ) {
		for( const setting_change_t& side : part.m_side )
			add_change( side );

		switch( part.m_kind ) {
		case part_t::kind_t::keep:
			change.m_parts.push_back( join_cfg_words( command.m_words ) );
			break;

		case part_t::kind_t::skip:
			change.m_parts.push_back( join_cfg_words( command.m_words ) );
			skip( key_line( key.m_code, command.m_words ), part.m_why,
			      key.m_file.empty( ) ? "Game binds" : key.m_file );
			any_skipped = true;
			break;

		case part_t::kind_t::replace:
			// two commands that become one ("do_reset; restart_level") are one.
			if( !listed( change.m_parts, part.m_text ) )
				change.m_parts.push_back( part.m_text );

			if( !listed( whats, part.m_what ) )
				whats.push_back( part.m_what );

			break;

		case part_t::kind_t::action:
			// the key starts the same action already.
			if( change.m_action >= 0 &&
			    part.m_action.m_action == m_plan.m_actions[ static_cast< std::size_t >( change.m_action ) ].m_action )
				break;

			// a second action on the same key stays as it was.
			if( change.m_action >= 0 ) {
				skip( key_line( key.m_code, command.m_words ), "A key starts one custom action.", key.m_file );
				change.m_parts.push_back( join_cfg_words( command.m_words ) );
				break;
			}

			change.m_action  = static_cast< std::int32_t >( m_plan.m_actions.size( ) );
			change.m_own_key = !part.m_action.m_action.m_place.empty( );
			m_plan.m_actions.push_back( part.m_action );
			change.m_parts.emplace_back( );
			whats.push_back( part.m_what );
			break;
		}
	}

	void Planner::plan_binds( ) {
		bool restarts_imported{ };

		for( const bound_key_t& key : m_keys ) {
			bind_change_t change;
			change.m_code                          = key.m_code;
			change.m_before                        = key.m_bind;
			bool                       any_skipped = false;
			std::vector< std::string > whats;

			// what each of its commands becomes.
			const std::vector< cfg_command_t > commands = split_cfg( key.m_bind );
			std::vector< part_t >              parts;

			for( const cfg_command_t& command : commands )
				parts.push_back( convert( command.m_words, key.m_code, settings::only_in::anywhere, 0 ) );

			// a stop beside a restart goes: the client's Restart does it.
			const bool restart = std::any_of( parts.begin( ), parts.end( ), restarts );

			for( std::size_t index = 0; index < commands.size( ); ++index ) {
				if( !restart || !part_of_restart( join_cfg_words( commands[ index ].m_words ) ) )
					add_part( key, commands[ index ], parts[ index ], change, whats, any_skipped );
			}

			// nothing of this bind changes.
			if( whats.empty( ) )
				continue;

			// a held command goes last: the engine runs its release from the bind's start.
			std::stable_partition( change.m_parts.begin( ), change.m_parts.end( ),
			                       []( const std::string& part ) { return !part.empty( ) && part[ 0 ] != '+'; } );

			restarts_imported = restarts_imported || restart;

			// say what the key does now.
			for( std::size_t index = 0; index < whats.size( ); ++index )
				change.m_what += ( index ? "; " : "" ) + whats[ index ];

			if( any_skipped )
				change.m_what += "; the rest stays";

			change.m_file = key.m_file;
			change.m_line = key.m_line;
			m_plan.m_binds.push_back( std::move( change ) );
		}

		// a key that restarted only the level starts a whole run again from now on.
		if( restarts_imported )
			m_plan.m_notes.emplace_back( game_options::restart_moved_text );
	}

	// the player's svars and cvars, for reading a condition.
	condition_world_t Planner::world( ) const {
		condition_world_t out;
		out.m_svars = &m_script.m_svars;
		out.m_cvars = &m_script.m_cvars;

		return out;
	}

	void Planner::plan_triggers( ) {
		if( m_script.m_triggers.empty( ) )
			return;

		std::string error;

		if( !triggers::import_sar( m_script.m_triggers.data( ), m_script.m_triggers.size( ), m_plan.m_triggers,
		                           error ) ) {
			m_plan.m_triggers.clear( );
			skip( "Trigger sets", "They couldn't be read: " + error + ".", "sar_speedrun_cc_start" );
		}
	}

	void Planner::plan_skipped( ) {
		// what the reader already gave a reason for.
		for( const note_t& note : m_script.m_skipped ) {
			if( note.m_srconfigs )
				++m_srconfigs_skipped;
			else
				skip( note.m_what, note.m_reason, origin_text( note.m_origin ) );
		}

		if( m_srconfigs_skipped )
			m_plan.m_skipped.push_back(
			    { "srconfigs' own setup (" + std::to_string( m_srconfigs_skipped ) + " lines)",
			      "Category detection, toasts, ghost servers and demo names: the client does what runs need of "
			      "these itself. Its viewsnap routes are built into the client.",
			      "srconfigs/" } );

		// srconfigs' mtriggers/ is a separate download the client ships already.
		for( const file_read_t& file : m_script.m_files ) {
			if( !file.m_found && !starts_without_case( file.m_name.c_str( ), "mtriggers/" ) )
				skip( "exec " + file.m_name, "The file isn't there.", file.m_name );
		}
	}
}
