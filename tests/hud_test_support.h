#pragma once

#include "client.h"
#include "components.h"
#include "config.h"
#include "events.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_speed.h"
#include "hud/hud_timer.h"
#include "private_member.h"
#include "shown.h"
#include "test_support.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

// the Windows headers behind the picture's device take this name.
#undef small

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

	// -- what the HUD and the UI keep to themselves --

	inline ui_model_t hud::HudElementBase::* g_element_model{ };
	inline bool hud::Hud::* g_hud_preview{ };
	inline std::int32_t hud::HudEditor::* g_editor_selected{ };
	inline bool hud::HudEditor::* g_editor_dragging{ };
	inline bool hud::HudEditor::* g_editor_resizing{ };
	inline hud::ElementPicker hud::HudEditor::* g_editor_picker{ };

	template struct private_member_t< g_element_model, &hud::HudElementBase::m_model >;
	template struct private_member_t< g_hud_preview, &hud::Hud::m_preview >;
	template struct private_member_t< g_editor_selected, &hud::HudEditor::m_selected >;
	template struct private_member_t< g_editor_dragging, &hud::HudEditor::m_dragging >;
	template struct private_member_t< g_editor_resizing, &hud::HudEditor::m_resizing >;
	template struct private_member_t< g_editor_picker, &hud::HudEditor::m_picker >;

	// what the UI measured of an element, in pixels.
	struct measured_t {
		std::string m_id;
		float       m_width;
		float       m_height;
	};

	// the rest has types of its own there, which only a template can name.
	inline std::size_t ( *g_take_changes )( ui_model_t model ){ };
	inline void ( *g_set_measured )( const std::vector< measured_t >& elements ){ };
	inline hud::option_values_t ( *g_applied )( const hud::HudRegistry& registry, std::size_t index ){ };

	template < auto models >
	struct changes_t {
		static std::size_t take( ui_model_t model ) {
			std::size_t changes{ };

			for( auto& variable : ( UiBackend::instance( ).*models )[ model - 1 ].m_variables )
				changes += variable.m_dirty.exchange( false ) ? 1 : 0;

			return changes;
		}

		static inline const bool filled_in = ( g_take_changes = &take, true );
	};

	template < auto sizes, auto screen_width, auto screen_height >
	struct measuring_t {
		static void set( const std::vector< measured_t >& elements ) {
			UiBackend& backend = UiBackend::instance( );

			backend.*screen_width  = 1600;
			backend.*screen_height = 900;
			( backend.*sizes ).clear( );

			for( const measured_t& element : elements )
				( backend.*sizes ).push_back( { element.m_id, element.m_width, element.m_height } );
		}

		static inline const bool filled_in = ( g_set_measured = &set, true );
	};

	template < auto elements >
	struct applied_values_t {
		static hud::option_values_t of( const hud::HudRegistry& registry, std::size_t index ) {
			return ( registry.*elements )[ index ].m_applied;
		}

		static inline const bool filled_in = ( g_applied = &of, true );
	};

	template struct changes_t< &UiBackend::m_models >;
	template struct measuring_t< &UiBackend::m_sizes, &UiBackend::m_size_width, &UiBackend::m_size_height >;
	template struct applied_values_t< &hud::HudRegistry::m_elements >;

	// -- the HUD --

	// the client's HUD with every element in it. the elements read that client's timer, store and so on, which a test
	// fills.
	struct hud_world_t {
		TestClient  m_test_client;
		Client&     m_client{ m_test_client.client( ) };
		FakeDisplay m_display{ m_client };
		Events&     m_events{ m_client.events( ) };
		Config&     m_config{ m_client.config( ) };
		Ui&         m_ui{ m_client.ui( ) };

		hud::Hud&     m_hud{ m_client.get< hud::Hud >( ) };
		game_state_t& m_state{ m_test_client.game( ).m_state };

		// how many values each element told its document of.
		std::map< const hud::HudElementBase*, std::uint64_t > m_pushes;

		~hud_world_t( ) {
			stop( );
		}

		bool start( const char* user_data = nullptr ) {
			if( user_data )
				m_test_client.set_user_data( user_data );

			// room in the UI's queue for all that they bind.
			UiBackend::instance( ).drop_commands( );

			bool started = m_test_client.start< hud::Hud >( );

			// also those that would wait for their feature.
			for( hud::HudElementBase* const element : elements( ) ) {
				element->HudElementBase::install( );
				started = started && find( element->name( ) ) < m_hud.registry( ).count( );
			}

			return started;
		}

		void stop( ) {
			for( hud::HudElementBase* const element : elements( ) )
				element->remove( );

			m_test_client.stop( );
		}

		void frame( float seconds = 0.016f ) {
			m_events.dispatch( frame_event_t{ 0, seconds, &m_state } );

			for( const hud::HudElementBase* const element : elements( ) )
				m_pushes[ element ] += g_take_changes( element->*g_element_model );
		}

		std::vector< hud::HudElementBase* > elements( ) const {
			std::vector< hud::HudElementBase* > all;

			for( Component* const component : m_client.components( ).in_order( ) ) {
				if( hud::HudElementBase* const element = component->as_hud_element( ) )
					all.push_back( element );
			}

			return all;
		}

		template < typename element_t >
		element_t& get( ) const {
			return m_client.get< element_t >( );
		}

		std::size_t find( const char* id ) const {
			return element_index( m_hud.registry( ), id );
		}

		// what every element, or one of them, pushed to its document so far.
		std::uint64_t pushes( ) const {
			std::uint64_t all{ };

			for( const auto& [ element, pushes ] : m_pushes )
				all += pushes;

			return all;
		}

		template < typename element_t >
		std::uint64_t pushes_of( ) const {
			const auto found = m_pushes.find( &get< element_t >( ) );
			return found == m_pushes.end( ) ? 0 : found->second;
		}
	};

	// what the timer's document shows: its data model is "hud".
	inline std::string timer_shows( const char* name ) {
		return shown( "hud", name );
	}

	// whether the inputs' document shows that key as held, by the name it has there ("key_jump").
	inline bool key_lit( const char* name ) {
		return shown( "inputs", name ) == "1";
	}

	inline shown_rows_t< hud::split_row_t > split_rows( ) {
		return shown_rows< hud::split_row_t >( "hud", "splits" );
	}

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

	// that HUD with its editor, on a 1600x900 screen.
	struct editor_rig_t : hud_world_t {
		// in the challenge mode layout: the timer, the status chips, the coop connection, the viewsnap hint and the
		// mod's chip.
		static constexpr std::size_t shown_by_default{ 5 };

		hud::HudEditor& m_editor{ m_client.get< hud::HudEditor >( ) };
		float           m_held_scale{ };  // the scale the UI still measures, as before it drew a new one; 0 for none
		std::uint32_t   m_closed{ };
		bool            m_saved{ };

		~editor_rig_t( ) {
			g_set_measured( { } );
		}

		bool start( const char* user_data = nullptr ) {
			if( !hud_world_t::start( user_data ) || !m_test_client.start< hud::HudEditor >( ) )
				return false;

			// a mod's element joins like the mod loader adds it, in a
			// challenge mode map (the HUD hidden: no map), so the CM layout is in use.
			m_state.m_challenge_mode = true;
			frame( );

			return m_hud.registry( ).add(
			           { "hud_value_chip", "/mods/hud_value/chip.rml", "Value chip", 0.4f, 0.4f, true } ) &&
			       m_hud.layout( ) == hud::layout_id_t::challenge_mode;
		}

		void frame( float seconds = 0.016f ) {
			measure( );
			hud_world_t::frame( seconds );
		}

		static void closed( void* context, bool saved ) {
			auto* rig = static_cast< editor_rig_t* >( context );
			++rig->m_closed;
			rig->m_saved = saved;
		}

		bool open( ) {
			measure( );
			return m_editor.open( &editor_rig_t::closed, this );
		}

		// a switch that the editor's document reads.
		bool editor_shows( const char* name ) const {
			return shown( hud::HudEditor::model_name, name ) == "1";
		}

		// the editor or something else shows the HUD with its samples.
		bool preview( ) const {
			return m_hud.*g_hud_preview;
		}

		std::int32_t selected( ) const {
			return m_editor.*g_editor_selected;
		}

		bool dragging( ) const {
			return m_editor.*g_editor_dragging;
		}

		bool resizing( ) const {
			return m_editor.*g_editor_resizing;
		}

		const hud::ElementPicker& picker( ) const {
			return m_editor.*g_editor_picker;
		}

		shown_rows_t< hud::editor_option_t > options( ) const {
			return shown_rows< hud::editor_option_t >( hud::HudEditor::model_name, "options" );
		}

		shown_rows_t< hud::editor_guide_t > guides( ) const {
			return shown_rows< hud::editor_guide_t >( hud::HudEditor::model_name, "guides" );
		}

		// an element's frame by its index in the registry; null for none.
		const hud::editor_item_t* item( std::size_t index ) const {
			for( std::size_t at = 0; at < m_editor.item_count( ); ++at ) {
				if( m_editor.items( )[ at ].m_index == static_cast< std::int32_t >( index ) )
					return &m_editor.items( )[ at ];
			}

			return nullptr;
		}

		// the same as a box; empty for none.
		hud::box_t box( std::size_t index ) const {
			const hud::editor_item_t* const frame = item( index );
			return frame ? hud::box_t{ frame->m_left, frame->m_top, frame->m_width, frame->m_height } : hud::box_t{ };
		}

		std::size_t shown_count( ) {
			std::size_t shown = 0;

			for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index )
				shown += m_hud.registry( ).visible( index ) ? 1 : 0;

			return shown;
		}

		// the element as it is drawn at this scale: speed is 320x100, the others 240x100.
		measured_t drawn( std::size_t index, float scale ) const {
			const std::string& id    = m_hud.registry( ).element( index )->m_id;
			const float        width = id == "speed" ? 320.0f : 240.0f;

			return { id, width * scale, 100.0f * scale };
		}

		float applied_scale( std::size_t index ) const {
			return hud::scale_of( g_applied( m_hud.registry( ), index ) );
		}

		// what the UI does once it drew the elements, the resized one as large as it is held.
		void measure( ) const {
			std::vector< measured_t > sizes;

			for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index )
				sizes.push_back( drawn( index, m_held_scale > 0.0f ? m_held_scale : applied_scale( index ) ) );

			if( resizing( ) ) {
				const hud::box_t held = box( static_cast< std::size_t >( selected( ) ) );
				measured_t&      size = sizes[ static_cast< std::size_t >( selected( ) ) ];
				size.m_width          = held.m_width;
				size.m_height         = held.m_height;
			}

			g_set_measured( sizes );
		}

		// the box the element is drawn in once its size settled.
		hud::box_t measured( std::size_t index ) const {
			const measured_t size = drawn( index, applied_scale( index ) );
			return hud::layout_box( m_hud.registry( ).layout( index ), size.m_width, size.m_height, 1600.0f, 900.0f );
		}

		// enough frames for a tween (screen_fade_seconds) to end.
		void settle( ) {
			for( int frame = 0; frame < 10; ++frame )
				this->frame( );
		}
	};

	// count frames of the rig's level, each seconds long.
	template < typename world_t >
	void run_frames( world_t& world, int count, float seconds = 0.016f ) {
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
