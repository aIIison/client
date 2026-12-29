#pragma once

#include "components.h"
#include "config.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_speed.h"
#include "test_support.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {

	// an element's place in the registry by its id; count( ) for an unknown one.
	inline std::size_t element_index( const hud::HudRegistry& registry, const char* id ) {
		std::size_t index = 0;

		while( index < registry.count( ) && registry.element( index )->m_id != id )
			++index;

		return index;
	}

	// what the timer compares against, and its final time.
	inline bool compares( const hud::Hud& hud, const char* name, const char* time ) {
		return std::strcmp( hud.comparison_text( ), name ) == 0 &&
		       std::strcmp( hud.comparison_time_text( ), time ) == 0;
	}

	// an element's placement and options in one layout as hud_options.h
	// writes them ("1 top_left 0.1 0.1 opacity=60"); "" for an unknown id.
	inline std::string stored_text( const hud::HudRegistry& registry, const char* layout_name, const char* id ) {
		hud::layout_id_t layout{ };
		hud::layout_named( layout_name, layout );

		const std::size_t index = element_index( registry, id );
		if( index >= registry.count( ) )
			return { };

		return hud::format_setting( registry.placement( index, layout ), registry.options( index ),
		                            registry.values( index, layout ) );
	}

	// a HUD with every element of its own in it (hud_element.h), which leave before the HUD goes.
	struct joined_elements_t {
		joined_elements_t( Ui& ui, hud::Hud& hud, const hud::hud_sources_t& sources ) : m_all_in( hud.install( sources ) ) {
			for( const std::unique_ptr< Component >& component : m_components ) {
				if( auto* const element = dynamic_cast< hud::HudElementBase* >( component.get( ) ) )
					m_all_in = element->join( ui, hud ) && m_all_in;
			}
		}

		std::vector< std::unique_ptr< Component > > m_components{ make_components( ) };
		bool                                        m_all_in;
	};

	// the speed the HUD works with.
	inline std::int32_t shown_speed( const hud::Hud& hud ) {
		return hud::speed_of( hud.velocity( ) ).m_total;
	}

	// every element in every layout, and the layouts' names, to tell whether anything changed.
	inline std::string layouts_text( const hud::HudRegistry& registry ) {
		std::string text;

		for( std::size_t at = 0; at < hud::layout_count; ++at ) {
			const auto layout = static_cast< hud::layout_id_t >( at );
			text += registry.name( layout ) + "\n";

			for( std::size_t index = 0; index < registry.count( ); ++index )
				text += stored_text( registry, hud::layout_name( layout ), registry.element( index )->m_id.c_str( ) ) +
				        "\n";
		}

		return text;
	}

	inline bool same_box( const hud::box_t& a, const hud::box_t& b ) {
		return near_to( a.m_x, b.m_x ) && near_to( a.m_y, b.m_y ) && near_to( a.m_width, b.m_width ) &&
		       near_to( a.m_height, b.m_height );
	}

	// the UI's measuring on a 1600x900 screen: speed is 320x100, the others 240x100, at the applied size,
	// or at m_held while it is set, as before the UI measured a new one.
	struct measured_t {
		std::uint32_t           m_calls{ };
		const hud::HudRegistry* m_registry{ };
		float                   m_held{ };

		static float scale( const hud::HudRegistry* registry, const char* id ) {
			for( std::size_t index = 0; registry && index < registry->count( ); ++index ) {
				if( registry->element( index )->m_id == id )
					return hud::scale_of( registry->applied( index ) );
			}

			return 1.0f;
		}

		static bool measure( void* context, const char* id, float& width, float& height, float& screen_width,
		                     float& screen_height ) {
			auto* self = static_cast< measured_t* >( context );
			++self->m_calls;
			const float scaled = self->m_held > 0.0f ? self->m_held : scale( self->m_registry, id );
			screen_width       = 1600.0f;
			screen_height      = 900.0f;
			width              = ( std::strcmp( id, "speed" ) == 0 ? 320.0f : 240.0f ) * scaled;
			height             = 100.0f * scaled;

			return true;
		}
	};

	struct editor_rig_t {
		Events         m_events;
		Config         m_config;
		Ui             m_ui;
		hud::Hud       m_hud;
		hud::HudEditor m_editor;
		measured_t     m_measured;

		hud::SpeedElement m_speed;  // an element of its own
		game_state_t      m_state{ };
		std::uint32_t     m_closed{ };
		bool              m_saved{ };

		// the coop connection the engine would read, and how often it was read.
		coop_connection_t m_connection{ };
		std::uint32_t     m_connection_reads{ };

		// whether the game shows its own connection warning, and how often that was asked.
		bool          m_warning{ };
		std::uint32_t m_warning_reads{ };

		// the latency source: how often it was asked, what it was
		// last asked to time, and the input delay it gives, to the screen.
		std::uint32_t m_latency_calls{ };
		bool          m_latency_delay{ };
		bool          m_latency_render{ };

		// the view offset the engine would give, and how often it was read.
		vector_t      m_view_offset{ 0.0f, 0.0f, 64.0f };
		bool          m_view_offset_known{ true };
		std::uint32_t m_view_offset_reads{ };

		~editor_rig_t( ) {
			m_editor.remove( );
			m_speed.remove( );
			m_hud.remove( );
		}

		bool start( ) {
			hud::hud_sources_t sources{ };
			sources.m_ui                  = &m_ui;
			sources.m_config              = &m_config;
			sources.m_events              = &m_events;
			sources.m_connection          = &editor_rig_t::read_connection;
			sources.m_connection_context  = this;
			sources.m_warning             = &editor_rig_t::read_warning;
			sources.m_warning_context     = this;
			sources.m_latency             = &editor_rig_t::read_latency;
			sources.m_latency_context     = this;
			sources.m_view_offset         = &editor_rig_t::read_view_offset;
			sources.m_view_offset_context = this;

			if( !m_hud.install( sources ) || !m_speed.join( m_ui, m_hud ) ||
			    !m_editor.install( { &m_ui, &m_events, &m_hud, nullptr } ) )
				return false;

			// a mod's element joins like the mod loader adds it, in a
			// challenge mode map (the HUD hidden: no map), so the CM layout is in use.
			m_measured.m_registry = &m_hud.registry( );
			m_editor.set_measure( &measured_t::measure, &m_measured );
			m_state.m_challenge_mode = true;
			frame( );

			return m_hud.registry( ).add(
			           { "hud_value_chip", "/mods/hud_value/chip.rml", "Value chip", 0.4f, 0.4f, true } ) &&
			       m_hud.layout( ) == hud::layout_id_t::challenge_mode;
		}

		// -- what the hud and the editor call back --

		static coop_connection_t read_connection( void* context ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_connection_reads;

			return rig->m_connection;
		}

		static bool read_warning( void* context ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_warning_reads;

			return rig->m_warning;
		}

		static std::size_t read_latency( void* context, bool delay, bool render, latency_reading_t* out,
		                                 std::size_t max ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_latency_calls;
			rig->m_latency_delay  = delay;
			rig->m_latency_render = render;

			if( !delay || max == 0 )
				return 0;

			out[ 0 ] = { 16.0f, latency_kind_t::to_screen };

			return 1;
		}

		static bool read_view_offset( void* context, vector_t& offset ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_view_offset_reads;
			offset = rig->m_view_offset;

			return rig->m_view_offset_known;
		}

		static void closed( void* context, bool saved ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_closed;
			rig->m_saved = saved;
		}

		bool open( ) {
			return m_editor.open( &editor_rig_t::closed, this );
		}

		void frame( ) {
			m_events.dispatch( frame_event_t{ 0, 0.016f, &m_state } );
		}

		std::size_t find( const char* id ) {
			return element_index( m_hud.registry( ), id );
		}

		// an element's frame by its index in the registry; empty for none.
		hud::box_t box( std::size_t index ) {
			const hud::editor_item_t* item = m_editor.item( index );
			return item ? hud::box_t{ item->m_left, item->m_top, item->m_width, item->m_height } : hud::box_t{ };
		}

		std::size_t shown_count( ) {
			std::size_t shown = 0;

			for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index )
				shown += m_hud.registry( ).visible( index ) ? 1 : 0;

			return shown;
		}

		// the box the element is drawn in once its size settled.
		hud::box_t measured( std::size_t index ) {
			const char* id     = m_hud.registry( ).element( index )->m_id.c_str( );
			const float scaled = measured_t::scale( &m_hud.registry( ), id );

			return hud::layout_box( m_hud.registry( ).layout( index ),
			                        ( std::strcmp( id, "speed" ) == 0 ? 320.0f : 240.0f ) * scaled, 100.0f * scaled,
			                        1600.0f, 900.0f );
		}

		// enough frames for a tween (screen_fade_seconds) to end.
		void settle( ) {
			for( int frame = 0; frame < 10; ++frame )
				this->frame( );
		}
	};

	// count frames of the rig's level, each seconds long.
	inline void run_frames( editor_rig_t& rig, int count, float seconds = 0.016f ) {
		for( int frame = 0; frame < count; ++frame )
			rig.m_events.dispatch( frame_event_t{ 0, seconds, &rig.m_state } );
	}

	// a small table like an element declares one, and its choices.
	inline constexpr setting_choice_t sample_choices[]{ { "short", "Short" }, { "long", "Long" } };

	inline constexpr hud::option_t sample_options[]{
	    { "rows", "Rows", hud::option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr },
	    { "count", "Count", hud::option_type_t::number, 4, 0, 8, 2, nullptr, 0, nullptr, nullptr },
	    { "style", "Style", hud::option_type_t::choice, 0, 0, 0, 0, sample_choices, 2, nullptr, nullptr },
	    { "speed", "Speed", hud::option_type_t::number, 500, 100, 1000, 100, nullptr, 0, "u/s", nullptr },
	};
}
