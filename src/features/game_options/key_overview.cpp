#include "key_overview.h"

#include "game_options_model.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"

namespace p2sr::game_options {
	namespace {
		// labels joined for a note: "Use, Duck".
		std::string joined( const std::vector< std::string >& labels, std::size_t skip ) {
			std::string out;
			for( std::size_t index = 0; index < labels.size( ); ++index ) {
				if( index == skip )
					continue;
				out += ( out.empty( ) ? "" : ", " ) + labels[ index ];
			}

			return out;
		}

		// notes go one after the other, each a sentence.
		void add_note( std::string& note, const std::string& text ) {
			note += ( note.empty( ) ? "" : ". " ) + text;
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

				remap = { settings::key_named( found.m_row.c_str( ) ), found.m_value, action.m_id, step, action.m_name };
				return true;
			}
		}

		return false;
	}

	std::vector< key_job_t > key_jobs( const bind_table_t& binds, const std::vector< key_remap_t >& remaps, job_label_fn_t label, void* context ) {
		std::vector< key_job_t > jobs;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			// the key's bind, a job per part, each named as Controls names it.
			const std::vector< std::string > parts = settings::bind_parts( binds.m_commands[ static_cast< std::size_t >( code ) ].data( ) );
			std::vector< std::string >       labels;
			std::vector< std::string >       names;  // the actions that remap the key
			const std::size_t                first = jobs.size( );
			for( const std::string& part : parts ) {
				key_job_t job;
				job.m_code    = code;
				job.m_command = part;
				std::string named;
				bool        own{ };
				const bool  row = label && label( context, part, named, own );
				if( named.empty( ) )
					named = part;

				settings::bind_kind_t kind{ };
				std::string           setting;
				if( !own && settings::parse_setting_bind( part.c_str( ), kind, setting ) ) {
					settings::value_pair_t pair;
					job.m_source = key_source_t::setting;
					job.m_target = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair ) ? pair.m_name : setting;
					job.m_what   = named;
					job.m_where  = "Settings row";
				} else if( !own && custom_actions::parse_action_bind( part.c_str( ), job.m_action ) ) {
					job.m_source = key_source_t::action;
					job.m_what   = "Custom action " + named;
					job.m_where  = "Custom actions";
				} else {
					job.m_source = key_source_t::game;
					job.m_target = row ? part : "";
					job.m_what   = named;
					job.m_where  = row ? "Controls" : "Console or cfg";
				}
				labels.push_back( job.m_what );
				jobs.push_back( std::move( job ) );
			}
			for( const key_remap_t& remap : remaps ) {
				if( remap.m_code == code )
					names.push_back( remap.m_name );
			}

			// one key doing several things: each says what else it does.
			for( std::size_t index = 0; index < parts.size( ); ++index ) {
				key_job_t& job = jobs[ first + index ];
				if( parts.size( ) > 1 )
					add_note( job.m_note, "Also does " + joined( labels, index ) );
				if( !names.empty( ) )
					add_note( job.m_note, "Remapped while " + joined( names, names.size( ) ) + ( names.size( ) > 1 ? " are on" : " is on" ) );
			}

			// a remap takes the key's place while its action is on.
			std::size_t remap_index{ };
			for( const key_remap_t& remap : remaps ) {
				if( remap.m_code != code )
					continue;

				key_job_t job;
				job.m_code    = code;
				job.m_source  = key_source_t::remap;
				job.m_command = remap.m_command;
				job.m_action  = remap.m_action;
				job.m_step    = remap.m_step;
				std::string named;
				bool        own{ };
				if( !label || !label( context, remap.m_command, named, own ) || named.empty( ) )
					named = remap.m_command;
				job.m_what  = named + " while " + remap.m_name + " is on";
				job.m_where = "Custom actions";
				if( !labels.empty( ) )
					add_note( job.m_note, "Replaces " + joined( labels, labels.size( ) ) + " while on" );
				if( names.size( ) > 1 )
					add_note( job.m_note, "Also remapped by " + joined( names, remap_index ) );
				++remap_index;
				jobs.push_back( std::move( job ) );
			}
		}

		return jobs;
	}
}
