#include "custom_actions.h"

#include "demos/demo_stamps.h"
#include "demos/recorded_commands.h"
#include "report.h"
#include "settings/feature_settings.h"
#include "settings/row_places.h"
#include "settings/settings_keys.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <utility>

// a custom action in words, for a demo: a run of it, and what it could do before any. the action's name is the
// player's own, and stays out.
namespace p2sr::custom_actions {
	namespace {
		const char* result_text( pressed_t result ) noexcept {
			switch( result ) {
			case pressed_t::applied:
				return "ran";

			case pressed_t::restored:
				return "ended and put the values back";

			case pressed_t::released:
				return "ended";

			default:
				return "didn't run: this isn't its place";
			}
		}

		std::string trigger_text( const trigger_t& trigger ) {
			if( !trigger.m_player )
				return "by the client itself";

			const char* const key = settings::engine_key_name( trigger.m_key );

			return key ? std::string{ "by key " } + key : "by a command without a key";
		}

		// what a step did as the action ran.
		std::string step_text( const step_t& step, const run_t::step_result_t& result ) {
			const char* const asked = result.m_refused ? " refused" : " asked for";

			switch( step.m_kind ) {
			case step_kind_t::setting:
				return step.m_row + " " + step.m_value + asked + ", now " + result.m_now;

			case step_kind_t::option:
				return step.m_row + " " + step.m_value + asked;

			case step_kind_t::game_action:
				return step.m_row + asked;

			case step_kind_t::key_remap:
				break;
			}

			return "key " + step.m_row + " does " + step.m_value;
		}

		// and as it ended. empty for one that did nothing or stays: a press's rows, and a command that holds nothing.
		std::string end_text( const step_t& step, const run_t::step_result_t& result, bool put_back ) {
			if( result.m_refused )
				return { };

			switch( step.m_kind ) {
			case step_kind_t::setting:
				return put_back ? step.m_row + " put back, now " + result.m_now : "";

			case step_kind_t::option:
				return put_back ? step.m_row + " put back" : "";

			case step_kind_t::game_action:
				return step.m_row[ 0 ] == '+' ? "-" + step.m_row.substr( 1 ) + " asked for" : "";

			case step_kind_t::key_remap:
				break;
			}

			return "key " + step.m_row + " does its own again";
		}

		// "hold, only in coop".
		std::string kind_text( const action_t& action ) {
			const std::string place = settings::place_text( action.m_place );

			return mode_word( action.m_mode ) + ( place.empty( ) ? ", anywhere" : ", only in " + place );
		}

		// -- an action that could run --

		// whether a demo has this command as it is, by the rules for the console's.
		bool told( const std::string& command ) {
			const std::size_t      end = command.find( ' ' );
			const std::string_view all{ command };
			const std::string_view name      = all.substr( 0, end );
			const std::string_view arguments = end == std::string::npos ? std::string_view{ } : all.substr( end + 1 );

			return demos::recorded( name, arguments, 0 ) == demos::recorded_t::whole;
		}

		// what the step does. empty for one that is no run's business.
		std::string ready_step( const step_t& step ) {
			const std::string value = step.m_row + " " + step.m_value;

			switch( step.m_kind ) {
			case step_kind_t::setting:
				return demos::gameplay_setting( step.m_row ) ? value : "";

			case step_kind_t::option:
				return told( value ) ? value : "";

			case step_kind_t::game_action:
				return told( step.m_row ) ? step.m_row : "";

			case step_kind_t::key_remap:
				break;
			}

			return told( step.m_value ) ? "key " + step.m_row + " does " + step.m_value : "";
		}

		// each step that matters for a run, and how many others there are. empty when none does.
		std::string ready_steps( const action_t& action ) {
			std::string text;
			std::size_t others{ };

			for( const step_t& step : action.m_steps ) {
				const std::string said = ready_step( step );

				if( said.empty( ) )
					++others;
				else
					text += ( text.empty( ) ? "" : "; " ) + said;
			}

			if( others && !text.empty( ) )
				text += "; " + std::to_string( others ) + ( others == 1 ? " other step" : " other steps" );

			return text;
		}

