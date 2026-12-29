#include "rush.h"

#include "console.h"
#include "demo_player.h"
#include "console_commands.h"
#include "report.h"
#include "ticks.h"

#include <cstdlib>

namespace p2sr {

	namespace {
		// for %llu.
		unsigned long long silenced( const MixerMute& mute ) noexcept {
			return mute.silenced_count( );
		}

		void set_value( sdk::ConVar& variable, float value ) noexcept {
			variable.m_fValue = value;
			variable.m_nValue = static_cast< int >( value );
		}
	}

	bool Rush::install( sdk::IEngineSound* sound ) {
		return m_mute.install( sound );
	}

	void Rush::connect( const speed_variables_t& variables ) noexcept {
		m_variables = variables;
	}

	void Rush::remove( ) {
		m_reasons = 0;
		m_wait    = { };
		m_step    = 0.0f;
		follow_speed( );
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
		if( !connected( ) )
			return;

		m_step = seconds_of( ticks, interval );
		follow_speed( );
	}

	void Rush::frame( const DemoPlayer& demo_player ) {
		m_step = 0.0f;
		follow_speed( );

		if( goes( rush_t::demo_skip ) && !demo_player.skipping( ) )
			set( rush_t::demo_skip, false );

		if( m_mute.sound_came_back( ) )
			console_detail( "[p2sr] rush: the sound is back, %llu channel paints silenced so far\n",
			                silenced( m_mute ) );
	}

	bool Rush::hurries( ) const noexcept {
		// a held start goes by steps of its own.
		const bool to_start = goes( rush_t::run_start ) && m_wait.m_rushes && !m_wait.m_held;
		const bool to_point = goes( rush_t::takeover ) && !m_wait.m_waits;

		return to_start || to_point;
	}

	void Rush::report( Report& report ) const {
		const char* word = m_frame == 0.0f ? "off" : "stepping";

		if( hurries( ) )
			word = "rushing";

		// the frame setup's record has the seconds each frame counts.
		report.state( "simulation_rush", word );
		report.value( "run_start", goes( rush_t::run_start ) );
		report.value( "takeover", goes( rush_t::takeover ) );
		report.value( "demo_skip", goes( rush_t::demo_skip ) );
		report.value( "start_held", m_wait.m_held );
	}

	void Rush::follow_speed( ) noexcept {
		const float hurried = hurries( ) ? seconds_of( frame_ticks, default_interval_per_tick ) : 0.0f;
		change_frame( m_step != 0.0f ? m_step : hurried );
	}

	// at the speed the player picked.
	float Rush::seconds_of( std::int32_t ticks, float interval ) const noexcept {
		// host_framerate's 0 is the frame's own time, so standing still is next to nothing.
		constexpr float nothing{ 0.0001f };

		const float picked  = m_variables.m_timescale->holder( ).m_fValue;
		const float seconds = static_cast< float >( ticks ) * interval;

		return ticks > 0 && picked > 0.0f ? seconds / picked : nothing;
	}

	// the values alone, as sv_bonus_challenge's in LevelInit: nothing is said about them, and they are back before
	// the player has the game again.
	void Rush::change_frame( float seconds ) noexcept {
		if( seconds == m_frame )
			return;

		sdk::ConVar& frame = m_variables.m_frame->holder( );

		if( m_frame == 0.0f )
			m_frame_before = frame.m_fValue;

		// one set meanwhile stays.
		if( m_frame == 0.0f || frame.m_fValue == m_frame )
			set_value( frame, seconds == 0.0f ? m_frame_before : seconds );

		m_frame = seconds;

		// the engine heeds it only with sv_cheats, which a challenge mode start has off. its text stays what it was last
		// set to, also meanwhile.
		sdk::ConVar& cheats = m_variables.m_cheats->holder( );
		set_value( cheats, m_frame != 0.0f ? 1.0f : static_cast< float >( std::atoi( cheats.GetString( ) ) ) );
	}

}
