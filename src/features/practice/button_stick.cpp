#include "button_stick.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "recorded_partner/recorded_partner.h"
#include "report.h"
#include "server/edict.h"
#include "takeover/takeover.h"

namespace p2sr::practice {
	namespace {
		// orange: the split-screen player, and its entity, after the world and blue.
		constexpr std::int32_t orange_player{ 1 };
		constexpr std::int32_t orange_entity{ 2 };
	}

	// -- one button --

	on_button_t who_is_on( const floor_button_t& button ) noexcept {
		if( button.m_count == 0 )
			return on_button_t::nobody;

		const bool alone = button.m_count == 1 && button.m_first == orange_entity;
		return alone ? on_button_t::orange : on_button_t::others;
	}

	bool HopWatch::hop_ended( on_button_t now ) noexcept {
		const bool one_tick = m_before == on_button_t::nobody && m_last == on_button_t::orange;

		m_before = m_last;
		m_last   = now;

		return one_tick && now == on_button_t::nobody;
	}

	// -- the feature --

	ButtonStick::ButtonStick( )
	    : Feature{ "button_stick",
	               "when you practise orange alone in split screen, a floor button you were on for one tick gets its press "
	               "and its release in the same tick, as happens online" } {
		practice_only( );
	}

	void ButtonStick::install( ) {
		listen< &ButtonStick::on_tick >( );
	}

	bool ButtonStick::plays_orange( ) const {
		if( game( ).coop_partner( ) != coop_partner_t::splitscreen )
			return false;

		// a run that plays orange already does what it did.
		return get< recorded_partner::RecordedPartner >( ).slot( ) != orange_player && !get< takeover::Takeover >( ).plays( );
	}

	bool ButtonStick::read_button( std::int32_t index, floor_button_t& button ) {
		return game( ).floor_button( index, button );
	}

	bool ButtonStick::press_and_release( std::int32_t index ) {
		return game( ).tap_floor_button( index, orange_player );
	}

	void ButtonStick::find_buttons( ) {
		m_buttons.clear( );

		for( std::int32_t index = 0; index < static_cast< std::int32_t >( sdk::MAX_EDICTS ); ++index ) {
			floor_button_t button{ };
			if( read_button( index, button ) )
				m_buttons.push_back( { index, {} } );
		}
	}

	void ButtonStick::on_tick( const server_tick_event_t& event ) {
		if( !plays_orange( ) )
			return;

		// a level's start, a restart, a loaded savestate or a time it didn't watch: afresh.
		if( event.m_tick != m_last_tick + 1 )
			find_buttons( );

		m_last_tick = event.m_tick;

		for( button_t& button : m_buttons ) {
			floor_button_t now{ };
			if( !read_button( button.m_index, now ) )
				continue;

			// did orange just hop off it?
			if( !button.m_watch.hop_ended( who_is_on( now ) ) || !press_and_release( button.m_index ) )
				continue;

			++m_sticks;
			console_detail( "[p2sr] button stick: floor button %d pressed and released at once, tick %d\n",
			                button.m_index, event.m_tick );
		}
	}

	std::string ButtonStick::status( ) const {
		const std::string watched = on( ) && plays_orange( )
		                                ? "watches " + std::to_string( m_buttons.size( ) ) + " floor buttons"
		                                : "nothing watched";

		return "button sticks: " + watched + ", " + std::to_string( m_sticks ) + " sticks";
	}

	void ButtonStick::report( Report& report ) const {
		const bool idle = on( ) && !plays_orange( );
		report.state( "button_stick", idle ? "inactive" : state_word( ) );
	}
}
