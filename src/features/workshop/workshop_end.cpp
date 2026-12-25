#include "workshop_end.h"

#include "bridge/bridge_logic.h"
#include "text.h"

namespace p2sr::workshop {
	namespace {
		// the texts that say that nothing comes after this map.
		constexpr const char* end_texts[]{
		    "@preview_complete_message",
		    "preview_complete_message",
		    "@end_of_playtest_text",
		    "end_of_playtest_text",
		};

		bool end_text( const char* target ) noexcept {
			for( const char* text : end_texts ) {
				if( equal_without_case( target, text ) )
					return true;
			}

			return false;
		}

		// the relay at the exit of nearly every map calls the first, which calls the second.
		bool asks_for_rating( const char* script ) noexcept {
			return contains_without_case( script, "callvote" ) || contains_without_case( script, "RequestMapRating" );
		}
	}

	bool workshop_map( const char* map ) noexcept {
		return starts_without_case( map, "workshop/" );
	}

	// maps and scripts write names and inputs in any case.
	sign_t read_sign( const entity_input_event_t& event ) noexcept {
		const char* const input  = event.m_input_name;
		const char* const target = event.m_target_name;

		if( equal_without_case( input, "RunScriptCode" ) )
			return asks_for_rating( event.m_parameter ) ? sign_t::vote : sign_t::none;

		if( equal_without_case( input, "Display" ) )
			return end_text( target ) ? sign_t::text : sign_t::none;

		if( equal_without_case( input, "ChangeLevel" ) )
			return equal_without_case( target, "@changelevel" ) ? sign_t::change : sign_t::none;

		if( equal_without_case( input, "Fade" ) )
			return equal_without_case( event.m_class_name, "env_fade" ) ? sign_t::fade : sign_t::none;

		return ends_level( event.m_class_name, input ) ? sign_t::way_out : sign_t::none;
	}
}
