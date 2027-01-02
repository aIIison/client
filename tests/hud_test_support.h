#pragma once

#include "bridge/coop_logic.h"
#include "client.h"
#include "components.h"
#include "config.h"
#include "events.h"
#include "fake_game/test_client.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_connection.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_performance.h"
#include "hud/hud_position.h"
#include "hud/hud_speed.h"
#include "hud/hud_timer.h"
#include "test_support.h"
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
	inline bool compares( const hud::TimerElement& timer, const char* name, const char* time ) {
		return std::strcmp( timer.comparison_text( ), name ) == 0 &&
		       std::strcmp( timer.comparison_time_text( ), time ) == 0;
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

	// -- what the game would say, made up --

	class FedHud : public hud::Hud {
	public:
		player_state_t m_demo_player{ };
		bool           m_covers{ };         // the pause menu stands over the level
		bool           m_warns{ };          // the game shows its own connection warning
		std::uint32_t  m_warning_reads{ };  // and how often that was asked

	private:
		player_state_t demo_player( ) const override {
			return m_demo_player;
		}

		bool covered( ) override {
			return m_covers;
		}

		bool warning_shows( ) override {
			++m_warning_reads;
			return m_warns;
		}
	};

	class FedConnection : public hud::ConnectionElement {
	public:
		coop_connection_t     m_now{ };
		mutable std::uint32_t m_reads{ };

	private:
		coop_connection_t connection( ) const override {
			++m_reads;
			return m_now;
		}
	};

	// an input delay of 16 ms to the screen, when it is asked for.
	class FedPerformance : public hud::PerformanceElement {
	public:
		std::uint32_t m_calls{ };
		bool          m_delay{ };  // what it was last asked to time
		bool          m_render{ };

	private:
		std::size_t take_latencies( bool delay, bool render, latency_reading_t* out, std::size_t max ) override {
			++m_calls;
			m_delay  = delay;
			m_render = render;

			if( !delay || max == 0 )
				return 0;

			out[ 0 ] = { 16.0f, latency_kind_t::to_screen };
			return 1;
		}
	};

	class FedPosition : public hud::PositionElement {
	public:
		vector_t              m_eye{ 0.0f, 0.0f, 64.0f };
		bool                  m_eye_known{ true };
		mutable std::uint32_t m_eye_reads{ };

	private:
		bool eye_offset( vector_t& offset ) const override {
			++m_eye_reads;
			offset = m_eye;

			return m_eye_known;
		}
	};

	// the HUD with every element in it, for a client that isn't started: the elements read that client's timer, store and
	// so on, which a test fills.
	struct hud_world_t {
		TestClient m_test_client;
		Client&    m_client{ m_test_client.client( ) };
		Events&    m_events{ m_client.events( ) };
		Config&    m_config{ m_client.config( ) };
		Ui&        m_ui{ m_client.ui( ) };

		FedHud                                      m_hud;
		std::vector< std::unique_ptr< Component > > m_components{ make_components( ) };
		game_state_t&                               m_state{ m_test_client.game( ).m_state };

		hud_world_t( ) {
			replace< FedConnection >( );
			replace< FedPerformance >( );
			replace< FedPosition >( );

			for( const std::unique_ptr< Component >& component : m_components )
				component->use( services_of( m_client ) );
		}

		~hud_world_t( ) {
			stop( );
		}

		bool start( const char* user_data = nullptr ) {
			bool started = m_hud.install( services_of( m_client ), user_data );

			for( hud::HudElementBase* const element : elements( ) )
				started = element->join( m_ui, m_hud ) && started;

			return started;
		}

		void stop( ) {
			for( hud::HudElementBase* const element : elements( ) )
				element->remove( );

			m_hud.remove( );
		}

		void frame( float seconds = 0.016f ) {
			m_events.dispatch( frame_event_t{ 0, seconds, &m_state } );
		}

		std::vector< hud::HudElementBase* > elements( ) const {
			std::vector< hud::HudElementBase* > all;

			for( const std::unique_ptr< Component >& component : m_components ) {
				if( hud::HudElementBase* const element = component->as_hud_element( ) )
					all.push_back( element );
			}

			return all;
		}

		template < typename element_t >
		element_t& get( ) const {
			return static_cast< element_t& >( *m_components[ element_t::entry( ).m_place ] );
		}

		std::size_t find( const char* id ) const {
			return element_index( m_hud.registry( ), id );
		}

		// what every element pushed to its document so far.
		std::uint64_t pushes( ) const {
			std::uint64_t all{ };

			for( const hud::HudElementBase* const element : elements( ) )
				all += element->pushes( );

			return all;
		}

	private:
		// a made-up one takes the place of the client's.
		template < typename fed_t >
		void replace( ) {
			m_components[ fed_t::entry( ).m_place ] = std::make_unique< fed_t >( );
		}
	};

	// the speed the HUD works with.
	inline std::int32_t shown_speed( const hud::Hud& hud ) {
		return hud::speed_of( hud.player( ).m_velocity ).m_total;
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

	// that HUD with its editor, on a 1600x900 screen.
	struct editor_rig_t : hud_world_t {
		// in the challenge mode layout: the timer, the status chips, the coop connection, the viewsnap hint and the
		// mod's chip.
		static constexpr std::size_t shown_by_default{ 5 };

		hud::HudEditor m_editor;
		measured_t     m_measured;
		std::uint32_t  m_closed{ };
		bool           m_saved{ };

		~editor_rig_t( ) {
			m_editor.remove( );
		}

		bool start( ) {
			if( !hud_world_t::start( ) || !m_editor.install( { &m_ui, &m_events, &m_hud, nullptr } ) )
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

		static void closed( void* context, bool saved ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_closed;
			rig->m_saved = saved;
		}

		bool open( ) {
			return m_editor.open( &editor_rig_t::closed, this );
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
	inline void run_frames( hud_world_t& world, int count, float seconds = 0.016f ) {
		for( int frame = 0; frame < count; ++frame )
			world.frame( seconds );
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
