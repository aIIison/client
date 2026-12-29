#include "custom_actions.h"

#include "settings/row_places.h"
#include "settings/settings_keys.h"

// a run of a custom action in words, for a demo. the action's name is the player's own, and stays out.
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
	}

	// "ran, by key F; press, anywhere: cl_fov 105 asked for; +duck asked for".
	std::string run_text( const run_t& run ) {
		const action_t&   action = *run.m_action;
		const std::string place  = settings::place_text( action.m_place );

		// what the action is.
		std::string text = std::string{ result_text( run.m_result ) } + ", " + trigger_text( run.m_trigger ) + "; ";
		text += mode_word( action.m_mode );
		text += place.empty( ) ? ", anywhere" : ", only in " + place;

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
}
