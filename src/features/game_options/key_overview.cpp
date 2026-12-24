// "Your keys": each key's jobs, read off its bind and the custom actions.
#include "key_overview.h"

#include "game_options_model.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"

#include <algorithm>

namespace p2sr::game_options {
	namespace {
		// the engine's codes: digits, letters, the mouse buttons and wheel.
		constexpr std::int32_t first_digit{ 1 };
		constexpr std::int32_t last_digit{ 10 };
		constexpr std::int32_t first_letter{ 11 };
		constexpr std::int32_t last_letter{ 36 };

		// a job of the key's bind.
		key_job_t bind_job( const std::string& part, key_text_fn_t text, void* context ) {
			key_job_t job;
			job.m_command = part;

			// its row's name on Keys & mouse, else the command as it is.
			key_text_t named;
			const bool row = text && text( context, part, named );
			job.m_what     = named.m_label.empty( ) ? part : named.m_label;

			// a Settings row's bind.
			settings::bind_kind_t kind{ };
			std::string           setting;
			if( !named.m_own && settings::parse_setting_bind( part.c_str( ), kind, setting ) ) {
				settings::value_pair_t pair;
				const bool             values = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair );
				job.m_source                  = key_source_t::setting;
				job.m_target                  = values ? pair.m_name : setting;
				job.m_where                   = named.m_where.empty( ) ? "Settings" : named.m_where;

				return job;
			}

			if( !named.m_own && custom_actions::parse_action_bind( part.c_str( ), job.m_action ) ) {
				job.m_source = key_source_t::action;
				job.m_where  = "Custom action";
				return job;
			}

			job.m_source = key_source_t::game;
			job.m_target = row ? part : "";
			job.m_where  = row ? "Keys & mouse" : "Console or cfg";

			return job;
		}

		// an action that has the key for itself.
		key_job_t own_job( const custom_actions::action_t& action ) {
			key_job_t job  = action_job( action );
			job.m_own_key  = true;
			job.m_place    = action.m_place;
			job.m_runs_too = action.m_runs_too;

			return job;
		}

		// a custom action's "Key does..." step.
		key_job_t remap_job( const custom_actions::action_t& action, std::size_t step, key_text_fn_t text,
		                     void* context ) {
			const std::string& command = action.m_steps[ step ].m_value;

			key_job_t job;
			job.m_source  = key_source_t::remap;
			job.m_command = command;
			job.m_action  = action.m_id;
			job.m_step    = step;
			job.m_where   = action.m_name;
			job.m_place   = action.m_place;

			key_text_t named;
			const bool row = text && text( context, command, named );
			job.m_what     = row && !named.m_label.empty( ) ? named.m_label : command;

			return job;
		}

		// the actions that have the key for themselves.
		void add_own_jobs( const std::vector< custom_actions::action_t >& actions, bound_key_t& key ) {
			for( const custom_actions::action_t& action : actions ) {
				const std::vector< std::int32_t >& codes = action.m_keys;

				if( std::find( codes.begin( ), codes.end( ), key.m_code ) != codes.end( ) )
					key.m_jobs.push_back( own_job( action ) );
			}
		}

		// the "Key does..." steps on the key.
		void add_remap_jobs( const std::vector< custom_actions::action_t >& actions, key_text_fn_t text, void* context,
		                     bound_key_t& key ) {
			for( const custom_actions::action_t& action : actions ) {
				for( std::size_t step = 0; step < action.m_steps.size( ); ++step ) {
					const custom_actions::step_t& each  = action.m_steps[ step ];
					const bool                    remap = each.m_kind == custom_actions::step_kind_t::key_remap;

					if( remap && settings::key_named( each.m_row.c_str( ) ) == key.m_code )
						key.m_jobs.push_back( remap_job( action, step, text, context ) );
				}
			}
		}

