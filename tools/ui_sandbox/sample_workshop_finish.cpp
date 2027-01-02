#include "sample_workshop_finish.h"

#include "components.h"
#include "events.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "sandbox_common.h"
#include "text.h"

#include <cstdint>

namespace p2sr::sandbox {
	namespace {
		constexpr const char* short_map{ "workshop/1789036384593120/gel_and_lasers" };
		constexpr const char* long_map{
		    "workshop/11265193750823940116/the_long_way_around_the_old_enrichment_center_part_two_final_v3" };

		// the attempt as the client would hand it over: 24.40 against a PB of 24.85, or what the state changes.
		workshop::result_t make_result( const std::string& state ) {
			const bool    cheated = state == "cheated";
			std::uint32_t cheats  = run_mode::reason_bit( run_mode::reason_t::cheats );

			workshop::result_t result{ };
			copy_text( result.m_map, state == "long" ? long_map : short_map );
			result.m_ticks       = state == "slower" ? 1530 : 1464;
			result.m_previous_pb = state == "first" ? no_time : 1491;
			result.m_not_legal   = cheated ? cheats : 0;
			result.m_from_save   = state == "save";
			result.m_saved       = !cheated && !result.m_from_save;
			result.m_can_go_on   = state != "black";

			return result;
		}
	}

	SampleWorkshopFinish::SampleWorkshopFinish( Client& client, tests::FakeGame& game, SampleWorkshop& page )
	    : m_client( client ), m_game( game ), m_page( page ), m_screen( client.get< workshop::FinishScreen >( ) ) {
	}

	SampleWorkshopFinish::~SampleWorkshopFinish( ) {
		m_screen.remove( );
	}

	bool SampleWorkshopFinish::start( const std::string& state ) {
		m_result = make_result( state );

		// every map on this PC has its next one there. in Popular the second one isn't.
		if( state == "next" || state == "away" ) {
			const std::string map = m_page.play_first( state == "next" ? workshop::list_t::on_this_pc : workshop::list_t::popular );
			copy_text( m_result.m_map, map );
		}

		// the panel needs the Workshop page, which goes in only for those two.
		m_game.enter( m_result.m_map );
		m_client.components( ).install( m_client.get< restart::Restart >( ) );
		m_screen.install( );

		return m_screen.open( m_result );
	}

	void SampleWorkshopFinish::frame( ) {
		m_client.events( ).dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_game.m_state } );
		show_commands( m_client, m_game );

		if( reopens( m_screen.showing( ), m_closed_frames ) )
			m_screen.open( m_result );
	}
}
