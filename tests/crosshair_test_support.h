#pragma once

// the crosshair in a game made here.

#include "config.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "hud/crosshair.h"
#include "hud/crosshair_shapes.h"
#include "ui.h"
#include "world/world_draw.h"

#include <memory>
#include <string>

namespace p2sr::tests {
	using crosshair::Crosshair;
	using crosshair::crosshair_sources_t;
	using crosshair::quickhud_state_t;

	struct crosshair_rig_t {
		Events                       m_events;
		Config                       m_config;
		game_state_t                 m_state{ };
		std::unique_ptr< WorldDraw > m_draw{ std::make_unique< WorldDraw >( ) };
		quickhud_state_t             m_gun{ };         // slot 0's, or the local player's
		quickhud_state_t             m_second_gun{ };  // split screen's slot 1
		unsigned                     m_slots_read{ };  // a bit for each slot read
		bool                         m_game_draws{ true };
		bool                         m_second_draws{ true };  // split screen's slot 1's HUD
		bool                         m_views[ 2 ]{ };         // split screen: each slot's view on the screen
		std::int32_t                 m_centres[ 2 ][ 2 ]{ };  // and its centre
		std::int32_t                 m_controlled{ };
		bool                         m_quickinfo{ true };
		int                          m_gun_reads{ };
		int                          m_stock_changes{ };
		int                          m_settings_asked{ };  // how often Settings was asked whether it is open
		float                        m_height{ 1080.0f };
		std::string                  m_preview;
		std::int32_t                 m_preview_width{ };
		int                          m_previews{ };
		Ui*                          m_ui{ };
		const char*                  m_user_data{ };
		demos::DemoStamps*           m_stamps{ };  // the demo that hears of loaded pictures
		Crosshair                    m_crosshair;

		bool install( ) {
			crosshair_sources_t sources{ };
			sources.m_events          = &m_events;
			sources.m_config          = &m_config;
			sources.m_draw            = m_draw.get( );
			sources.m_portal_gun      = read_portal_gun;
			sources.m_game_draws      = read_game_draws;
			sources.m_view_centre     = read_view_centre;
			sources.m_controlled_slot = read_controlled_slot;
			sources.m_quickinfo       = read_quickinfo;
			sources.m_stock_changed   = count_stock_change;
			sources.m_window_height   = read_window_height;
			sources.m_pictures_loaded = record_pictures;
			sources.m_set_preview     = set_preview;
			sources.m_settings_open   = read_settings_open;

			sources.m_context   = this;
			sources.m_ui        = m_ui;
			sources.m_user_data = m_user_data;

			return m_crosshair.install( sources );
		}

		// the client's own styles, which most tests are about; the game's are the default.
		bool install_own_styles( ) {
			return install( ) && m_config.set_text( m_config.find( crosshair::style_setting ), "classic" ) &&
			       m_config.set_text( m_config.find( crosshair::quickhud_style_setting ), "brackets" );
		}

		// -- the game, as the crosshair asks it --

		static bool read_portal_gun( void* context, std::int32_t slot, quickhud_state_t& out ) {
			auto* rig = static_cast< crosshair_rig_t* >( context );
			out       = slot == 1 ? rig->m_second_gun : rig->m_gun;
			++rig->m_gun_reads;
			rig->m_slots_read |= 1u << slot;

			return true;
		}

		static bool read_game_draws( void* context, std::int32_t slot ) {
			auto* rig = static_cast< crosshair_rig_t* >( context );
			return slot == 1 ? rig->m_second_draws : rig->m_game_draws;
		}

		static bool read_view_centre( void* context, std::int32_t slot, std::int32_t& x, std::int32_t& y ) {
			auto* rig = static_cast< crosshair_rig_t* >( context );
			x         = rig->m_centres[ slot ][ 0 ];
			y         = rig->m_centres[ slot ][ 1 ];

			return rig->m_views[ slot ];
		}

		static std::int32_t read_controlled_slot( void* context ) {
			return static_cast< crosshair_rig_t* >( context )->m_controlled;
		}

		static bool read_quickinfo( void* context ) {
			return static_cast< crosshair_rig_t* >( context )->m_quickinfo;
		}

		static void count_stock_change( void* context ) {
			++static_cast< crosshair_rig_t* >( context )->m_stock_changes;
		}

		static void record_pictures( void* context, const char* setting ) {
			if( demos::DemoStamps* const stamps = static_cast< crosshair_rig_t* >( context )->m_stamps )
				stamps->write_pictures( setting );
		}

		static bool read_settings_open( void* context ) {
			++static_cast< crosshair_rig_t* >( context )->m_settings_asked;
			return false;
		}

		static float read_window_height( void* context ) {
			return static_cast< crosshair_rig_t* >( context )->m_height;
		}

		static void set_preview( void* context, const char* source, std::int32_t width ) {
			auto* rig            = static_cast< crosshair_rig_t* >( context );
			rig->m_preview       = source;
			rig->m_preview_width = width;
			++rig->m_previews;
		}

		void frame( ) {
			m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
		}
	};
}
