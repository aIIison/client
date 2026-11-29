#pragma once

#include "config.h"
#include "events.h"
#include "fullgame.h"
#include "hud/hud.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>

// the fullgame HUD element: the category, the run's time and the last
// split with its delta to the PB, in its own document
// (ui/screens/fullgame/fullgame.rml) and data model ("fullgame"),
// registered with the HUD so it is toggled and placed like the others.
// Hidden in challenge mode, where the CM timer shows. Pushes a value only
// when it changed; nothing allocates per frame.
namespace p2sr::fullgame {
	class FullgameHud {
	public:
		static constexpr const char* element_id{ "fullgame" };
		static constexpr const char* model_name{ "fullgame" };
		static constexpr const char* document{ "screens/fullgame/fullgame.rml" };

		FullgameHud( ) = default;
		~FullgameHud( );
		FullgameHud( const FullgameHud& )            = delete;
		FullgameHud& operator=( const FullgameHud& ) = delete;

		// config may be null: the element stays visible outside challenge mode.
		bool install( Ui& ui, Config* config, Events& events, hud::HudRegistry& registry, const Timer& timer );
		void remove( );

		// once per frame, from the frame event.
		void update( );

		// what the element shows, for tests and tools.
		const char* time_text( ) const noexcept {
			return m_time;
		}

		const char* split_text( ) const noexcept {
			return m_split;
		}

		const char* delta_text( ) const noexcept {
			return m_delta;
		}

		bool shown( ) const noexcept {
			return m_shown == 1;
		}

	private:
		static void on_setting( void* context, setting_id_t setting );
		void        push( const char* name );

		Ui*               m_ui{ };
		Config*           m_config{ };
		Events*           m_events{ };
		hud::HudRegistry* m_registry{ };
		const Timer*      m_timer{ };
		ui_model_t        m_model{ invalid_model };
		setting_id_t      m_visible{ invalid_setting };
		bool              m_listening{ };
		std::int32_t      m_shown{ -1 };  // -1: apply on the next frame

		// what was pushed last.
		const category_t* m_last_category{ };
		std::int32_t      m_last_ticks{ -1 };
		std::size_t       m_last_splits{ static_cast< std::size_t >( -1 ) };

		char m_category[ 64 ]{ };
		char m_time[ 16 ]{ "0.00" };
		char m_split[ 64 ]{ };
		char m_delta[ 16 ]{ };
		bool m_delta_ahead{ };
		bool m_delta_behind{ };
	};
}
