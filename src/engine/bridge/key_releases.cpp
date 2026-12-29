#include "key_releases.h"

#include "frame_metrics.h"
#include "interface_factory.h"

namespace p2sr {

	namespace {
		// a key's press or release, not a mouse move or an analog value.
		bool of_key( const sdk::InputEvent_t& event ) noexcept {
			return event.m_nType == sdk::IE_ButtonPressed || event.m_nType == sdk::IE_ButtonDoubleClicked ||
			       event.m_nType == sdk::IE_ButtonReleased;
		}
	}

	KeyReleases* KeyReleases::m_instance{ };

	KeyReleases::~KeyReleases( ) {
		remove( );
	}

	bool KeyReleases::install( const portal2_modules_t& modules ) {
		auto* const input_system = sdk::InterfaceFactory{ modules.m_input_system }.get< sdk::IInputSystem >( );
		if( m_instance || !input_system )
			return false;

		m_count       = 0;
		m_given_count = 0;
		m_lost        = 0;
		m_instance    = this;

		if( m_PollInputState.install< &PollInputState >( &input_system->PollInputState, modules.m_input_system ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void KeyReleases::remove( ) {
		m_filter      = nullptr;
		m_count       = 0;
		m_given_count = 0;

		if( m_instance != this )
			return;

		m_PollInputState.remove( );
		m_instance = nullptr;
	}

	void KeyReleases::PollInputState( sdk::IInputSystem* input ) {
		m_PollInputState.original( input );

		if( m_instance )
			m_instance->read_keys( input );
	}

	void KeyReleases::read_keys( sdk::IInputSystem* input ) {
		// the moment the input this read brought is in: the frame trace's input time.
		if( m_metrics )
			m_metrics->record_input( );

		const int count = input->GetEventCount( );

		sdk::InputEvent_t* events = count > 0 ? const_cast< sdk::InputEvent_t* >( input->GetEventData( ) ) : nullptr;
		for( int index = 0; events && index < count; ++index ) {
			sdk::InputEvent_t& event = events[ index ];
			if( !of_key( event ) )
				continue;

			// a taken key's press and release become those of no key, before
			// anything else (the game, the releases below) reads them.
			const bool pressed = event.m_nType != sdk::IE_ButtonReleased;
			if( m_filter && m_filter( m_filter_context, event.m_nData, pressed ) )
				event.m_nData = 0;

			if( m_count < m_keys.size( ) )
				m_keys[ m_count++ ] = { event.m_nData, pressed };
			else
				++m_lost;
		}
	}

}
