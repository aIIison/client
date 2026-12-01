#pragma once

#include "config.h"

#include <array>
#include <cstddef>
#include <cstdint>

// gameplay hotkeys: a key setting (the engine's key code, as the settings
// screen's bind editor stores it) mapped to an action. The UI backend hands
// over the keys no open screen took; a matched key runs its action and the
// game never sees it. Restart (3.3) is the first user; practice tools and the
// trigger editor bind theirs the same way.
namespace p2sr::hotkeys {
	using action_fn_t = void ( * )( void* context );

	// whether hotkeys may act right now: in a map, with the console closed.
	// (a screen being open is checked before a key gets here.)
	using gate_fn_t = bool ( * )( void* context );

	inline constexpr std::size_t max_bindings{ 16 };

	// key codes the table covers: every bindable code (settings::key_last is 113).
	inline constexpr std::size_t code_count{ 128 };

	class Hotkeys {
	public:
		Hotkeys( ) = default;
		~Hotkeys( );
		Hotkeys( const Hotkeys& )            = delete;
		Hotkeys& operator=( const Hotkeys& ) = delete;

		// follows the key settings through config's listener. gate null means always.
		bool install( Config& config, gate_fn_t gate, void* gate_context );
		void remove( );

		// runs action when the key in key_setting goes down. false when the
		// table is full or the setting isn't there.
		bool bind( setting_id_t key_setting, action_fn_t action, void* context );

		// drops every binding of context.
		void unbind( void* context ) noexcept;

		// a key no screen took, as the engine's code. true when a binding
		// matched (and its action ran on the press): the game doesn't see it.
		// a held key's repeats don't run it again. an unbound code costs one
		// table lookup.
		bool key( std::int32_t code, bool down );

		// runs the action bound to key_setting as its key's press would, gate
		// included, whatever key it holds: for game tests (p2sr_hotkey). false
		// when nothing is bound to it or the gate says no.
		bool press( setting_id_t key_setting );

		// UiBackend's key listener: RmlUi's key identifier to the engine's code.
		static bool on_ui_key( void* context, std::int32_t ui_key, bool down );

		// forgets which keys are down, for when their releases can't arrive
		// (a map load): the next press runs its action again.
		void release_all( ) noexcept {
			m_held = { };
		}

	private:
		struct binding_t {
			setting_id_t m_setting{ invalid_setting };
			action_fn_t  m_action{ };
			void*        m_context{ };
		};

		static void on_setting( void* context, setting_id_t setting );
		void        rebuild( ) noexcept;

		Config*                                m_config{ };
		gate_fn_t                              m_gate{ };
		void*                                  m_gate_context{ };
		std::array< binding_t, max_bindings >  m_bindings{ };
		std::size_t                            m_count{ };
		std::array< std::uint8_t, code_count > m_table{ };  // binding index + 1; 0 is unbound
		std::array< bool, code_count >         m_held{ };   // a matched key is down
	};
}