		// what the keys of its own do where the player is.
		std::string ready_keys( const action_t& action, const std::vector< action_t >& actions,
		                        const settings::here_t& here ) {
			std::string text;

			for( const std::int32_t code : action.m_keys ) {
				const std::string   key    = settings::engine_key_name( code );
				const std::uint32_t winner = rule_key( actions, code, here ).m_actions.front( );

				if( action.m_runs_too )
					text += ", by key " + key + " beside its other job";
				else if( winner == action.m_id )
					text += ", by key " + key + " instead of its bind";
				else
					text += ", not by key " + key + ", which is for action " + std::to_string( winner );
			}

			return text;
		}

		// null when none of them has it.
		const ready_action_t* with_id( const std::vector< ready_action_t >& actions, std::uint32_t id ) noexcept {
			for( const ready_action_t& action : actions ) {
				if( action.m_id == id )
					return &action;
			}

			return nullptr;
		}
	}

	// "ran, by key F; press, anywhere: cl_fov 105 asked for; +duck asked for".
	std::string run_text( const run_t& run ) {
		const action_t& action = *run.m_action;

		// what the action is.
		std::string text = std::string{ result_text( run.m_result ) } + ", " + trigger_text( run.m_trigger ) + "; ";
		text += kind_text( action );

		// what each step did.
		const char* separator = ": ";

		for( std::size_t index = 0; index < run.m_steps.size( ); ++index ) {
			const step_t&               step     = action.m_steps[ index ];
			const run_t::step_result_t& result   = run.m_steps[ index ];
			const bool                  started  = run.m_result == pressed_t::applied;
			const bool                  put_back = run.m_result == pressed_t::restored;

			const std::string said = started ? step_text( step, result ) : end_text( step, result, put_back );

			if( said.empty( ) )
				continue;

			text += separator + said;
			separator = "; ";
		}

		return text;
	}

	// "can run, by key f instead of its bind; hold, only in coop: +duck; key MWHEELUP does +jump; 1 other step".
	std::vector< ready_action_t > ready_actions( const std::vector< action_t >& actions, const settings::here_t& here ) {
		std::vector< ready_action_t > ready;

		for( const action_t& action : actions ) {
			if( !works_here( action.m_place, here ) )
				continue;

			const std::string steps = ready_steps( action );
			if( steps.empty( ) )
				continue;

			const std::string keys = ready_keys( action, actions, here );
			ready.push_back( { action.m_id, "can run" + keys + "; " + kind_text( action ) + ": " + steps } );
		}

		return ready;
	}

	void CustomActions::find_ready( ) {
		demos::DemoStamps&                  demos  = get< demos::DemoStamps >( );
		const settings::here_t&             here   = get< settings::FeatureSettings >( ).here( );
		const std::vector< ready_action_t > before = std::exchange( m_ready, ready_actions( m_actions, here ) );

		for( const ready_action_t& gone : before ) {
			if( !with_id( m_ready, gone.m_id ) )
				demos.action_ran( gone.m_id, not_ready_text );
		}

		for( const ready_action_t& now : m_ready ) {
			const ready_action_t* const old = with_id( before, now.m_id );

			if( !old || old->m_text != now.m_text )
				demos.action_ran( now.m_id, now.m_text );
		}
	}

	// the actions that are on, and how many could run. what each of those does, and what one did as it ran, are records
	// of their own (docs/verification.md, 0x83).
	void CustomActions::report( Report& report ) const {
		// room for the most there can be, each with its comma.
		char        ids[ max_actions * 11 + 1 ]{ };
		std::size_t size{ };

		for( const active_t& active : m_active ) {
			const int written = std::snprintf( ids + size, sizeof( ids ) - size, size ? ",%u" : "%u", active.m_id );
			size              = std::min( size + static_cast< std::size_t >( written ), sizeof( ids ) - 1 );
		}

		report.state( "custom_actions", m_active.empty( ) ? "none" : "active" );
		report.value( "count", static_cast< int >( m_active.size( ) ) );
		report.value( "actions", ids );
		report.value( "can_run", static_cast< int >( m_ready.size( ) ) );

		m_remaps.report( report );
	}
}
