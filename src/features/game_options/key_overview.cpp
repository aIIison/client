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
			key_job_t  job;
			key_text_t named;
			job.m_command  = part;
			const bool row = text && text( context, part, named );

			if( named.m_label.empty( ) )
				named.m_label = part;

			job.m_what = named.m_label;

			settings::bind_kind_t kind{ };
			std::string           setting;
			if( !named.m_own && settings::parse_setting_bind( part.c_str( ), kind, setting ) ) {
				settings::value_pair_t pair;
				job.m_source = key_source_t::setting;
				job.m_target = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair )
				                   ? pair.m_name
				                   : setting;
				job.m_where  = named.m_where.empty( ) ? "Settings" : named.m_where;
			} else if( !named.m_own && custom_actions::parse_action_bind( part.c_str( ), job.m_action ) ) {
				job.m_source = key_source_t::action;
				job.m_where  = "Custom action";
			} else {
				job.m_source = key_source_t::game;
				job.m_target = row ? part : "";
				job.m_where  = row ? "Controls" : "Console or cfg";
			}

			return job;
		}
	}

	bool remap_at( const std::vector< custom_actions::action_t >& actions, std::size_t index, key_remap_t& remap ) {
		for( const custom_actions::action_t& action : actions ) {
			for( std::size_t step = 0; step < action.m_steps.size( ); ++step ) {
				const custom_actions::step_t& found = action.m_steps[ step ];
				if( found.m_kind != custom_actions::step_kind_t::key_remap )
					continue;
				if( index-- > 0 )
					continue;

				remap = { settings::key_named( found.m_row.c_str( ) ), found.m_value, action.m_id, step,
				          action.m_name };
				return true;
			}
		}

		return false;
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

	std::vector< bound_key_t > bound_keys( const bind_table_t& binds, const std::vector< key_remap_t >& remaps,
	                                       key_text_fn_t text, void* context ) {
		std::vector< bound_key_t > keys;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			bound_key_t key;
			key.m_code = code;

			for( const std::string& part :
			     settings::bind_parts( binds.m_commands[ static_cast< std::size_t >( code ) ].data( ) ) )
				key.m_jobs.push_back( bind_job( part, text, context ) );

			const std::size_t parts = key.m_jobs.size( );
			std::size_t       actions{ };

			for( const key_remap_t& remap : remaps ) {
				if( remap.m_code != code )
					continue;

				key_job_t  job;
				key_text_t named;
				job.m_source  = key_source_t::remap;
				job.m_command = remap.m_command;
				job.m_action  = remap.m_action;
				job.m_step    = remap.m_step;
				job.m_what    = text && text( context, remap.m_command, named ) && !named.m_label.empty( )
				                    ? named.m_label
				                    : remap.m_command;
				job.m_where   = remap.m_name;
				key.m_jobs.push_back( std::move( job ) );
				++actions;
			}

			if( key.m_jobs.empty( ) )
				continue;

			// the bind's jobs, those set up in one place together, then the remaps.
			for( std::size_t index = 0; index < parts; ++index ) {
				const key_job_t& job  = key.m_jobs[ index ];
				const bool       last = index + 1 == parts || key.m_jobs[ index + 1 ].m_where != job.m_where;
				key.m_what += job.m_what +
				              ( last ? " \xC2\xB7 " + job.m_where + ( index + 1 < parts ? ", " : "" ) : ", " );
			}

			for( std::size_t index = parts; index < key.m_jobs.size( ); ++index ) {
				const key_job_t& job = key.m_jobs[ index ];
				key.m_what += ( key.m_what.empty( ) ? "" : "; " ) + job.m_where + " makes it " + job.m_what +
				              " while on";
			}

			// several jobs on one press, or several actions taking the key.
			if( parts > 1 )
				key.m_note = parts == 2 ? "Both run on each press"
				                        : "All " + std::to_string( parts ) + " run on each press";
			if( actions > 1 )
				key.m_note += ( key.m_note.empty( ) ? "" : ". " ) + std::to_string( actions ) +
				              " custom actions remap it: the one turned on last wins";

			keys.push_back( std::move( key ) );
		}

		std::stable_sort( keys.begin( ), keys.end( ), []( const bound_key_t& left, const bound_key_t& right ) {
			return key_rank( left.m_code ) < key_rank( right.m_code );
		} );

		return keys;
	}
}
