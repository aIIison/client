#include "sound_mixer.h"

#include "address.h"
#include "engine_signatures.h"
#include "interfaces/sound.h"

namespace p2sr {

	bool sound_mixer_t::known( const game::engine_signatures_t& signatures ) noexcept {
		const bool mutex_known = signatures.sound_mutex_module && signatures.thread_mutex_lock_export &&
		                         signatures.thread_mutex_unlock_export;

		return mutex_known && signatures.sound_stop_all && signatures.sound_max_channels;
	}

	bool sound_mixer_t::find( const Module& engine, const game::engine_signatures_t& signatures ) {
		if( !engine || !known( signatures ) )
			return false;

		// the mutex's functions, exported by tier0.
		const Module tier0{ signatures.sound_mutex_module };
		if( !tier0 )
			return false;

		m_lock   = tier0.export_function< mutex_fn_t >( signatures.thread_mutex_lock_export );
		m_unlock = tier0.export_function< mutex_fn_t >( signatures.thread_mutex_unlock_export );
		if( !m_lock || !m_unlock )
			return false;

		const Address stop_all = engine.find( signatures.sound_stop_all );
		if( !stop_all )
			return false;

		// the globals are operands in the function, and all of them are in the engine's own image.
		const Address mutex    = stop_all.operand( signatures.xref_sound_stop_all_mutex );
		const Address count    = stop_all.operand( signatures.xref_sound_stop_all_active_count );
		const Address list     = stop_all.operand( signatures.xref_sound_stop_all_active_list );
		const Address channels = stop_all.operand( signatures.xref_sound_stop_all_channels );

		const std::size_t list_size     = sizeof( std::int16_t ) * signatures.sound_max_channels;
		const std::size_t channels_size = sizeof( sdk::channel_t ) * signatures.sound_max_channels;
		if( !engine.contains( mutex ) || !engine.contains( count, sizeof( int ) ) )
			return false;

		if( !engine.contains( list, list_size ) || !engine.contains( channels, channels_size ) )
			return false;

		m_mutex        = mutex.as< void* >( );
		m_channels     = channels.as< sdk::channel_t* >( );
		m_max_channels = signatures.sound_max_channels;
		m_active_count = count.as< const int* >( );
		m_active_list  = list.as< const std::int16_t* >( );

		return true;
	}

}
