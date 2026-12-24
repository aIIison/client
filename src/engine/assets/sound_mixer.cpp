#include "sound_mixer.h"

namespace p2sr {

	bool sound_mixer_t::find( ) {
		const Address stop_all = sdk::S_StopAllSounds.find( ).m_address;
		m_lock                 = &sdk::CThreadMutex::Lock;
		m_unlock               = &sdk::CThreadMutex::Unlock;
		if( !stop_all || !m_lock || !m_unlock )
			return false;

		// the globals are operands in the function, and all of them are in the engine's own image.
		const Address mutex    = stop_all.operand( sdk::mixer_globals.m_mutex );
		const Address count    = stop_all.operand( sdk::mixer_globals.m_active );
		const Address list     = stop_all.operand( sdk::mixer_globals.m_active_indices );
		const Address channels = stop_all.operand( sdk::mixer_globals.m_channels );

		const Module engine = sdk::engine( );
		if( !engine.contains( mutex ) || !engine.contains( count, sizeof( int ) ) )
			return false;

		if( !engine.contains( list, sizeof( std::int16_t ) * sdk::max_channels ) ||
		    !engine.contains( channels, sizeof( sdk::channel_t ) * sdk::max_channels ) )
			return false;

		m_mutex        = mutex.as< sdk::CThreadMutex* >( );
		m_channels     = channels.as< sdk::channel_t* >( );
		m_active_count = count.as< const int* >( );
		m_active_list  = list.as< const std::int16_t* >( );

		return true;
	}

}
