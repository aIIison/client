#include "rush.h"

#include "console.h"
#include "demo_player.h"
#include "console_commands.h"

#include <cstdlib>

namespace p2sr {

	namespace {
		// for %llu.
		unsigned long long silenced( const MixerMute& mute ) noexcept {
			return mute.silenced_count( );
		}
	}

	bool Rush::install( const Module& engine, const game::engine_signatures_t& signatures ) {
		return m_mute.install( engine, signatures );
	}

	void Rush::connect( ConVar* timescale, ConVar* cheats ) noexcept {
		m_timescale = timescale;
		m_cheats    = cheats;
	}

	void Rush::remove( ) {
		m_reasons = 0;
		m_wait    = { };
		follow_speed( );
		m_mute.remove( );
		connect( nullptr, nullptr );
	}

	void Rush::set( rush_t reason, bool rushes ) {
		const bool by_speed = reason != rush_t::demo_skip;
		if( rushes == goes( reason ) || ( by_speed && ( !m_timescale || !m_cheats ) ) )
			return;

		const bool rushed = m_reasons != 0;
		m_reasons ^= bit( reason );
		follow_speed( );

		if( rushed == ( m_reasons != 0 ) )
			return;

		m_mute.mute_rush( !rushed );

		if( !rushed )
			console_detail( "[p2sr] rush: the game is muted, %llu channel paints silenced so far\n",
			                silenced( m_mute ) );
	}

	void Rush::wait_for_run( const run_wait_t& wait ) {
		m_wait = wait;
		set( rush_t::run_start, wait.m_rushes || ( wait.m_held && goes( rush_t::run_start ) ) );

		// also when the reasons stay the same.
		follow_speed( );
	}

	void Rush::frame( const DemoPlayer& demo_player ) {
		if( goes( rush_t::demo_skip ) && !demo_player.skipping( ) )
			set( rush_t::demo_skip, false );

		if( m_mute.sound_came_back( ) )
			console_detail( "[p2sr] rush: the sound is back, %llu channel paints silenced so far\n",
			                silenced( m_mute ) );
	}

	void Rush::follow_speed( ) noexcept {
		const bool to_start = goes( rush_t::run_start ) && m_wait.m_rushes;
		const bool to_point = goes( rush_t::takeover ) && !m_wait.m_waits;

		change_speed( to_start || to_point );
	}

	// the values alone, as sv_bonus_challenge's in LevelInit: nothing is said about them, and they are back before
	// the player has the game again. the engine heeds the speed only with sv_cheats, which a challenge mode start has
	// off.
	void Rush::change_speed( bool fast ) noexcept {
		if( fast == m_fast )
			return;

		ConVar* const value  = m_timescale->m_pParent ? m_timescale->m_pParent : m_timescale;
		ConVar* const cheats = m_cheats->m_pParent ? m_cheats->m_pParent : m_cheats;

		if( fast )
			m_speed_before = value->m_fValue;

		// its text stays what it was last set to, also meanwhile.
		cheats->m_nValue = fast ? 1 : std::atoi( cheats->GetString( ) );
		cheats->m_fValue = static_cast< float >( cheats->m_nValue );

		// one set meanwhile stays.
		if( fast || value->m_fValue == speed ) {
			value->m_fValue = fast ? speed : m_speed_before;
			value->m_nValue = static_cast< int >( value->m_fValue );
		}

		m_fast = fast;
	}

}
