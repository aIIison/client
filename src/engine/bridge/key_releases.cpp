#include "key_releases.h"

#include "address.h"
#include "frame_metrics.h"
#include "interface_factory.h"
#include "interfaces/input_system.h"

namespace p2sr {

	KeyReleases* KeyReleases::m_instance{ };

	KeyReleases::~KeyReleases( ) {
		remove( );
	}

	bool KeyReleases::install( const portal2_modules_t& modules ) {
		if( m_instance || !modules.m_input_system )
			return false;

		auto* input_system =
		    static_cast< void*** >( sdk::InterfaceFactory{ modules.m_input_system }.get( sdk::IInputSystem::version ) );
		if( !input_system || !*input_system )
			return false;

		void** slot = *input_system + sdk::IInputSystem::poll_input_state_slot;
		if( !modules.m_input_system.contains( Address{ slot }, sizeof( void* ) ) ||
		    !modules.m_input_system.contains( Address{ *slot }, 1 ) )
			return false;

		m_count    = 0;
		m_instance = this;

		if( !m_poll.install( slot, reinterpret_cast< void* >( &PollInputState ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void KeyReleases::remove( ) {
		m_poll.remove( );
		m_filter = nullptr;
		m_count  = 0;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK KeyReleases::PollInputState( void* self P2SR_EDX ) {
		KeyReleases* releases = m_instance;
		const auto   original = releases ? releases->m_poll.previous< poll_fn_t >( ) : nullptr;
		if( !original )
			return;

		original( self );

		// the moment the input this read brought is in: the frame trace's input time.
		if( releases->m_metrics )
			releases->m_metrics->record_input( );

		auto*     input = static_cast< sdk::IInputSystem* >( self );
		const int count = input->GetEventCount( );

		sdk::InputEvent_t* events = count > 0 ? const_cast< sdk::InputEvent_t* >( input->GetEventData( ) ) : nullptr;
		for( int index = 0; events && index < count; ++index ) {
			// a taken key's press and release become those of no key, before
			// anything else (the game, the releases below) reads them.
			const int type = events[ index ].m_nType;

			if( releases->m_filter &&
			    ( type == sdk::InputEvent_t::button_pressed || type == sdk::InputEvent_t::button_double_clicked ||
			      type == sdk::InputEvent_t::button_released ) &&
			    releases->m_filter( releases->m_filter_context, events[ index ].m_nData,
			                        type != sdk::InputEvent_t::button_released ) )
				events[ index ].m_nData = 0;

			const bool key = type == sdk::InputEvent_t::button_pressed ||
			                 type == sdk::InputEvent_t::button_double_clicked ||
			                 type == sdk::InputEvent_t::button_released;
			if( key && releases->m_count < releases->m_keys.size( ) )
				releases->m_keys[ releases->m_count++ ] = { events[ index ].m_nData,
				                                            type != sdk::InputEvent_t::button_released };
		}
	}

}
