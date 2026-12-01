#include "hotkeys/hotkeys.h"

#include "settings/settings_keys.h"

namespace p2sr::hotkeys {
	Hotkeys::~Hotkeys( ) {
		remove( );
	}

	bool Hotkeys::install( Config& config, gate_fn_t gate, void* gate_context ) {
		remove( );
		m_config       = &config;
		m_gate         = gate;
		m_gate_context = gate_context;
		if( !config.add_listener( &on_setting, this ) ) {
			m_config = nullptr;
			return false;
		}
		rebuild( );
		return true;
	}

	void Hotkeys::remove( ) {
		if( m_config )
			m_config->remove_listener( &on_setting, this );
		m_config = nullptr;
		m_count  = 0;
		m_table  = { };
		m_held   = { };
	}

	bool Hotkeys::bind( setting_id_t key_setting, action_fn_t action, void* context ) {
		if( !m_config || !action || key_setting == invalid_setting || m_count >= max_bindings )
			return false;

		m_bindings[ m_count++ ] = { key_setting, action, context };
		rebuild( );
		return true;
	}

	void Hotkeys::unbind( void* context ) noexcept {
		std::size_t kept = 0;
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_bindings[ index ].m_context != context )
				m_bindings[ kept++ ] = m_bindings[ index ];
		}
		m_count = kept;
		rebuild( );
	}

	// the code -> binding table, rebuilt only when a key setting or a binding
	// changes; the first binding of a code wins.
	void Hotkeys::rebuild( ) noexcept {
		m_table = { };
		if( !m_config )
			return;
		for( std::size_t index = m_count; index-- > 0; ) {
			const std::int32_t code = m_config->key( m_bindings[ index ].m_setting );
			if( code > settings::key_none && static_cast< std::size_t >( code ) < code_count )
				m_table[ static_cast< std::size_t >( code ) ] = static_cast< std::uint8_t >( index + 1 );
		}
	}

	void Hotkeys::on_setting( void* context, setting_id_t ) {
		static_cast< Hotkeys* >( context )->rebuild( );
	}

	bool Hotkeys::key( std::int32_t code, bool down ) {
		if( code <= settings::key_none || static_cast< std::size_t >( code ) >= code_count )
			return false;
		const std::uint8_t slot = m_table[ static_cast< std::size_t >( code ) ];
		if( !slot )
			return false;

		// the release of a key we took is ours too.
		bool& held = m_held[ static_cast< std::size_t >( code ) ];
		if( !down ) {
			const bool was_held = held;
			held                = false;
			return was_held;
		}
		if( held )
			return true;
		if( m_gate && !m_gate( m_gate_context ) )
			return false;

		held                     = true;
		const binding_t& binding = m_bindings[ slot - 1u ];
		binding.m_action( binding.m_context );
		return true;
	}

	bool Hotkeys::press( setting_id_t key_setting ) {
		for( std::size_t index = 0; index < m_count; ++index ) {
			const binding_t& binding = m_bindings[ index ];
			if( binding.m_setting != key_setting )
				continue;
			if( m_gate && !m_gate( m_gate_context ) )
				return false;
			binding.m_action( binding.m_context );
			return true;
		}
		return false;
	}

	bool Hotkeys::on_ui_key( void* context, std::int32_t ui_key, bool down ) {
		return static_cast< Hotkeys* >( context )->key( settings::key_from_ui( ui_key ), down );
	}
}
