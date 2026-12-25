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

		// where its value is.
		sdk::ConVar& value_of( sdk::ConVar* variable ) noexcept {
			return variable->m_pParent ? *variable->m_pParent : *variable;
		}

		void set_value( sdk::ConVar& variable, float value ) noexcept {
			variable.m_fValue = value;
			variable.m_nValue = static_cast< int >( value );
		}
	}

	bool Rush::install( ) {
		return m_mute.install( );
	}

	void Rush::connect( const speed_variables_t& variables ) noexcept {
		m_variables = variables;
	}

	void Rush::remove( ) {
		m_reasons = 0;
		m_wait    = { };
		follow_speed( );
		change_frame( 0.0f );
		m_mute.remove( );
		connect( { } );
	}

	void Rush::set( rush_t reason, bool rushes ) {
		const bool by_speed = reason != rush_t::demo_skip;
		if( rushes == goes( reason ) || ( by_speed && !connected( ) ) )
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

	void Rush::step( std::int32_t ticks, float interval ) noexcept {
		// host_framerate's 0 is the frame's own time, so standing still is next to nothing.
		constexpr float nothing{ 0.0001f };

		if( !connected( ) )
			return;

		// at the speed the player picked.
		change_speed( false );

		const float picked  = value_of( m_variables.m_timescale ).m_fValue;
		const float seconds = static_cast< float >( ticks ) * interval;

		change_frame( ticks > 0 && picked > 0.0f ? seconds / picked : nothing );
	}

	void Rush::frame( const DemoPlayer& demo_player ) {
		change_frame( 0.0f );

		if( goes( rush_t::demo_skip ) && !demo_player.skipping( ) )
			set( rush_t::demo_skip, false );

		if( m_mute.sound_came_back( ) )
			console_detail( "[p2sr] rush: the sound is back, %llu channel paints silenced so far\n",
			                silenced( m_mute ) );
	}

	void Rush::follow_speed( ) noexcept {
		// a held start goes by steps instead.
		const bool to_start = goes( rush_t::run_start ) && m_wait.m_rushes && !m_wait.m_held;
		const bool to_point = goes( rush_t::takeover ) && !m_wait.m_waits;

		change_speed( to_start || to_point );
	}

	// the values alone, as sv_bonus_challenge's in LevelInit: nothing is said about them, and they are back before
	// the player has the game again.
	void Rush::change_speed( bool fast ) noexcept {
		if( fast == m_fast )
			return;

		sdk::ConVar& timescale = value_of( m_variables.m_timescale );

		if( fast )
			m_speed_before = timescale.m_fValue;

		// one set meanwhile stays.
		if( fast || timescale.m_fValue == speed )
			set_value( timescale, fast ? speed : m_speed_before );

		m_fast = fast;
		allow_changes( );
	}

	void Rush::change_frame( float seconds ) noexcept {
		if( seconds == m_frame )
			return;

		sdk::ConVar& frame = value_of( m_variables.m_frame );

		if( m_frame == 0.0f )
			m_frame_before = frame.m_fValue;

		// one set meanwhile stays.
		if( m_frame == 0.0f || frame.m_fValue == m_frame )
			set_value( frame, seconds == 0.0f ? m_frame_before : seconds );

		m_frame = seconds;
		allow_changes( );
	}

	// the engine heeds them only with sv_cheats, which a challenge mode start has off. its text stays what it was last
	// set to, also meanwhile.
	void Rush::allow_changes( ) noexcept {
		sdk::ConVar& cheats = value_of( m_variables.m_cheats );

		set_value( cheats, m_fast || m_frame != 0.0f ? 1.0f : static_cast< float >( std::atoi( cheats.GetString( ) ) ) );
	}

}
