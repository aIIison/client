#include "button_stick.h"

#include "console.h"
#include "server/edict.h"

#include <cstdio>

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

	bool ButtonStick::watches( ) const {
		void* const context = m_sources.m_context;

		// practising in split screen?
		if( !m_sources.m_active( context ) || m_sources.m_partner( context ) != coop_partner_t::splitscreen )
			return false;

		// a run that plays orange already does what it did.
		return m_sources.m_recorded( context ) != orange_player && !m_sources.m_run_plays( context );
	}

	void ButtonStick::find_buttons( ) {
		m_buttons.clear( );

		for( std::int32_t index = 0; index < static_cast< std::int32_t >( sdk::MAX_EDICTS ); ++index ) {
			floor_button_t button{ };
			if( m_sources.m_button( m_sources.m_context, index, button ) )
				m_buttons.push_back( { index, {} } );
		}
	}

	void ButtonStick::on_tick( std::int32_t tick ) {
		if( !watches( ) )
			return;

		// a level's start, a restart, a loaded savestate or a time it didn't watch: afresh.
		if( tick != m_last_tick + 1 )
			find_buttons( );

		m_last_tick = tick;

		for( button_t& button : m_buttons ) {
			floor_button_t now{ };
			if( !m_sources.m_button( m_sources.m_context, button.m_index, now ) )
				continue;

			// did orange just hop off it?
			if( !button.m_watch.hop_ended( who_is_on( now ) ) )
				continue;

			if( !m_sources.m_tap( m_sources.m_context, button.m_index, orange_player ) )
				continue;

			++m_sticks;
			console_detail( "[p2sr] button stick: floor button %d pressed and released at once, tick %d\n",
			                button.m_index, tick );
		}
	}

	void ButtonStick::status( char* text, std::size_t size ) const {
		if( watches( ) )
			std::snprintf( text, size, "watches %u floor buttons, %u sticks", static_cast< unsigned >( m_buttons.size( ) ),
			               static_cast< unsigned >( m_sticks ) );
		else
			std::snprintf( text, size, "nothing watched, %u sticks", static_cast< unsigned >( m_sticks ) );
	}
}