		// an action on the key's bind works in its place, as the bind's other parts run there too.
		void place_bound_actions( const std::vector< custom_actions::action_t >& actions, bound_key_t& key ) {
			for( key_job_t& job : key.m_jobs ) {
				for( const custom_actions::action_t& action : actions ) {
					if( job.m_source != key_source_t::action || job.m_action != action.m_id )
						continue;

					job.m_place    = action.m_place;
					job.m_runs_too = true;
				}
			}
		}

		// the bind's jobs (the first parts), those set up in one place together, then the actions' own and the remaps.
		std::string what_of( const std::vector< key_job_t >& jobs, std::size_t parts ) {
			std::string what;
			for( std::size_t index = 0; index < parts; ++index ) {
				const key_job_t& job  = jobs[ index ];
				const bool       more = index + 1 < parts;
				const bool       last = !more || jobs[ index + 1 ].m_where != job.m_where;

				what += job.m_what;
				if( last )
					what += " \xC2\xB7 " + job.m_where;
				if( more )
					what += ", ";
			}

			for( std::size_t index = parts; index < jobs.size( ); ++index ) {
				const key_job_t& job = jobs[ index ];
				what += what.empty( ) ? "" : "; ";

				if( job.m_source == key_source_t::remap )
					what += job.m_where + " makes it " + job.m_what + " while on";
				else
					what += job.m_what + ", only in " + settings::place_label( job.m_place );
			}

			return what;
		}

		// several jobs on one press, or several actions taking the key.
		std::string note_of( std::size_t parts, std::size_t actions ) {
			std::string note;
			if( parts == 2 )
				note = "Both run on each press";
			else if( parts > 2 )
				note = "All " + std::to_string( parts ) + " run on each press";

			if( actions > 1 )
				note += ( note.empty( ) ? "" : ". " ) + std::to_string( actions ) +
				        " custom actions remap it: the one turned on last wins";

			return note;
		}
	}

	key_job_t action_job( const custom_actions::action_t& action ) {
		key_job_t job;
		job.m_source  = key_source_t::action;
		job.m_command = custom_actions::action_bind( action.m_id );
		job.m_action  = action.m_id;
		job.m_what    = action.m_name;
		job.m_where   = "Custom action";

		return job;
	}

	bool owned( const key_job_t& job ) noexcept {
		return job.m_source != key_source_t::game || !job.m_target.empty( );
	}

	std::int32_t key_rank( std::int32_t code ) noexcept {
		if( code >= first_letter && code <= last_letter )
			return 0;
		if( code >= first_digit && code <= last_digit )
			return 1;

		return code >= settings::key_mouse_1 && code <= settings::key_wheel_down ? 3 : 2;
	}

	std::vector< bound_key_t > bound_keys( const bind_table_t&                            binds,
	                                       const std::vector< custom_actions::action_t >& actions, key_text_fn_t text,
	                                       void* context ) {
		std::vector< bound_key_t > keys;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			bound_key_t key;
			key.m_code = code;

			// what its bind does, then the actions that have it or remap it.
			const char* bind = binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			for( const std::string& part : settings::bind_parts( bind ) )
				key.m_jobs.push_back( bind_job( part, text, context ) );

			const std::size_t parts = key.m_jobs.size( );
			place_bound_actions( actions, key );
			add_own_jobs( actions, key );

			const std::size_t placed = key.m_jobs.size( );
			add_remap_jobs( actions, text, context, key );

			if( key.m_jobs.empty( ) )
				continue;

			key.m_what = what_of( key.m_jobs, parts );
			key.m_note = note_of( parts, key.m_jobs.size( ) - placed );
			keys.push_back( std::move( key ) );
		}

		const auto by_rank = []( const bound_key_t& left, const bound_key_t& right ) {
			return key_rank( left.m_code ) < key_rank( right.m_code );
		};
		std::stable_sort( keys.begin( ), keys.end( ), by_rank );

		return keys;
	}
}
