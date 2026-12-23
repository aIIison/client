#include "tests.h"

#include "config.h"
#include "config_file.h"
#include "coop/coop_link.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "game_state.h"
#include "elements/graph_element.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_picker.h"
#include "hud/hud_share.h"
#include "screen_input.h"
#include "hud/share_code.h"
#include "hud/share_panel.h"
#include "store.h"
#include "test_support.h"
#include "text.h"
#include "run/timer.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace p2sr::tests {
	namespace {
		// an element's place in the registry by its id; count( ) for an unknown one.
		std::size_t element_index( const hud::HudRegistry& registry, const char* id ) {
			std::size_t index = 0;

			while( index < registry.count( ) && registry.element( index )->m_id != id )
				++index;

			return index;
		}

		// an element's placement and options in one layout as hud_options.h
		// writes them ("1 top_left 0.1 0.1 opacity=60"); "" for an unknown id.
		std::string stored_text( const hud::HudRegistry& registry, const char* layout_name, const char* id ) {
			hud::layout_id_t layout{ };
			hud::layout_named( layout_name, layout );

			const std::size_t index = element_index( registry, id );
			if( index >= registry.count( ) )
				return { };

			return hud::format_setting( registry.placement( index, layout ), registry.options( index ),
			                            registry.values( index, layout ) );
		}

		// a press lit for at least the hold, a long one exactly as long as
		// held, and hold 0 exactly as the commands say.
		bool test_hold_key( ) {
			hud::key_hold_t key{ };
			const bool one_tick = hud::hold_key( key, true, 0.0, 0.1 ) && hud::hold_key( key, false, 0.016, 0.1 ) &&
			                      hud::hold_key( key, false, 0.099, 0.1 ) && !hud::hold_key( key, false, 0.1, 0.1 );

			// held for 0.5 s: lit until released, not one hold past it.
			key                   = { };
			const bool long_press = hud::hold_key( key, true, 1.0, 0.1 ) && hud::hold_key( key, true, 1.5, 0.1 ) &&
			                        !hud::hold_key( key, false, 1.516, 0.1 );

			// a second press restarts the hold.
			key              = { };
			const bool again = hud::hold_key( key, true, 2.0, 0.1 ) && hud::hold_key( key, false, 2.05, 0.1 ) &&
			                   hud::hold_key( key, true, 2.08, 0.1 ) && hud::hold_key( key, false, 2.17, 0.1 ) &&
			                   !hud::hold_key( key, false, 2.181, 0.1 );

			key              = { };
			const bool exact = hud::hold_key( key, true, 3.0, 0.0 ) && !hud::hold_key( key, false, 3.016, 0.0 );

			return one_tick && long_press && again && exact;
		}

		struct inputs_rig_t {
			Events       m_events;
			Config       m_config;
			Ui           m_ui;
			hud::Hud     m_hud;
			game_state_t m_state{ };
			const char*  m_user_data{ };

			~inputs_rig_t( ) {
				m_hud.remove( );
			}

			bool start( ) {
				hud::hud_sources_t sources{ };
				sources.m_ui        = &m_ui;
				sources.m_config    = &m_config;
				sources.m_events    = &m_events;
				sources.m_user_data = m_user_data;

				if( !m_hud.install( sources ) )
					return false;

				m_state.m_map[ 0 ]          = 'x';
				m_state.m_player.m_known    = true;
				m_state.m_interval_per_tick = default_interval_per_tick;

				return true;
			}

			// the inputs element's shortest press, in the selected layout.
			bool set_hold( std::int32_t milliseconds ) {
				hud::HudRegistry& registry = m_hud.registry( );
				const std::size_t index    = element_index( registry, "inputs" );
				if( index >= registry.count( ) )
					return false;

				return registry.set_value( index, registry.options( index ).find( "hold" ), milliseconds );
			}

			// one frame at 60 fps; jump in this frame's commands only.
			bool frame( bool jump ) {
				m_state.m_player.m_buttons_seen = jump ? button_jump : 0u;
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

				return m_hud.key( hud::Hud::key_jump );
			}
		};

		// with every element off, a frame feeds the HUD's documents nothing,
		// though the values are still worked out; an element shown again gets
		// its values on its first frame.
		bool test_hidden_elements_unfed( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			std::size_t       speed    = static_cast< std::size_t >( -1 );

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				registry.set_visible( index, false );

				if( registry.element( index )->m_id == "speed" )
					speed = index;
			}

			rig.frame( false );

			const std::uint64_t before      = rig.m_hud.pushes( );
			rig.m_state.m_player.m_velocity = { 300.0f, 400.0f, 0.0f };
			const bool jumped               = rig.frame( true );
			const bool unfed                = jumped && rig.m_hud.pushes( ) == before && rig.m_hud.speed( ) == 500;

			// the speed element again: its four values (speed, horizontal,
			// vertical, fill) at once, the inputs still nothing.
			const bool          shown = registry.set_visible( speed, true );
			const std::uint64_t again = rig.m_hud.pushes( );
			rig.frame( false );

			const bool fed = shown && rig.m_hud.pushes( ) == again + 4;
			if( !unfed || !fed )
				std::printf( "  unfed=%d fed=%d pushes %llu -> %llu\n", unfed, fed,
				             static_cast< unsigned long long >( again ),
				             static_cast< unsigned long long >( rig.m_hud.pushes( ) ) );

			return unfed && fed;
		}

		// the frames a one-command press stays lit, the press frame included.
		int lit_frames( inputs_rig_t& rig ) {
			if( !rig.frame( true ) )
				return 0;

			int frames = 1;
			while( frames < 100 && rig.frame( false ) )
				++frames;

			return frames;
		}

		// a jump pressed and let go between two frames (a scroll wheel) still lights the key: for the
		// default 100 ms, six or seven frames at 60 fps, as float rounding falls.
		bool test_one_command_jump( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			const int by_default = lit_frames( rig );

			// 0: exactly the frame whose commands had it.
			if( !rig.set_hold( 0 ) )
				return false;

			const int exact = lit_frames( rig );

			// 250 ms: fifteen frames.
			if( !rig.set_hold( 250 ) )
				return false;

			const int longer = lit_frames( rig );

			return by_default >= 6 && by_default <= 7 && exact == 1 && longer >= 15 && longer <= 16;
		}

		// the old shortest-press setting moves once into every layout whose option is still the default,
		// and goes back to its default; a layout already changed keeps its value.
		bool test_inputs_hold_moved( ) {
			TempFolder   folder{ "hud_inputs_hold" };
			inputs_rig_t rig;
			rig.m_user_data = folder.path( );

			const setting_id_t old =
			    rig.m_config.add( { "hud_inputs_hold", "client", "HUD", "Inputs: shortest press shown", "Old.",
			                        setting_type_t::integer, 100.0, 0.0, 1000.0, nullptr } );
			if( old == invalid_setting || !rig.m_config.set_integer( old, 250 ) || !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t inputs   = element_index( registry, "inputs" );

			const std::size_t hold = registry.options( inputs ).find( "hold" );
			bool ok = inputs < registry.count( ) && rig.m_config.integer( old ) == hud::default_input_hold_ms;

			for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
				ok = ok && registry.values( inputs, static_cast< hud::layout_id_t >( layout ) )[ hold ] == 250;

			// 250 ms: fifteen frames.
			ok = ok && lit_frames( rig ) >= 15 && lit_frames( rig ) <= 16;
			rig.m_hud.remove( );

			// a second start reads it from hud_layouts.json and moves nothing more.
			ok = ok && rig.start( ) && registry.values( inputs, hud::layout_id_t::practice )[ hold ] == 250 &&
			     rig.m_config.integer( old ) == hud::default_input_hold_ms;

			return ok;
		}

		// held keys show as before, from m_buttons alone (a state without
		// m_buttons_seen), and the hold never lights a key nobody pressed.
		bool test_held_keys( ) {
			inputs_rig_t rig;

			if( !rig.start( ) )
				return false;

			rig.m_state.m_player.m_buttons = button_forward | button_duck;
			rig.frame( false );
			const bool held = rig.m_hud.key( 0 ) && rig.m_hud.key( 5 ) && !rig.m_hud.key( 1 ) &&
			                  !rig.m_hud.key( hud::Hud::key_jump );

			// released after ten frames: off once the hold from the press start is over.
			for( int frame = 0; frame < 10; ++frame )
				rig.frame( false );

			rig.m_state.m_player.m_buttons = 0;
			rig.frame( false );

			return held && !rig.m_hud.key( 0 ) && !rig.m_hud.key( 5 );
		}

		bool near( float a, float b, float tolerance = 0.01f ) {
			return std::fabs( a - b ) <= tolerance;
		}

		bool same_box( const hud::box_t& a, const hud::box_t& b ) {
			return near( a.m_x, b.m_x ) && near( a.m_y, b.m_y ) && near( a.m_width, b.m_width ) &&
			       near( a.m_height, b.m_height );
		}

		// one stored layout on three screens: 16:9, ultrawide 21:9 and 5:4,
		// with the element scaled with the screen height. each anchor keeps
		// its edge distance or its centring.
		bool test_layout_anchors( ) {
			using hud::anchor_choices;
			using hud::anchor_count;
			using hud::anchor_label;
			using hud::anchor_name;
			using hud::anchor_named;
			using hud::anchor_t;
			using hud::anchor_x;
			using hud::anchor_y;
			using hud::box_layout;
			using hud::box_t;
			using hud::layout_box;
			using hud::layout_t;
			using hud::nearest_anchor;
			const float screens[][ 2 ]{ { 1600.0f, 900.0f }, { 2560.0f, 1080.0f }, { 1280.0f, 1024.0f } };
			bool        ok = true;

			for( const auto& screen : screens ) {
				const float width  = screen[ 0 ];
				const float height = screen[ 1 ];
				const float scale  = height / 900.0f;
				const float w      = 320.0f * scale;
				const float h      = 90.0f * scale;

				// top right, 2.5% in from the right and 4% down: the right edge
				// stays 2.5% of the width from the screen's right edge.
				const box_t right = layout_box( { anchor_t::top_right, -0.025f, 0.04f }, w, h, width, height );
				ok                = ok && near( width - ( right.m_x + right.m_width ), 0.025f * width ) &&
				     near( right.m_y, 0.04f * height );

				// bottom centre, 5% up: centred, the bottom edge 5% above the screen's.
				const box_t bottom = layout_box( { anchor_t::bottom, 0.0f, -0.05f }, w, h, width, height );
				ok                 = ok && near( bottom.m_x + bottom.m_width * 0.5f, width * 0.5f ) &&
				     near( height - ( bottom.m_y + bottom.m_height ), 0.05f * height );

				// top left: the old top-left fractions, unchanged.
				const box_t left = layout_box( { anchor_t::top_left, 0.025f, 0.044f }, w, h, width, height );
				ok               = ok && near( left.m_x, 0.025f * width ) && near( left.m_y, 0.044f * height );

				// any anchor gives back the box it was measured from.
				for( std::size_t anchor = 0; anchor < anchor_count; ++anchor ) {
					const box_t    box{ 0.3f * width, 0.6f * height, w, h };
					const layout_t layout = box_layout( box, static_cast< anchor_t >( anchor ), width, height );
					ok                    = ok && same_box( layout_box( layout, w, h, width, height ), box );
				}
			}

			// anchors by name, the choice list and the nearest anchor by thirds.
			anchor_t   named{ };
			const bool names = anchor_named( "bottom_right", named ) && named == anchor_t::bottom_right &&
			                   !anchor_named( "middle", named ) &&
			                   std::strcmp( anchor_choices( )[ 4 ].m_id, "center" ) == 0 &&
			                   std::strcmp( anchor_label( anchor_t::top ), "Top" ) == 0 &&
			                   anchor_x( anchor_t::right ) == 1.0f && anchor_y( anchor_t::right ) == 0.5f &&
			                   anchor_name( anchor_t::count ) == nullptr;
			const bool thirds =
			    nearest_anchor( { 1400.0f, 20.0f, 160.0f, 40.0f }, 1600.0f, 900.0f ) == anchor_t::top_right &&
			    nearest_anchor( { 700.0f, 800.0f, 200.0f, 60.0f }, 1600.0f, 900.0f ) == anchor_t::bottom &&
			    nearest_anchor( { 40.0f, 400.0f, 100.0f, 100.0f }, 1600.0f, 900.0f ) == anchor_t::left;

			return ok && names && thirds;
		}

		// a growing element stays on its anchor: small and large ones at one layout put their anchor point on
		// the same screen spot, so a right-anchored one grows to the left and a bottom-anchored one upward.
		bool test_anchor_resize( ) {
			using hud::anchor_count;
			using hud::anchor_t;
			using hud::anchor_x;
			using hud::anchor_y;
			using hud::box_t;
			using hud::layout_box;
			using hud::layout_t;
			const float sizes[][ 2 ]{ { 120.0f, 40.0f }, { 360.0f, 130.0f }, { 0.0f, 0.0f } };
			const float width = 1600.0f, height = 900.0f;
			bool        ok = true;

			for( std::size_t index = 0; index < anchor_count; ++index ) {
				const auto     anchor = static_cast< anchor_t >( index );
				const float    ax     = anchor_x( anchor );
				const float    ay     = anchor_y( anchor );
				const layout_t layout{ anchor, ( 0.5f - ax ) * 0.05f, ( 0.5f - ay ) * 0.08f };
				const float    spot_x = ( ax + layout.m_x ) * width;
				const float    spot_y = ( ay + layout.m_y ) * height;

				for( const auto& size : sizes ) {
					const box_t box = layout_box( layout, size[ 0 ], size[ 1 ], width, height );
					ok              = ok && near( box.m_x + ax * box.m_width, spot_x ) &&
					     near( box.m_y + ay * box.m_height, spot_y );
				}
			}

			return ok;
		}

		// does this element sit at that anchor and offset in the selected layout?
		bool anchored_at( hud::Hud& hud, const char* id, hud::anchor_t anchor, float x, float y ) {
			const hud::layout_t layout = hud.registry( ).layout( element_index( hud.registry( ), id ) );

			return layout.m_anchor == anchor && near( layout.m_x, x, 0.0001f ) && near( layout.m_y, y, 0.0001f );
		}

		// the client's elements anchored where they sit, 2.5% and 40 of 900
		// pixels in from the screen's edges.
		bool test_default_anchors( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;

			hud::Hud hud;
			if( !hud.install( sources ) )
				return false;

			const bool anchored = anchored_at( hud, "timer", hud::anchor_t::top_left, 0.025f, 0.044f ) &&
			                      anchored_at( hud, "status", hud::anchor_t::top_right, -0.025f, 0.044f ) &&
			                      anchored_at( hud, "inputs", hud::anchor_t::bottom_left, 0.025f, -0.044f ) &&
			                      anchored_at( hud, "speed", hud::anchor_t::bottom, 0.0f, -0.044f ) &&
			                      anchored_at( hud, "attempt", hud::anchor_t::bottom_right, -0.025f, -0.044f );
			hud.remove( );

			return anchored;
		}

		// each mode and map picks its layout, and the layouts' names read back.
		bool layout_names_ok( ) {
			using hud::layout_id_t;

			const bool choose = hud::choose_layout( run_mode_t::run, true ) == layout_id_t::challenge_mode &&
			                    hud::choose_layout( run_mode_t::run, false ) == layout_id_t::fullgame &&
			                    hud::choose_layout( run_mode_t::practice, true ) == layout_id_t::practice &&
			                    hud::choose_layout( run_mode_t::practice, false ) == layout_id_t::practice;

			bool names = true;

			for( std::size_t index = 0; index < hud::layout_count; ++index ) {
				layout_id_t named{ };
				names = names && hud::layout_named( hud::layout_name( static_cast< layout_id_t >( index ) ), named ) &&
				        named == static_cast< layout_id_t >( index ) && hud::layout_label( named ) != nullptr;
			}

			layout_id_t coop{ };
			names = names && !hud::layout_named( "coop", coop ) && !hud::layout_named( nullptr, coop ) &&
			        !hud::layout_name( layout_id_t::count );

			return choose && names;
		}

		// a placement's setting text, written and read.
		bool placement_text_ok( ) {
			const hud::placement_t placement{ { hud::anchor_t::top_right, -0.025f, 0.044f }, true };
			hud::placement_t       read{ };
			const bool             text =
			    hud::format_placement( placement ) == "1 top_right -0.025 0.044" &&
			    hud::parse_placement( "1 top_right -0.025 0.044", read ) && hud::same_placement( read, placement ) &&
			    hud::parse_placement( "0 center 0 -0.5", read ) && !read.m_visible &&
			    read.m_layout.m_anchor == hud::anchor_t::center && !hud::parse_placement( "1 top_right 0.1", read ) &&
			    !hud::parse_placement( "2 top_left 0 0", read ) && !hud::parse_placement( "1 top_left 0 0 0", read ) &&
			    !hud::parse_placement( "1 top_left 1.5 0", read ) && !hud::parse_placement( "1 nowhere 0 0", read ) &&
			    !hud::parse_placement( nullptr, read ) && read.m_layout.m_anchor == hud::anchor_t::center;

			return text;
		}

		// one frame of that state, and the layout the HUD uses after it.
		hud::layout_id_t layout_after_frame( Events& events, const hud::Hud& hud, const game_state_t& state ) {
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );

			return hud.layout( );
		}

		// each mode uses its layout: practice mode always, else challenge mode or fullgame by the map's flag,
		// coop included. the HUD picks it only when the mode or the flag changes.
		bool test_layout_choice( ) {
			using hud::layout_id_t;

			const bool names = layout_names_ok( ) && placement_text_ok( );

			// a coop host in a challenge mode map: the challenge mode layout.
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;

			if( !hud.install( sources ) )
				return false;

			game_state_t state{ };
			state.m_map[ 0 ]       = 'x';
			state.m_challenge_mode = true;
			state.m_coop_role      = coop_role_t::host;
			const bool coop_cm     = layout_after_frame( events, hud, state ) == layout_id_t::challenge_mode &&
			                     hud.registry( ).selected( ) == layout_id_t::challenge_mode;

			// the pause menu's switch to practice and back, then a fullgame map.
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practice = hud.layout( ) == layout_id_t::practice &&
			                      layout_after_frame( events, hud, state ) == layout_id_t::practice;
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool run = hud.layout( ) == layout_id_t::challenge_mode;

			// the status chips sit elsewhere in the fullgame layout, so they move.
			hud.registry( ).set_placement( 1, layout_id_t::fullgame,
			                               { { hud::anchor_t::top_left, 0.1f, 0.1f }, true } );
			state.m_challenge_mode = false;
			const bool fullgame    = layout_after_frame( events, hud, state ) == layout_id_t::fullgame;

			// the HUD shows, so the switch fades: the elements that go fade out
			// first, and the rest follow once the fade's time has passed.
			const bool fading = hud.registry( ).switching( );

			for( int step = 0; step < 10; ++step )
				layout_after_frame( events, hud, state );

			const bool done = !hud.registry( ).switching( ) && hud.registry( ).selected( ) == layout_id_t::fullgame;
			hud.remove( );

			return names && coop_cm && practice && run && fullgame && fading && done;
		}

		// is this element shown in that layout?
		bool shows( const hud::HudRegistry& registry, const char* id, hud::layout_id_t layout ) {
			const std::size_t index = element_index( registry, id );

			return index < registry.count( ) && registry.placement( index, layout ).m_visible;
		}

		// the default layouts: challenge mode and practice show the CM timer, fullgame shows the fullgame
		// timer in the same corner and no attempt element.
		bool test_layout_defaults( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::Hud           hud;
			fullgame::Timer    timer;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;
			fullgame::FullgameHud fullgame_hud;

			if( !hud.install( sources ) || !timer.install( { &events, nullptr, &config, nullptr } ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			const hud::HudRegistry& registry = hud.registry( );
			using hud::layout_id_t;
			const bool cm = shows( registry, "timer", layout_id_t::challenge_mode ) &&
			                !shows( registry, "fullgame", layout_id_t::challenge_mode ) &&
			                shows( registry, "status", layout_id_t::challenge_mode );
			const bool full = shows( registry, "fullgame", layout_id_t::fullgame ) &&
			                  !shows( registry, "timer", layout_id_t::fullgame ) &&
			                  shows( registry, "status", layout_id_t::fullgame );
			const bool practice = shows( registry, "timer", layout_id_t::practice ) &&
			                      !shows( registry, "fullgame", layout_id_t::practice ) &&
			                      shows( registry, "status", layout_id_t::practice );

			// a lighter default: no inputs, speed, velocity or attempt
			// in any mode's layout; each is in the editor's picker.
			bool light = true;

			for( std::size_t index = 0; index < hud::layout_count; ++index ) {
				for( const char* id : { "inputs", "speed", "velocity", "attempt" } )
					light = light && !shows( registry, id, static_cast< layout_id_t >( index ) );
			}

			const bool corner = stored_text( registry, "fullgame", "fullgame" ) == "1 top_left 0.025 0.044" &&
			                    stored_text( registry, "cm", "fullgame" ) == "0 top_left 0.025 0.044";
			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			return cm && full && practice && light && corner;
		}

		// frames past a layout switch's fade, then how many of the CM timer and the attempts draw: 2 or 0.
		int drawn_after_fade( Events& events, const hud::HudRegistry& registry, const game_state_t& state,
		                      std::size_t attempt ) {
			for( int step = 0; step < 20; ++step )
				events.dispatch( frame_event_t{ 0, 0.016f, &state } );

			return static_cast< int >( registry.drawn( 0 ) ) + static_cast< int >( registry.drawn( attempt ) );
		}

		// practice out of challenge mode has no chamber timer to run: the CM
		// timer and the attempts stay away there, back in challenge mode and in
		// the editor's preview, and the layout keeps them.
		bool test_practice_out_of_challenge( ) {
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;

			if( !hud.install( sources ) )
				return false;

			hud::HudRegistry& registry = hud.registry( );
			const std::size_t attempt  = element_index( registry, "attempt" );

			registry.set_placement( attempt, hud::layout_id_t::practice, { registry.layout( attempt ), true } );

			game_state_t state{ };
			state.m_map[ 0 ] = 'x';

			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const int story = drawn_after_fade( events, registry, state, attempt );
			hud.set_preview( true );
			const int preview = drawn_after_fade( events, registry, state, attempt );
			hud.set_preview( false );
			const int after        = drawn_after_fade( events, registry, state, attempt );
			state.m_challenge_mode = true;
			const int challenge    = drawn_after_fade( events, registry, state, attempt );

			// a fullgame map in Run mode, and back to practice there.
			state.m_challenge_mode = false;
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const int run = drawn_after_fade( events, registry, state, attempt );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const int  again = drawn_after_fade( events, registry, state, attempt );
			const bool kept  = registry.placement( 0, hud::layout_id_t::practice ).m_visible;
			hud.remove( );

			if( story != 0 || preview != 2 || after != 0 || challenge != 2 || run != 0 || again != 0 || !kept )
				std::printf( "    practice out of challenge mode: story %d preview %d after %d challenge %d run %d "
				             "again %d kept %d\n",
				             story, preview, after, challenge, run, again, kept );

			return story == 0 && preview == 2 && after == 0 && challenge == 2 && run == 0 && again == 0 && kept;
		}

		// is this element so placed in that layout?
		bool placed_at( const hud::HudRegistry& registry, const char* id, hud::layout_id_t layout, bool visible,
		                hud::anchor_t anchor, float x, float y ) {
			const std::size_t index = element_index( registry, id );
			if( index >= registry.count( ) )
				return false;

			const hud::placement_t place = registry.placement( index, layout );

			return place.m_visible == visible && place.m_layout.m_anchor == anchor &&
			       near( place.m_layout.m_x, x, 0.0001f ) && near( place.m_layout.m_y, y, 0.0001f );
		}

		// one start on the old config: every layout has what the player changed, and the old settings are gone.
		bool single_layout_moved( const TempFolder& folder, bool first ) {
			using hud::layout_id_t;
			Config             config;
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			fullgame::Timer    timer;
			hud::hud_sources_t sources{ };
			sources.m_ui        = &ui;
			sources.m_config    = &config;
			sources.m_events    = &events;
			sources.m_user_data = folder.path( );
			fullgame::FullgameHud fullgame_hud;

			if( !config.load( folder.path( ) ) || !hud.install( sources ) ||
			    !timer.install( { &events, nullptr, &config, nullptr } ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			const hud::HudRegistry& registry = hud.registry( );
			bool                    ok       = true;

			for( std::size_t index = 0; index < hud::layout_count; ++index ) {
				const auto layout  = static_cast< layout_id_t >( index );
				const bool chamber = layout != layout_id_t::fullgame;
				ok = ok && placed_at( registry, "status", layout, true, hud::anchor_t::top_right, -0.025f, 0.044f ) &&
				     placed_at( registry, "speed", layout, true, hud::anchor_t::bottom, 0.0f, -0.044f ) &&
				     placed_at( registry, "inputs", layout, false, hud::anchor_t::bottom_left, 0.025f, -0.044f ) &&
				     placed_at( registry, "attempt", layout, chamber, hud::anchor_t::top_left, 0.5f, 0.5f ) &&
				     placed_at( registry, "timer", layout, chamber, hud::anchor_t::top_left, 0.3f, 0.044f ) &&
				     placed_at( registry, "fullgame", layout, !chamber, hud::anchor_t::top_left, 0.1f, 0.3f );
			}

			// the first start reset them; the second doesn't register them.
			const bool reset = first ? near( config.decimal( config.find( "hud_timer_x" ) ), 0.025f ) &&
			                               !config.toggle( config.find( "hud_inputs_visible" ) ) &&
			                               std::strcmp( config.text( config.find( "hud_attempt_anchor" ) ),
			                                            "bottom_right" ) == 0
			                         : config.find( "hud_timer_x" ) == invalid_setting &&
			                               config.find( "hud.cm.timer" ) == invalid_setting;

			if( first && !config.save( ) )
				return false;

			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			return ok && reset;
		}

		// a one-layout config moves once: what the player changed goes into every layout it is right for,
		// and the old settings go back to their defaults.
		bool test_single_layout_migration( ) {
			using hud::layout_id_t;
			TempFolder folder{ "hud_single_layout" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nhud_status_anchor = top_left\nhud_status_x = 0.805\nhud_status_y = "
			            "0.044\nhud_attempt_anchor = top_left\n"
			            "hud_attempt_x = 0.5\nhud_attempt_y = 0.5\nhud_attempt_visible = 1\nhud_speed_visible = "
			            "1\nhud_inputs_visible = 0\nhud_timer_x = 0.3\nhud_fullgame_x = 0.1\nhud_fullgame_y = 0.3\n" );
			// the second time, from the saved layouts alone.
			return single_layout_moved( folder, true ) && single_layout_moved( folder, false );
		}

		// snapping to the screen's edges, centre and safe margin and to other
		// boxes, the guides for each, Alt (distance 0), and clamping.
		bool test_snap( ) {
			using hud::box_t;
			using hud::clamp_box;
			using hud::guide_source_t;
			using hud::hit_box;
			using hud::snap_box;
			using hud::snap_t;
			const float width = 1600.0f, height = 900.0f, margin = 40.0f, distance = 8.0f;

			// 5 px from the left edge: snaps onto it, with a vertical guide at 0.
			snap_t     snap = snap_box( { 5.0f, 300.0f, 200.0f, 100.0f }, nullptr, 0, width, height, margin, distance );
			const bool edge = near( snap.m_box.m_x, 0.0f ) && near( snap.m_box.m_y, 300.0f ) &&
			                  snap.m_guide_count == 1 && snap.m_guides[ 0 ].m_vertical &&
			                  near( snap.m_guides[ 0 ].m_position, 0.0f ) &&
			                  snap.m_guides[ 0 ].m_source == guide_source_t::screen_edge;

			// centre 6 px right of the screen's centre: centred.
			snap = snap_box( { 706.0f, 300.0f, 200.0f, 100.0f }, nullptr, 0, width, height, margin, distance );
			const bool centre = near( snap.m_box.m_x, 700.0f ) && snap.m_guide_count == 1 &&
			                    snap.m_guides[ 0 ].m_source == guide_source_t::screen_center;

			// bottom edge 3 px past the safe margin: onto it, horizontal guide at 860.
			snap = snap_box( { 300.0f, 763.0f, 200.0f, 100.0f }, nullptr, 0, width, height, margin, distance );
			const bool safety = near( snap.m_box.m_y, 760.0f ) && snap.m_guide_count == 1 &&
			                    !snap.m_guides[ 0 ].m_vertical && near( snap.m_guides[ 0 ].m_position, 860.0f ) &&
			                    snap.m_guides[ 0 ].m_source == guide_source_t::safe_margin;

			// another element: its right edge (520) and top (200); both snap.
			const box_t other[]{ { 300.0f, 200.0f, 220.0f, 80.0f } };
			snap             = snap_box( { 524.0f, 202.0f, 150.0f, 60.0f }, other, 1, width, height, margin, distance );
			bool both_guides = snap.m_guide_count == 2;

			for( std::size_t index = 0; index < snap.m_guide_count; ++index )
				both_guides = both_guides && snap.m_guides[ index ].m_source == guide_source_t::element;

			const bool element = near( snap.m_box.m_x, 520.0f ) && near( snap.m_box.m_y, 200.0f ) && both_guides;

			// out of reach of everything: stays, no guides.
			snap = snap_box( { 250.0f, 333.0f, 200.0f, 100.0f }, other, 1, width, height, margin, distance );
			const bool stays = near( snap.m_box.m_x, 250.0f ) && near( snap.m_box.m_y, 333.0f ) &&
			                   snap.m_guide_count == 0;

			// Alt: no snapping and no guides, even 2 px from an edge.
			snap            = snap_box( { 2.0f, 300.0f, 200.0f, 100.0f }, other, 1, width, height, 0.0f, 0.0f );
			const bool free = near( snap.m_box.m_x, 2.0f ) && snap.m_guide_count == 0;

			// dragged past the corner: back on the screen, snapping or not.
			snap               = snap_box( { 1500.0f, -60.0f, 200.0f, 100.0f }, nullptr, 0, width, height, 0.0f, 0.0f );
			const bool clamped = same_box( snap.m_box, { 1400.0f, 0.0f, 200.0f, 100.0f } ) &&
			                     same_box( clamp_box( { -50.0f, 870.0f, 200.0f, 100.0f }, width, height ),
			                               { 0.0f, 800.0f, 200.0f, 100.0f } ) &&
			                     same_box( clamp_box( { 30.0f, 30.0f, 2000.0f, 100.0f }, width, height ),
			                               { 0.0f, 30.0f, 2000.0f, 100.0f } );

			// the topmost box under a point; empty boxes are never hit.
			const box_t boxes[]{
			    { 0.0f, 0.0f, 100.0f, 100.0f }, { 50.0f, 50.0f, 100.0f, 100.0f }, { 60.0f, 60.0f, 0.0f, 0.0f } };
			const bool hits = hit_box( boxes, 3, 70.0f, 70.0f ) == 1 && hit_box( boxes, 3, 10.0f, 10.0f ) == 0 &&
			                  hit_box( boxes, 3, 300.0f, 10.0f ) == -1 && hit_box( nullptr, 0, 1.0f, 1.0f ) == -1;

			return edge && centre && safety && element && stays && free && clamped && hits;
		}

		// the registry keeps one placement per layout and element; set and reset change the selected layout
		// only, for a mod's element too.
		bool test_registry_layout( ) {
			using hud::layout_id_t;
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, nullptr );
			const bool added =
			    registry.add( { "timer", "screens/hud/timer.rml", "Timer", 0.025f, 0.044f, true } ) &&
			    registry.add( { "hud_value_chip", "/mods/hud_value/chip.rml", "Value chip", 0.4f, 0.2f, true } );

			const bool fresh = added && stored_text( registry, "cm", "timer" ) == "1 top_left 0.025 0.044" &&
			                   registry.selected( ) == layout_id_t::challenge_mode &&
			                   registry.layout( 0 ).m_anchor == hud::anchor_t::top_left &&
			                   near( registry.layout( 0 ).m_x, 0.025f );

			// a layout anchored to the bottom right, in this layout alone.
			const bool set = registry.set_layout( 1, { hud::anchor_t::bottom_right, -0.02f, -0.05f } ) &&
			                 stored_text( registry, "cm", "hud_value_chip" ) == "1 bottom_right -0.02 -0.05" &&
			                 registry.layout( 1 ).m_anchor == hud::anchor_t::bottom_right &&
			                 registry.placement( 1, layout_id_t::fullgame ).m_layout.m_anchor ==
			                     hud::anchor_t::top_left;
			const bool refuse = !registry.set_layout( 1, { hud::anchor_t::top_left, 1.5f, 0.0f } ) &&
			                    !registry.set_layout( 7, { } ) && !registry.set_placement( 0, layout_id_t::count, { } );
			const bool hidden = registry.set_visible( 1, false ) && !registry.visible( 1 ) &&
			                    registry.placement( 1, layout_id_t::practice ).m_visible;

			// another layout shows its own placements; reset changes only it.
			registry.select( layout_id_t::practice, 0.0, false );
			const bool other = registry.selected( ) == layout_id_t::practice && registry.visible( 1 ) &&
			                   registry.layout( 1 ).m_anchor == hud::anchor_t::top_left;
			registry.set_layout( 1, { hud::anchor_t::center, 0.0f, 0.1f } );
			registry.reset( 1 );
			const bool reset =
			    registry.layout( 1 ).m_anchor == hud::anchor_t::top_left && near( registry.layout( 1 ).m_x, 0.4f ) &&
			    near( registry.layout( 1 ).m_y, 0.2f ) && registry.visible( 1 ) &&
			    registry.placement( 1, layout_id_t::challenge_mode ).m_layout.m_anchor == hud::anchor_t::bottom_right;

			// without a config the registry keeps the layouts itself.
			hud::HudRegistry bare;
			bare.install( ui, nullptr );
			const bool kept = bare.add( { "bare", "x.rml", "Bare", 0.1f, 0.1f, true } ) &&
			                  bare.set_layout( 0, { hud::anchor_t::center, 0.0f, 0.1f } ) &&
			                  bare.layout( 0 ).m_anchor == hud::anchor_t::center &&
			                  near( bare.layout( 0 ).m_y, 0.1f ) &&
			                  bare.placement( 0, layout_id_t::fullgame ).m_layout.m_anchor == hud::anchor_t::top_left;
			bare.remove( );
			registry.remove( );

			return fresh && set && refuse && hidden && other && reset && kept;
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
			game_state_t   m_state{ };
			std::uint32_t  m_closed{ };
			bool           m_saved{ };

			// the coop connection the engine would read, and how often it was read.
			coop_connection_t m_connection{ };
			std::uint32_t     m_connection_reads{ };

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
				m_hud.remove( );
			}

			bool start( ) {
				hud::hud_sources_t sources{ };
				sources.m_ui                  = &m_ui;
				sources.m_config              = &m_config;
				sources.m_events              = &m_events;
				sources.m_connection          = &editor_rig_t::read_connection;
				sources.m_connection_context  = this;
				sources.m_latency             = &editor_rig_t::read_latency;
				sources.m_latency_context     = this;
				sources.m_view_offset         = &editor_rig_t::read_view_offset;
				sources.m_view_offset_context = this;

				if( !m_hud.install( sources ) || !m_editor.install( { &m_ui, &m_events, &m_hud, nullptr } ) )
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

		bool on_screen( const hud::box_t& box ) {
			return box.m_x >= -0.01f && box.m_y >= -0.01f && box.m_x + box.m_width <= 1600.01f &&
			       box.m_y + box.m_height <= 900.01f;
		}

		// count frames of the rig's level, each seconds long.
		void run_frames( editor_rig_t& rig, int count, float seconds = 0.016f ) {
			for( int frame = 0; frame < count; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, seconds, &rig.m_state } );
		}

		// the editor costs nothing closed: frames never reach it; open, it
		// measures every frame and shows sample values; closed again, nothing.
		bool test_editor_closed_cost( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			for( int frame = 0; frame < 10; ++frame )
				rig.frame( );

			const bool closed = rig.m_measured.m_calls == 0 && !rig.m_editor.showing( ) && !rig.m_hud.preview( );

			const bool opened = rig.open( ) && rig.m_editor.showing( ) &&
			                    rig.m_ui.showing( hud::HudEditor::screen_id ) && rig.m_hud.preview( ) &&
			                    rig.m_hud.split_count( ) == 3;
			const std::uint32_t before = rig.m_measured.m_calls;
			rig.frame( );

			// a frame for each element shown (the readouts, the performance overlay, the movement stats, inputs, speed
			// and attempt are off).
			const bool measuring = rig.m_measured.m_calls > before &&
			                       rig.m_editor.item_count( ) == rig.shown_count( ) &&
			                       rig.shown_count( ) == hud::Hud::element_count + 1 - 9;

			rig.m_editor.done( );
			const std::uint32_t after = rig.m_measured.m_calls;

			for( int frame = 0; frame < 10; ++frame )
				rig.frame( );

			const bool quiet = rig.m_measured.m_calls == after && !rig.m_hud.preview( ) &&
			                   rig.m_hud.split_count( ) == 0 && rig.m_closed == 1 && rig.m_saved &&
			                   !rig.m_ui.showing( hud::HudEditor::screen_id );

			return closed && opened && measuring && quiet;
		}

		// a drag moves the element live, snaps it to the screen edge with a
		// guide, Alt drags freely, nothing leaves the screen, and the drop
		// saves it anchored to the nearest region. arrows nudge.
		bool test_editor_drag( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudEditor&   editor = rig.m_editor;
			const std::size_t chip   = rig.find( "hud_value_chip" );
			const hud::box_t  start  = rig.box( chip );  // 640, 360, 240x100

			// grab its middle, drag towards the right edge, 5 px short of it.
			editor.press( start.m_x + 120.0f, start.m_y + 50.0f );
			const bool grabbed = editor.dragging( ) && editor.selected( ) == static_cast< std::int32_t >( chip );
			editor.move( 1600.0f - 5.0f - 120.0f, 400.0f, false );
			const hud::box_t snapped = rig.box( chip );
			const bool       snap    = near( snapped.m_x + snapped.m_width, 1600.0f ) && editor.guide_count( ) >= 1 &&
			                  editor.guides( )[ 0 ].m_vertical && near( editor.guides( )[ 0 ].m_position, 1600.0f );

			// with Alt, 5 px short stays 5 px short; past the edge stays on screen.
			editor.move( 1600.0f - 5.0f - 120.0f, 400.0f, true );
			const bool free = near( rig.box( chip ).m_x + 240.0f, 1595.0f ) && editor.guide_count( ) == 0;
			editor.move( 2400.0f, -300.0f, true );
			const bool inside = near( rig.box( chip ).m_x, 1360.0f ) && near( rig.box( chip ).m_y, 0.0f );

			// dropped at the top right: saved anchored there, the right edge on the screen's.
			editor.release( 2400.0f, -300.0f, true );
			const hud::layout_t saved   = rig.m_hud.registry( ).layout( chip );
			const bool          dropped = !editor.dragging( ) && editor.guide_count( ) == 0 &&
			                     saved.m_anchor == hud::anchor_t::top_right && near( saved.m_x, 0.0f, 0.0001f ) &&
			                     near( saved.m_y, 0.0f, 0.0001f ) &&
			                     std::strncmp( stored_text( rig.m_hud.registry( ), "cm", "hud_value_chip" ).c_str( ),
			                                   "1 top_right ", 12 ) == 0;

			// arrows: 1 px, 10 with Shift; clamped at the edge.
			editor.key( ui_key::left, false );
			editor.key( ui_key::down, true );
			const hud::box_t nudged = rig.box( chip );
			editor.key( ui_key::right, true );
			const bool nudge = near( nudged.m_x, 1359.0f ) && near( nudged.m_y, 10.0f ) &&
			                   near( rig.box( chip ).m_x, 1360.0f );

			// a click on nothing selects nothing and drags nothing.
			editor.press( 800.0f, 450.0f );
			const bool empty = editor.selected( ) == -1 && !editor.dragging( );

			return grabbed && snap && free && inside && dropped && nudge && empty;
		}

		// snapping to another element (the speed element's left edge), Reset
		// for one element, Cancel back to the layout from the start, a hidden
		// element without a frame and one removed.
		bool test_editor_reset_cancel( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t chip     = rig.find( "hud_value_chip" );
			const std::size_t speed    = rig.find( "speed" );
			const std::size_t timer    = rig.find( "timer" );

			// speed is off by default: on, to snap to.
			registry.set_visible( speed, true );
			registry.set_visible( rig.find( "attempt" ), false );
			const hud::layout_t before = registry.layout( timer );

			if( !rig.open( ) )
				return false;

			// the hidden element has no frame, and a press where it would be finds nothing.
			const bool listed = !rig.m_editor.item( rig.find( "attempt" ) ) && rig.m_editor.item( chip ) &&
			                    rig.m_editor.item( chip )->m_measured;
			rig.m_editor.select( static_cast< std::int32_t >( rig.find( "attempt" ) ) );
			const bool unselected = rig.m_editor.selected( ) == -1;

			// drag the chip so its left edge lands 4 px off the speed element's.
			const hud::box_t target = rig.box( speed );
			const hud::box_t held   = rig.box( chip );
			rig.m_editor.press( held.m_x + 10.0f, held.m_y + 10.0f );
			rig.m_editor.move( target.m_x + 4.0f + 10.0f, 500.0f, false );
			bool guide = false;

			for( std::size_t index = 0; index < rig.m_editor.guide_count( ); ++index )
				guide = guide || ( rig.m_editor.guides( )[ index ].m_vertical &&
				                   near( rig.m_editor.guides( )[ index ].m_position, target.m_x ) );

			const bool aligned = near( rig.box( chip ).m_x, target.m_x ) && guide;
			rig.m_editor.release( target.m_x + 4.0f + 10.0f, 500.0f, false );

			// Reset puts the selected element back.
			rig.m_editor.reset_selected( );
			const bool reset = registry.layout( chip ).m_anchor == hud::anchor_t::top_left &&
			                   near( registry.layout( chip ).m_x, 0.4f );

			// move the timer, remove it (Delete), then Cancel: as it was, hidden attempt included.
			rig.m_editor.select( static_cast< std::int32_t >( timer ) );
			rig.m_editor.key( ui_key::down, true );
			rig.m_editor.key( ui_key::del, false );
			const bool moved = !near( registry.layout( timer ).m_y, before.m_y, 0.0001f ) &&
			                   !registry.visible( timer ) && rig.m_editor.selected( ) == -1 &&
			                   !rig.m_editor.item( timer )->m_shown;
			rig.m_editor.key( ui_key::escape, false );
			const hud::layout_t after     = registry.layout( timer );
			const bool          cancelled = !rig.m_editor.showing( ) && rig.m_closed == 1 && !rig.m_saved &&
			                       after.m_anchor == before.m_anchor && near( after.m_x, before.m_x, 0.0001f ) &&
			                       near( after.m_y, before.m_y, 0.0001f ) && registry.visible( timer ) &&
			                       !registry.visible( rig.find( "attempt" ) );

			// Reset all, then Enter keeps it.
			registry.set_layout( timer, { hud::anchor_t::bottom_right, -0.1f, -0.1f } );
			const bool again = rig.open( );
			rig.m_editor.reset_all( );
			rig.m_editor.key( ui_key::enter, false );
			const bool all = again && registry.layout( timer ).m_anchor == hud::anchor_t::top_left &&
			                 near( registry.layout( timer ).m_x, 0.025f ) &&
			                 !registry.visible( rig.find( "attempt" ) ) && rig.m_closed == 2 && rig.m_saved;

			return listed && unselected && aligned && reset && moved && cancelled && all;
		}

		// Apply and Add for all layouts carry the edited layout to the others.
		bool all_layouts_applied( editor_rig_t& rig, std::size_t chip, std::size_t timer ) {
			using hud::layout_id_t;
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			// Apply to all layouts: the fullgame setup of one element becomes
			// the place and options of the other two.
			editor.select( chip );
			registry.set_layout( chip, { hud::anchor_t::bottom_left, -0.2f, -0.2f } );
			const bool applied = editor.apply_all( ) &&
			                     hud::same_placement( registry.placement( chip, layout_id_t::challenge_mode ),
			                                          registry.placement( chip, layout_id_t::fullgame ) ) &&
			                     hud::same_placement( registry.placement( chip, layout_id_t::practice ),
			                                          registry.placement( chip, layout_id_t::fullgame ) );

			// Add for all layouts: the hidden timer is shown in every one, from
			// the edited layout's place.
			const bool shown_all = editor.set_shown_all( timer, true ) &&
			                       registry.placement( timer, layout_id_t::challenge_mode ).m_visible &&
			                       registry.placement( timer, layout_id_t::fullgame ).m_visible &&
			                       registry.placement( timer, layout_id_t::practice ).m_visible &&
			                       hud::same_placement( registry.placement( timer, layout_id_t::practice ),
			                                            registry.placement( timer, layout_id_t::fullgame ) );

			if( !( applied && shown_all ) )
				std::printf( "  applied=%d shown_all=%d\n", applied, shown_all );

			return applied && shown_all;
		}

		// Done keeps a change made in another layout; Cancel puts every layout back.
		bool done_keeps_cancel_restores( editor_rig_t& rig, std::size_t chip ) {
			using hud::layout_id_t;
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			// a change kept with Done; the HUD shows the CM layout again.
			editor.select( static_cast< std::int32_t >( chip ) );
			editor.key( ui_key::right, true );
			editor.done( );
			const bool done = !editor.showing( ) && registry.selected( ) == layout_id_t::challenge_mode &&
			                  !registry.switching( ) &&
			                  !near( registry.placement( chip, layout_id_t::fullgame ).m_layout.m_x, 0.4f, 0.0001f );

			// Cancel after editing the practice layout: every layout as it was.
			const hud::placement_t before = registry.placement( chip, layout_id_t::practice );
			const bool             again  = rig.open( ) && editor.layout( ) == layout_id_t::challenge_mode;
			editor.pick_layout( layout_id_t::practice );
			editor.select( static_cast< std::int32_t >( chip ) );
			editor.remove_selected( );
			const bool changed = !registry.placement( chip, layout_id_t::practice ).m_visible;
			editor.cancel( );
			const bool cancelled = again && changed &&
			                       hud::same_placement( registry.placement( chip, layout_id_t::practice ), before ) &&
			                       registry.selected( ) == layout_id_t::challenge_mode;

			if( !( done && cancelled ) )
				std::printf( "  done=%d cancelled=%d\n", done, cancelled );

			return done && cancelled;
		}

		// the editor can edit another layout than the one in use, which the HUD shows meanwhile and the one
		// in use keeps. Done keeps the changes; Cancel puts every layout back.
		bool test_editor_layouts( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::size_t chip     = rig.find( "hud_value_chip" );
			const std::size_t timer    = rig.find( "timer" );
			registry.set_layout( chip, { hud::anchor_t::bottom_right, -0.1f, -0.1f } );

			if( !rig.open( ) )
				return false;

			const bool opened = editor.layout( ) == layout_id_t::challenge_mode &&
			                    registry.selected( ) == layout_id_t::challenge_mode;

			// the fullgame layout: shown while the CM one stays in use.
			editor.pick_layout( layout_id_t::fullgame );
			const bool picked = editor.layout( ) == layout_id_t::fullgame &&
			                    registry.selected( ) == layout_id_t::fullgame &&
			                    rig.m_hud.layout( ) == layout_id_t::challenge_mode && registry.switching( );

			for( int frame = 0; frame < 10; ++frame )
				rig.frame( );

			const bool faded = !registry.switching( ) && registry.layout( chip ).m_anchor == hud::anchor_t::top_left;

			// the timer is hidden there, its frame faded out; added (and so
			// selected) and nudged, there only.
			const bool hidden_there = !rig.m_editor.item( timer )->m_shown;
			const bool added        = editor.set_shown( timer, true ) &&
			                   editor.selected( ) == static_cast< std::int32_t >( timer );
			rig.frame( );
			editor.key( ui_key::down, true );
			const hud::placement_t full   = registry.placement( timer, layout_id_t::fullgame );
			const hud::placement_t cm     = registry.placement( timer, layout_id_t::challenge_mode );
			const bool             edited = hidden_there && added && full.m_visible &&
			                    !near( full.m_layout.m_y, 0.044f, 0.0001f ) && cm.m_visible &&
			                    near( cm.m_layout.m_y, 0.044f, 0.0001f ) &&
			                    std::strncmp( stored_text( rig.m_hud.registry( ), "fullgame", "timer" ).c_str( ),
			                                  "1 top_left ", 11 ) == 0;

			// Reset layout: the fullgame one only.
			editor.reset_all( );
			const bool reset = !registry.placement( timer, layout_id_t::fullgame ).m_visible &&
			                   registry.placement( chip, layout_id_t::challenge_mode ).m_layout.m_anchor ==
			                       hud::anchor_t::bottom_right;

			const bool all = all_layouts_applied( rig, chip, timer );

			const bool closed = done_keeps_cancel_restores( rig, chip );

			return opened && picked && faded && edited && reset && all && closed;
		}

		// with all layouts on, each edit lands in every layout.
		bool edits_reach_every_layout( editor_rig_t& rig, std::size_t chip, std::size_t timer,
		                               std::size_t practice_only, const hud::placement_t& cm_before ) {
			using hud::layout_id_t;
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			// added in every layout, from the edited one's place.
			const bool added = editor.set_shown( timer, true ) &&
			                   registry.placement( timer, layout_id_t::challenge_mode ).m_visible &&
			                   registry.placement( timer, layout_id_t::fullgame ).m_visible &&
			                   registry.placement( timer, layout_id_t::practice ).m_visible;

			// moved in every layout; still hidden in practice.
			editor.select( static_cast< std::int32_t >( chip ) );
			rig.frame( );
			editor.key( ui_key::down, true );
			const hud::placement_t cm       = registry.placement( chip, layout_id_t::challenge_mode );
			const hud::placement_t full     = registry.placement( chip, layout_id_t::fullgame );
			const hud::placement_t practice = registry.placement( chip, layout_id_t::practice );
			const bool             moved = !hud::same_placement( cm, cm_before ) && hud::same_placement( full, cm ) &&
			                   practice.m_layout.m_anchor == cm.m_layout.m_anchor &&
			                   near( practice.m_layout.m_x, cm.m_layout.m_x, 0.0001f ) &&
			                   near( practice.m_layout.m_y, cm.m_layout.m_y, 0.0001f ) && !practice.m_visible;

			// the size in every layout; fullgame keeps its own opacity.
			editor.set_option( hud::option_size, 120 );
			const bool restyled = registry.values( chip, layout_id_t::challenge_mode )[ hud::option_size ] == 120 &&
			                      registry.values( chip, layout_id_t::fullgame )[ hud::option_size ] == 120 &&
			                      registry.values( chip, layout_id_t::practice )[ hud::option_size ] == 120 &&
			                      registry.values( chip, layout_id_t::fullgame )[ hud::option_opacity ] == 40 &&
			                      registry.values( chip, layout_id_t::challenge_mode )[ hud::option_opacity ] != 40;

			// shown everywhere, the practice-only element stays hidden outside practice.
			editor.pick_layout( layout_id_t::practice );
			const bool held = editor.set_shown( practice_only, true ) &&
			                  registry.placement( practice_only, layout_id_t::practice ).m_visible &&
			                  !registry.placement( practice_only, layout_id_t::challenge_mode ).m_visible &&
			                  !registry.placement( practice_only, layout_id_t::fullgame ).m_visible;

			// removed from every layout.
			editor.select( static_cast< std::int32_t >( timer ) );
			editor.remove_selected( );
			const bool removed = !registry.placement( timer, layout_id_t::challenge_mode ).m_visible &&
			                     !registry.placement( timer, layout_id_t::fullgame ).m_visible &&
			                     !registry.placement( timer, layout_id_t::practice ).m_visible;

			if( !( added && moved && restyled && held && removed ) )
				std::printf( "  added=%d moved=%d restyled=%d held=%d removed=%d\n", added, moved, restyled, held,
				             removed );

			return added && moved && restyled && held && removed;
		}

		// Reset all layouts, this layout only, Copy to all, then Cancel.
		bool reset_copy_cancel( editor_rig_t& rig, std::size_t chip, std::size_t practice_only,
		                        const hud::placement_t& cm_before ) {
			using hud::layout_id_t;
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			// Reset all layouts: the chip back to its defaults in every one.
			editor.reset_all( );
			const bool reset =
			    registry.placement( chip, layout_id_t::challenge_mode ).m_layout.m_anchor == hud::anchor_t::top_left &&
			    registry.placement( chip, layout_id_t::fullgame ).m_layout.m_anchor == hud::anchor_t::top_left &&
			    registry.placement( chip, layout_id_t::practice ).m_visible &&
			    registry.values( chip, layout_id_t::fullgame )[ hud::option_opacity ] != 40;

			// this layout only again: a nudge leaves the others alone.
			editor.set_all_layouts( false );
			editor.select( static_cast< std::int32_t >( chip ) );
			rig.frame( );
			editor.key( ui_key::right, true );
			const bool alone = !hud::same_placement( registry.placement( chip, layout_id_t::practice ),
			                                         registry.placement( chip, layout_id_t::fullgame ) );

			// Copy to all: every element of the practice layout, exactly, the
			// practice-only one hidden elsewhere.
			const bool copied = editor.copy_to_all( );
			bool       same   = copied;

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				for( const layout_id_t other : { layout_id_t::challenge_mode, layout_id_t::fullgame } ) {
					hud::placement_t expected = registry.placement( index, layout_id_t::practice );

					if( index == practice_only )
						expected.m_visible = false;

					same = same && hud::same_placement( registry.placement( index, other ), expected ) &&
					       registry.values( index, other ) == registry.values( index, layout_id_t::practice );
				}
			}

			// Cancel: every layout as it was.
			editor.cancel( );
			const bool cancelled = hud::same_placement( registry.placement( chip, layout_id_t::challenge_mode ),
			                                            cm_before ) &&
			                       !registry.placement( chip, layout_id_t::practice ).m_visible &&
			                       registry.values( chip, layout_id_t::fullgame )[ hud::option_opacity ] == 40;

			if( !( reset && alone && same && cancelled ) )
				std::printf( "  reset=%d alone=%d same=%d cancelled=%d\n", reset, alone, same, cancelled );

			return reset && alone && same && cancelled;
		}

		// with all layouts on, an edit lands in every layout but touches only what it changed, and a
		// practice-only element stays hidden outside practice. Copy to all copies exactly; Cancel undoes all.
		bool test_editor_all_layouts( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry      = rig.m_hud.registry( );
			hud::HudEditor&   editor        = rig.m_editor;
			const std::size_t chip          = rig.find( "hud_value_chip" );
			const std::size_t timer         = rig.find( "timer" );
			std::size_t       practice_only = registry.count( );

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				if( registry.element( index )->m_practice_only )
					practice_only = index;
			}

			if( practice_only >= registry.count( ) )
				return false;

			// the chip differs per layout: hidden in practice, another opacity in fullgame.
			registry.set_placement( chip, layout_id_t::practice,
			                        { { hud::anchor_t::bottom_left, 0.1f, -0.1f }, false } );
			hud::option_values_t faint   = registry.values( chip, layout_id_t::fullgame );
			faint[ hud::option_opacity ] = 40;
			registry.set_values( chip, layout_id_t::fullgame, faint );
			const hud::placement_t cm_before = registry.placement( chip, layout_id_t::challenge_mode );

			if( !rig.open( ) )
				return false;

			const bool off_at_open = !editor.all_layouts( );
			editor.set_all_layouts( true );

			const bool edits    = edits_reach_every_layout( rig, chip, timer, practice_only, cm_before );
			const bool rest     = reset_copy_cancel( rig, chip, practice_only, cm_before );
			const bool reopened = rig.open( ) && !editor.all_layouts( );

			if( !( off_at_open && edits && rest && reopened ) )
				std::printf( "  off=%d edits=%d rest=%d reopened=%d\n", off_at_open, edits, rest, reopened );

			editor.cancel( );

			return off_at_open && edits && rest && reopened;
		}

		// the picker lists the client's group, then the mods' by name, under headings that count what is on;
		// its window of rows scrolls inside the list, and a search ignores case.
		bool test_picker_list( ) {
			std::vector< hud::picker_entry_t > entries;
			const char* const                  mods[]{ "Zeta tools", "alpha hud", "Mid mod" };

			for( std::size_t index = 0; index < 150; ++index ) {
				const std::size_t group  = index % 4;
				const std::string source = group == 3 ? hud::client_source : mods[ group ];
				entries.push_back(
				    { source, "Element " + std::to_string( 1000 - index ), index, group == 3 && index < 20 } );
			}

			hud::ElementPicker picker;
			picker.set_entries( entries );
			const hud::picker_row_t* rows = picker.rows( );

			// 150 elements and 4 headings; the client's group first (37 of
			// them, 5 on), its labels in order.
			const bool grouped = picker.count( ) == 150 && picker.on_count( ) == 5 && picker.line_count( ) == 154 &&
			                     *picker.row_count( ) == hud::ElementPicker::shown_rows && rows[ 0 ].m_heading &&
			                     std::strcmp( rows[ 0 ].m_label, hud::client_source ) == 0 &&
			                     std::strcmp( rows[ 0 ].m_count, "5 / 37" ) == 0 && !rows[ 1 ].m_heading &&
			                     std::strcmp( rows[ 1 ].m_label, "Element 853" ) == 0 &&
			                     std::strcmp( rows[ 2 ].m_label, "Element 857" ) == 0;

			// the mods after it by name, ignoring case: alpha, Mid, Zeta.
			picker.scroll_to( 38 );
			const bool second = rows[ 0 ].m_heading && std::strcmp( rows[ 0 ].m_label, "alpha hud" ) == 0 &&
			                    std::strcmp( rows[ 0 ].m_count, "0 / 38" ) == 0;
			picker.scroll( 1000 );
			const bool end = picker.first( ) == 154 - hud::ElementPicker::shown_rows &&
			                 !rows[ hud::ElementPicker::shown_rows - 1 ].m_heading && picker.scrolls( ) &&
			                 near( picker.thumb_top( ) + picker.thumb_size( ), 100.0f, 0.01f );
			picker.scroll( -2000 );
			const bool top = picker.first( ) == 0 && near( picker.thumb_top( ), 0.0f );

			// turned on: its row and its heading show it.
			const auto element = static_cast< std::size_t >( rows[ 1 ].m_element );
			const bool on      = !rows[ 1 ].m_on && picker.set_on( element, true ) && rows[ 1 ].m_on &&
			                std::strcmp( rows[ 0 ].m_count, "6 / 37" ) == 0 && picker.on_count( ) == 6 &&
			                !picker.set_on( element, true ) && !picker.set_on( 999, true );

			// a search on labels keeps the headings of groups with a match;
			// one on a group's name lists all of it; none matches nothing.
			picker.set_query( "ELEMENT 99" );
			bool matches = picker.line_count( ) > 0;

			for( std::size_t row = 0; row < *picker.row_count( ); ++row )
				matches = matches &&
				          ( rows[ row ].m_heading || std::strncmp( rows[ row ].m_label, "Element 99", 10 ) == 0 );

			picker.set_query( "mid" );
			const bool group = picker.line_count( ) == 38 && std::strcmp( rows[ 0 ].m_label, "Mid mod" ) == 0 &&
			                   picker.scrolls( );
			picker.set_query( "nothing like it" );
			const bool none = picker.empty( ) && *picker.row_count( ) == 0 && !picker.scrolls( );
			picker.set_query( "" );

			const bool all = picker.line_count( ) == 154;
			if( !( grouped && second && end && top && on && matches && group && none && all ) )
				std::printf( "  grouped=%d second=%d end=%d top=%d on=%d matches=%d group=%d none=%d all=%d\n", grouped,
				             second, end, top, on, matches, group, none, all );

			return grouped && second && end && top && on && matches && group && none && all;
		}

		// 120 elements of two mods, the first three of them shown.
		bool add_fake_elements( hud::HudRegistry& registry ) {
			for( std::size_t index = 0; index < 120; ++index ) {
				hud::hud_element_t element{ "fake_" + std::to_string( index ),
				                            "/mods/fake/element.rml",
				                            "Fake " + std::to_string( index ),
				                            0.1f,
				                            0.1f,
				                            index < 3 };
				element.m_source = index % 2 == 0 ? "Even mod" : "Odd mod";

				if( !registry.add( element ) )
					return false;
			}

			return true;
		}

		// the picker open: the selected element keeps its keys, the search takes them, Escape closes.
		bool picker_keys_ok( editor_rig_t& rig, std::size_t fake ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			// with the picker open the selected element still nudges and takes its options.
			const hud::layout_t before = registry.layout( fake );
			editor.key( ui_key::right, false );
			const bool nudged = editor.picker_open( ) &&
			                    !hud::same_placement( { registry.layout( fake ), true }, { before, true } ) &&
			                    editor.options_shown( );
			const std::int32_t opacity = registry.values( fake )[ hud::option_opacity ];
			editor.step_option( hud::option_opacity, -1.0 );
			const bool edited = editor.picker_open( ) && registry.values( fake )[ hud::option_opacity ] != opacity;

			// while the search has the focus the keys are its own: no nudge, no hiding the bar, no removing.
			editor.searching( true );
			const hud::layout_t place = registry.layout( fake );
			editor.key( ui_key::right, true );
			editor.key( ui_key::a + ( 'h' - 'a' ), false );
			editor.key( ui_key::del, false );
			const bool typed = hud::same_placement( { registry.layout( fake ), true }, { place, true } ) &&
			                   !editor.bar_hidden( ) && registry.visible( fake ) && editor.showing( );

			// Escape closes the picker first, with the search focused or not, then the editor would go.
			editor.key( ui_key::escape, false );
			const bool closed = !editor.picker_open( ) && editor.showing( ) && editor.options_shown( );
			editor.open_picker( );
			editor.key( ui_key::escape, false );
			const bool closed_again = !editor.picker_open( ) && editor.showing( );

			if( !( nudged && edited && typed && closed && closed_again ) )
				std::printf( "  nudged=%d edited=%d typed=%d closed=%d closed_again=%d\n", nudged, edited, typed,
				             closed, closed_again );

			return nudged && edited && typed && closed && closed_again;
		}

		// Remove turns it off in the picker, and another layout lists its own elements.
		bool picker_removes( editor_rig_t& rig, std::size_t fake ) {
			using hud::layout_id_t;
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			const hud::ElementPicker& picker = editor.picker( );

			// Remove: hidden again, its frame fading out, off in the picker.
			editor.remove_selected( );
			editor.open_picker( );
			editor.search( "fake 50" );
			const bool removed = !registry.visible( fake ) && editor.selected( ) == -1 &&
			                     !editor.item( fake )->m_shown && !picker.rows( )[ 1 ].m_on &&
			                     std::strncmp( stored_text( rig.m_hud.registry( ), "cm", "fake_50" ).c_str( ), "0 ",
			                                   2 ) == 0;

			// another layout: the picker shows its elements.
			editor.pick_layout( layout_id_t::fullgame );
			editor.search( "" );
			const bool other = picker.on_count( ) == rig.shown_count( ) && !registry.visible( rig.find( "timer" ) );
			editor.done( );

			if( !( removed && other ) )
				std::printf( "  removed=%d other=%d\n", removed, other );

			return removed && other;
		}

		// the editor with many mods' elements: only shown ones get a frame, the picker finds, adds and
		// removes them, and its search takes the keys only while it has the focus.
		bool test_editor_picker( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			if( !add_fake_elements( registry ) )
				return false;

			if( !rig.open( ) )
				return false;

			rig.frame( );

			const std::size_t elements = registry.count( );
			const bool        framed   = rig.shown_count( ) == hud::Hud::element_count + 1 - 9 + 3 &&
			                    editor.item_count( ) == rig.shown_count( ) && !editor.item( rig.find( "fake_50" ) );

			// every element listed but the two practice-only ones, the shown
			// ones on; closed, nothing of it bound.
			editor.open_picker( );
			const hud::ElementPicker& picker   = editor.picker( );
			const std::size_t         listable = elements - 2;
			const bool                listed   = editor.picker_open( ) && picker.count( ) == listable &&
			                    picker.on_count( ) == rig.shown_count( ) && picker.line_count( ) == listable + 3 &&
			                    picker.scrolls( );

			// found and turned on: a frame, selected, saved in the CM layout only.
			editor.search( "fake 50" );
			const hud::picker_row_t* rows  = picker.rows( );
			const bool               found = *picker.row_count( ) == 2 && rows[ 0 ].m_heading &&
			                   std::strcmp( rows[ 0 ].m_label, "Even mod" ) == 0 && !rows[ 1 ].m_on;
			const auto fake = static_cast< std::size_t >( rows[ 1 ].m_element );
			const bool added =
			    editor.set_shown( fake, true ) && rows[ 1 ].m_on && registry.visible( fake ) &&
			    editor.selected( ) == static_cast< std::int32_t >( fake ) && editor.item( fake ) &&
			    editor.item( fake )->m_shown && !registry.placement( fake, layout_id_t::fullgame ).m_visible &&
			    std::strncmp( stored_text( rig.m_hud.registry( ), "cm", "fake_50" ).c_str( ), "1 ", 2 ) == 0 &&
			    editor.options_shown( );
			rig.frame( );
			const bool measured = editor.item( fake )->m_measured;

			const bool keys = picker_keys_ok( rig, fake );

			const bool removes = picker_removes( rig, fake );

			const bool ok = framed && listed && found && added && measured && keys && removes;
			if( !ok )
				std::printf( "  framed=%d listed=%d found=%d added=%d measured=%d keys=%d removes=%d\n", framed, listed,
				             found, added, measured, keys, removes );

			return ok;
		}

		// the info bar moves to the bottom when an element reaches into its strip at the top (64 dp, 104 on
		// screens narrower than 3:2); with nothing selected it takes the edge the elements cover less.
		bool test_editor_bar_rule( ) {
			const bool top = hud::editor_bar_bottom( { 640.0f, 0.0f, 240.0f, 100.0f }, 1920.0f, 1080.0f ) &&
			                 hud::editor_bar_bottom( { 0.0f, 60.0f, 50.0f, 50.0f }, 1920.0f, 1080.0f );
			const bool below = !hud::editor_bar_bottom( { 640.0f, 68.0f, 240.0f, 100.0f }, 1920.0f, 1080.0f ) &&
			                   !hud::editor_bar_bottom( { 640.0f, 700.0f, 240.0f, 100.0f }, 1920.0f, 1080.0f );
			const bool none   = !hud::editor_bar_bottom( { }, 1920.0f, 1080.0f );
			const bool scaled = hud::editor_bar_bottom( { 0.0f, 80.0f, 50.0f, 50.0f }, 3840.0f, 2160.0f ) &&
			                    !hud::editor_bar_bottom( { 0.0f, 80.0f, 50.0f, 50.0f }, 1920.0f, 1080.0f );
			const bool wrapped = near( hud::editor_bar_strip( 1920.0f, 1080.0f ), 64.0f ) &&
			                     near( hud::editor_bar_strip( 1440.0f, 1080.0f ), 104.0f ) &&
			                     hud::editor_bar_bottom( { 0.0f, 80.0f, 50.0f, 50.0f }, 1440.0f, 1080.0f ) &&
			                     !hud::editor_bar_bottom( { 0.0f, 80.0f, 50.0f, 50.0f }, 1920.0f, 1080.0f );

			// nothing selected: a timer and chips at the top send it to the
			// bottom; an element at the bottom covering more keeps it at the top.
			const hud::box_t defaults[]{ { 40.0f, 40.0f, 320.0f, 260.0f },
			                             { 1300.0f, 40.0f, 260.0f, 36.0f },
			                             { 600.0f, 800.0f, 200.0f, 60.0f } };
			const hud::box_t bottom_heavy[]{ { 40.0f, 40.0f, 100.0f, 30.0f }, { 400.0f, 820.0f, 800.0f, 80.0f } };
			const bool       start = hud::editor_bar_bottom( defaults, 3, 1600.0f, 900.0f ) &&
			                   !hud::editor_bar_bottom( bottom_heavy, 2, 1600.0f, 900.0f ) &&
			                   !hud::editor_bar_bottom( nullptr, 0, 1600.0f, 900.0f );

			return top && below && none && scaled && wrapped && start;
		}

		// resizing keeps the corner and the shape, follows the farther edge, snaps to targets with a guide
		// (not with Alt) and stays within the size range and the screen.
		bool test_editor_resize_rule( ) {
			const hud::box_t box{ 100.0f, 100.0f, 200.0f, 100.0f };
			const bool       hit = hud::editor_handle_hit( box, 300.0f, 200.0f, 18.0f ) &&
			                 hud::editor_handle_hit( box, 306.0f, 194.0f, 18.0f ) &&
			                 !hud::editor_handle_hit( box, 280.0f, 200.0f, 18.0f ) &&
			                 !hud::editor_handle_hit( { }, 0.0f, 0.0f, 18.0f );

			// free: the farther edge follows, the shape stays.
			const hud::snap_t free     = hud::snap_resize( box, 400.0f, 220.0f, 0.5f, 2.0f, nullptr, 0, 1600.0f, 900.0f,
			                                               0.0f, 0.0f );
			const bool        followed = near( free.m_box.m_x, 100.0f ) && near( free.m_box.m_y, 100.0f ) &&
			                      near( free.m_box.m_width, 300.0f ) && near( free.m_box.m_height, 150.0f ) &&
			                      free.m_guide_count == 0;

			// the right edge 4 px short of another box's left edge: onto it, with a guide.
			const hud::box_t  other{ 500.0f, 600.0f, 100.0f, 100.0f };
			const hud::snap_t snapped = hud::snap_resize( box, 496.0f, 150.0f, 0.5f, 2.0f, &other, 1, 1600.0f, 900.0f,
			                                              40.0f, 8.0f );
			bool              guide   = false;

			for( std::size_t index = 0; index < snapped.m_guide_count; ++index )
				guide = guide || ( snapped.m_guides[ index ].m_vertical &&
				                   near( snapped.m_guides[ index ].m_position, 500.0f ) );

			const bool onto = near( snapped.m_box.m_width, 400.0f ) && near( snapped.m_box.m_height, 200.0f ) && guide;

			// within the range and the screen.
			const bool least =
			    near( hud::snap_resize( box, 110.0f, 105.0f, 0.5f, 2.0f, nullptr, 0, 1600.0f, 900.0f, 0.0f, 0.0f )
			              .m_box.m_width,
			          100.0f );
			const bool most =
			    near( hud::snap_resize( box, 1500.0f, 105.0f, 0.5f, 2.0f, nullptr, 0, 1600.0f, 900.0f, 0.0f, 0.0f )
			              .m_box.m_width,
			          400.0f );
			const bool inside =
			    near( hud::snap_resize( box, 1500.0f, 105.0f, 0.5f, 20.0f, nullptr, 0, 1000.0f, 900.0f, 0.0f, 0.0f )
			              .m_box.m_width,
			          900.0f );

			return hit && followed && onto && least && most && inside;
		}

		// Undo: Remove, Reset, Reset layout and Copy to all layouts
		// each come undone in turn, by the button or Ctrl+Z, the element that
		// was selected selected again; nothing to undo does nothing.
		bool test_editor_undo( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&      registry = rig.m_hud.registry( );
			hud::HudEditor&        editor   = rig.m_editor;
			const std::size_t      chip     = rig.find( "hud_value_chip" );
			const auto             selected = static_cast< std::int32_t >( chip );
			const hud::placement_t practice{ { hud::anchor_t::bottom_left, 0.1f, -0.1f }, false };
			registry.set_placement( chip, layout_id_t::practice, practice );

			if( !rig.open( ) )
				return false;

			const bool empty = !editor.can_undo( ) && !editor.undo( );

			// Remove, undone: shown and selected again.
			editor.select( selected );
			rig.frame( );
			editor.remove_selected( );
			const bool removed = !registry.visible( chip ) && editor.can_undo( );
			const bool back    = editor.undo( ) && registry.visible( chip ) && editor.selected( ) == selected &&
			                  !editor.can_undo( );

			// Reset after a nudge, undone with Ctrl+Z.
			rig.frame( );
			editor.key( ui_key::right, true );
			const hud::layout_t moved = registry.layout( chip );
			editor.reset_selected( );
			const bool reset = !near( registry.layout( chip ).m_x, moved.m_x, 0.0001f );
			editor.key( ui_key::z, false, true );
			const bool unreset = near( registry.layout( chip ).m_x, moved.m_x, 0.0001f ) &&
			                     editor.selected( ) == selected;

			// Reset layout, then Copy to all layouts: undone in turn.
			editor.reset_all( );
			editor.copy_to_all( );
			const bool copied   = registry.placement( chip, layout_id_t::practice ).m_visible;
			const bool uncopied = editor.undo( ) &&
			                      hud::same_placement( registry.placement( chip, layout_id_t::practice ), practice ) &&
			                      !near( registry.layout( chip ).m_x, moved.m_x, 0.0001f );
			const bool unreset_all = editor.undo( ) && near( registry.layout( chip ).m_x, moved.m_x, 0.0001f );

			// opening again starts with nothing to undo.
			editor.cancel( );
			const bool fresh = rig.open( ) && !editor.can_undo( );
			editor.cancel( );

			if( !( empty && removed && back && reset && unreset && copied && uncopied && unreset_all && fresh ) )
				std::printf(
				    "  empty=%d removed=%d back=%d reset=%d unreset=%d copied=%d uncopied=%d unreset_all=%d fresh=%d\n",
				    empty, removed, back, reset, unreset, copied, uncopied, unreset_all, fresh );

			return empty && removed && back && reset && unreset && copied && uncopied && unreset_all && fresh;
		}

		// dragging the selected frame's corner resizes it from the top left, snapping unless Alt is held;
		// the release saves whole percents, and - and + still go to the next ten.
		bool test_editor_resize( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::size_t chip     = rig.find( "hud_value_chip" );
			editor.select( static_cast< std::int32_t >( chip ) );
			rig.frame( );
			const hud::box_t box = rig.box( chip );

			// free: half as big again.
			editor.press( box.m_x + box.m_width, box.m_y + box.m_height );
			const bool resizing = editor.resizing( ) && editor.dragging( );
			editor.move( box.m_x + box.m_width * 1.5f, box.m_y + box.m_height * 1.2f, true );
			const hud::box_t held  = rig.box( chip );
			const bool       grown = near( held.m_x, box.m_x ) && near( held.m_y, box.m_y ) &&
			                   near( held.m_width, box.m_width * 1.5f ) && near( held.m_height, box.m_height * 1.5f ) &&
			                   registry.values( chip )[ hud::option_size ] == 100;
			editor.release( box.m_x + box.m_width * 1.5f, box.m_y + box.m_height * 1.2f, true );
			rig.settle( );
			const hud::box_t drawn = rig.measured( chip );
			const bool       saved = !editor.resizing( ) && registry.values( chip )[ hud::option_size ] == 150 &&
			                   near( drawn.m_x, box.m_x, 1.0f ) && near( drawn.m_y, box.m_y, 1.0f );

			// snapped: the right edge 4 px past the screen's centre line goes onto it.
			const hud::box_t now = rig.box( chip );
			editor.press( now.m_x + now.m_width, now.m_y + now.m_height );
			editor.move( 804.0f, now.m_y + 10.0f, false );
			bool guide = false;

			for( std::size_t index = 0; index < editor.guide_count( ); ++index )
				guide = guide || ( editor.guides( )[ index ].m_vertical &&
				                   near( editor.guides( )[ index ].m_position, 800.0f ) );

			editor.release( 804.0f, now.m_y + 10.0f, false );
			const std::int32_t size    = registry.values( chip )[ hud::option_size ];
			const bool         snapped = guide && size == static_cast< std::int32_t >(
                                                      std::lround( 100.0f * ( 800.0f - box.m_x ) / box.m_width ) );

			// - and + go by tens from there.
			editor.step_option( hud::option_size, 1 );
			const bool tens = registry.values( chip )[ hud::option_size ] == ( size / 10 + 1 ) * 10;
			editor.cancel( );

			if( !( resizing && grown && saved && snapped && tens ) )
				std::printf( "  resizing=%d grown=%d saved=%d snapped=%d (size %d) tens=%d\n", resizing, grown, saved,
				             snapped, static_cast< int >( size ), tens );

			return resizing && grown && saved && snapped && tens;
		}

		// the info bar is passive (faded out by the document, letting clicks
		// through) while an element is dragged, sits at the bottom while the
		// selected element is at the top, and H hides and shows it.
		bool test_editor_bar( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			// it starts at the bottom: the timer covers the top strip.
			hud::HudEditor& editor = rig.m_editor;
			const bool      opened = !editor.bar_hidden( ) && editor.bar_bottom( ) && !editor.bar_passive( );

			// dragging the chip mid-screen: out of the way, still at the top.
			const std::size_t chip  = rig.find( "hud_value_chip" );
			const hud::box_t  start = rig.box( chip );
			editor.press( start.m_x + 120.0f, start.m_y + 50.0f );
			editor.move( 800.0f, 400.0f, true );
			const bool dragged = editor.bar_passive( ) && !editor.bar_bottom( );

			// up to the top edge: the bar goes to the bottom, and stays there
			// after the drop while the chip is selected, and after it, since
			// the elements cover more of the top.
			editor.move( 800.0f, 50.0f, true );
			const bool moved = editor.bar_bottom( );
			editor.release( 800.0f, 50.0f, true );
			const bool dropped = near( rig.box( chip ).m_y, 0.0f ) && editor.bar_bottom( ) && !editor.bar_passive( );
			editor.press( 800.0f, 450.0f );
			const bool top = editor.bar_bottom( ) && !editor.bar_passive( ) && editor.selected( ) == -1;

			// H hides it and lets clicks through; H again brings it back.
			const std::int32_t h = ui_key::a + ( 'h' - 'a' );
			editor.key( h, false );
			const bool hidden = editor.bar_hidden( ) && editor.bar_passive( ) && editor.showing( );
			editor.key( h, false );
			const bool shown = !editor.bar_hidden( ) && !editor.bar_passive( );

			// it opens shown again after being hidden.
			editor.key( h, false );
			editor.done( );
			const bool reopened = rig.open( ) && !editor.bar_hidden( ) && !editor.bar_passive( );

			return opened && dragged && moved && dropped && top && hidden && shown && reopened;
		}

		// a coop host with its own PB (9.41) and a guest whose PB setting says 10.00, both on the HUD.
		// partner is what the guest runs; with_link false is a coop link that couldn't start.
		struct partner_rig_t {
			TempFolder     m_folder{ "hud_partner" };
			Events         m_events;
			Store          m_store;
			Ui             m_ui;
			timer::Timer   m_timer;
			coop::Link     m_link;
			hud::Hud       m_hud;
			game_state_t   m_state{ };
			std::uint64_t  m_frame{ };
			coop_partner_t m_partner{ coop_partner_t::p2sr };
			std::string    m_setting;

			~partner_rig_t( ) {
				m_hud.remove( );
				m_link.remove( );
				m_timer.remove( );
				m_store.close( );
			}

			bool start( bool with_link ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				attempt_t pb{ };
				std::snprintf( pb.m_map, sizeof( pb.m_map ), "mp_coop_doors" );
				std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
				pb.m_result = attempt_result_t::finished;
				pb.m_ticks  = 565;
				const split_t own[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
				m_store.record_attempt( pb, own, 3 );
				m_store.close( );

				if( !m_store.open( m_folder.path( ) ) )
					return false;

				const split_t partner[]{ { "Entry", 110 }, { "Button", 320 }, { "Exit", 600 } };
				char          value[ coop::max_pb_setting + 1 ];

				if( !coop::format_pb_setting( "mp_coop_doors", 600, partner, 3, value, sizeof( value ) ) )
					return false;

				m_setting = value;

				coop::link_sources_t link{ };
				link.m_events  = &m_events;
				link.m_timer   = &m_timer;
				link.m_context = this;
				link.m_session = 7;
				link.m_role    = []( void* ) { return coop_role_t::host; };
				link.m_partner = []( void* context ) { return static_cast< partner_rig_t* >( context )->m_partner; };
				link.m_send    = []( void*, const char* ) { return true; };
				link.m_set_setting     = []( void*, const char*, const char* ) { return true; };
				link.m_partner_setting = []( void* context, const char* ) {
					const auto& rig = *static_cast< const partner_rig_t* >( context );
					return rig.m_partner == coop_partner_t::p2sr ? rig.m_setting.c_str( ) : "";
				};

				hud::hud_sources_t sources{ };
				sources.m_ui     = &m_ui;
				sources.m_events = &m_events;
				sources.m_timer  = &m_timer;

				sources.m_link = with_link ? &m_link : nullptr;
				if( !m_timer.install( { &m_events, &m_store, nullptr } ) || !m_link.install( link ) ||
				    !m_hud.install( sources ) )
					return false;

				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;
				m_state.m_coop_role         = coop_role_t::host;
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "mp_coop_doors" );
				m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
				m_events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
				frame( 1000 );

				return true;
			}

			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// a run to Button: Entry at 1.92, Button at 4.87, a frame after each.
			void run( ) {
				m_events.dispatch( cm_timer_start_event_t{ 1000 } );
				frame( 1001 );
				m_timer.split( "Entry", 1115 );
				frame( 1115 );
				m_timer.split( "Button", 1292 );
				frame( 1292 );
			}
		};

		// a linked partner's delta under each reached split and under the
		// pace, formatted and coloured like this player's own; splits not
		// reached yet show none.
		bool test_partner_delta( ) {
			partner_rig_t rig;

			if( !rig.start( true ) )
				return false;

			rig.run( );

			const hud::split_row_t* rows = rig.m_hud.splits( );
			const bool splits = rig.m_hud.split_count( ) == 3 && std::strcmp( rows[ 0 ].m_delta, "-0.05" ) == 0 &&
			                    rows[ 0 ].m_partner && std::strcmp( rows[ 0 ].m_partner_delta, "+0.08" ) == 0 &&
			                    rows[ 0 ].m_partner_behind && !rows[ 0 ].m_partner_ahead && rows[ 1 ].m_partner &&
			                    std::strcmp( rows[ 1 ].m_partner_delta, "-0.47" ) == 0 && rows[ 1 ].m_partner_ahead &&
			                    !rows[ 2 ].m_partner && rows[ 2 ].m_partner_delta[ 0 ] == '\0';
			const bool pace = std::strcmp( rig.m_hud.delta_text( ), "-0.15" ) == 0 &&
			                  std::strcmp( rig.m_hud.partner_delta_text( ), "-0.47" ) == 0;

			// an unchanged frame pushes only the time.
			const std::uint64_t before = rig.m_hud.pushes( );
			rig.frame( 1293 );

			const bool idle = rig.m_hud.pushes( ) == before + 1;
			if( !( splits && pace && idle ) )
				std::printf( "  splits=%d pace=%d idle=%d partner=%s/%s pace=%s\n", splits, pace, idle,
				             rows[ 0 ].m_partner_delta, rows[ 1 ].m_partner_delta, rig.m_hud.partner_delta_text( ) );

			return splits && pace && idle;
		}

		// without a linked partner (a stock partner, or no link at all) no
		// row shows one, and the HUD does exactly the work it does without
		// the coop link.
		bool test_partner_delta_hidden( ) {
			partner_rig_t stock;
			stock.m_partner = coop_partner_t::stock;
			partner_rig_t alone;

			if( !stock.start( true ) || !alone.start( false ) )
				return false;

			stock.run( );
			alone.run( );

			bool none = stock.m_hud.partner_delta_text( )[ 0 ] == '\0' &&
			            alone.m_hud.partner_delta_text( )[ 0 ] == '\0';

			for( std::size_t index = 0; index < stock.m_hud.split_count( ); ++index )
				none = none && !stock.m_hud.splits( )[ index ].m_partner;

			return none && stock.m_hud.split_count( ) == 3 && stock.m_hud.pushes( ) == alone.m_hud.pushes( );
		}

		// a challenge mode demo shows that HUD although playback doesn't report the mode: time, splits
		// against the PB and the finish, and a seek back takes the splits back.
		bool test_watched_demo( ) {
			partner_rig_t rig;

			if( !rig.start( false ) )
				return false;

			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_coop_role      = coop_role_t::none;
			rig.m_state.m_demo_playback  = true;
			const split_t splits[]{ { "Entry", 110 }, { "Button", 300 }, { "Exit", 560 } };
			const bool    armed = rig.m_timer.watch( "mp_coop_doors" ) &&
			                   rig.m_timer.set_watched_run( { 0, 560, splits, 3 } );
			rig.frame( 2000 );
			char       line[ 128 ];
			const bool layout = rig.m_hud.layout( ) == hud::layout_id_t::challenge_mode &&
			                    std::strcmp( rig.m_hud.time_text( ), "0.00" ) == 0;

			rig.frame( 2110 );
			rig.m_hud.format_splits( line, sizeof( line ) );
			const bool entry = std::strcmp( rig.m_hud.time_text( ), "1.83" ) == 0 &&
			                   std::strcmp( rig.m_hud.delta_text( ), "-0.13" ) == 0 &&
			                   std::strcmp( line, "Entry x, Button -*, Exit -" ) == 0 &&
			                   std::strcmp( rig.m_hud.splits( )[ 0 ].m_delta, "-0.13" ) == 0;

			rig.frame( 2600 );
			rig.m_hud.format_splits( line, sizeof( line ) );
			const bool finished = std::strcmp( rig.m_hud.time_text( ), "9.33" ) == 0 &&
			                      std::strcmp( rig.m_hud.delta_text( ), "-0.08" ) == 0 &&
			                      std::strcmp( rig.m_hud.comparison_text( ), "vs PB 9.41" ) == 0 &&
			                      std::strcmp( line, "Entry x, Button x, Exit x" ) == 0;

			// a seek back loads the map again; its level start keeps the run.
			rig.m_events.dispatch( level_start_event_t{ "mp_coop_doors", 2050 } );
			rig.frame( 2050 );
			rig.m_hud.format_splits( line, sizeof( line ) );

			const bool rewound = std::strcmp( rig.m_hud.time_text( ), "0.83" ) == 0 &&
			                     std::strcmp( line, "Entry -*, Button -, Exit -" ) == 0;
			if( !( armed && layout && entry && finished && rewound ) )
				std::printf(
				    "  armed=%d layout=%d entry=%d finished=%d rewound=%d time=%s delta=%s comparison=%s splits=%s\n",
				    armed, layout, entry, finished, rewound, rig.m_hud.time_text( ), rig.m_hud.delta_text( ),
				    rig.m_hud.comparison_text( ), line );

			return armed && layout && entry && finished && rewound;
		}

		// a chamber's split triggers on the HUD, with no PB: the timer,
		// the matcher holding the loaded map's set, and the HUD.
		struct route_rig_t {
			Events            m_events;
			Ui                m_ui;
			timer::Timer      m_timer;
			triggers::Matcher m_matcher;
			hud::Hud          m_hud;
			game_state_t      m_state{ };
			std::uint64_t     m_frame{ };
			std::int32_t      m_tick{ 1000 };

			~route_rig_t( ) {
				m_hud.remove( );
				m_timer.remove( );
			}

			// store: where the PB comes from; none, no comparison.
			bool start( Store* store = nullptr ) {
				hud::hud_sources_t sources{ };
				sources.m_ui                = &m_ui;
				sources.m_events            = &m_events;
				sources.m_timer             = &m_timer;
				sources.m_triggers          = &m_matcher;
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				timer::timer_sources_t timer{ &m_events, store, nullptr };
				timer.m_triggers = &m_matcher;

				return m_timer.install( timer ) && m_hud.install( sources );
			}

			// a map loads with this set (none: nullptr) and its level starts.
			bool load( const char* map, const triggers::trigger_set_t* set ) {
				const bool matched = set ? m_matcher.set( *set, false, "cm" ) : ( m_matcher.clear( ), true );
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
				m_events.dispatch( level_end_event_t{ map, m_tick } );
				m_events.dispatch( map_loaded_event_t{ map } );
				m_events.dispatch( level_start_event_t{ map, m_tick } );
				frame( );

				return matched;
			}

			void frame( ) {
				m_state.m_tick = ++m_tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// the panel as "Entry x, Button -*, Exit -" (Hud::format_splits).
			std::string rows( ) const {
				char line[ 256 ];
				m_hud.format_splits( line, sizeof( line ) );

				return line;
			}
		};

		triggers::trigger_set_t route_set( std::initializer_list< const char* > names ) {
			triggers::trigger_set_t set;
			set.m_name           = "Route";
			set.m_maps           = { "sp_route" };
			set.m_default_action = triggers::action_t::split;
			triggers::rule_t begin;
			begin.m_name   = "Begin";
			begin.m_kind   = triggers::rule_kind_t::load;
			begin.m_action = triggers::action_t::start;
			set.m_rules.push_back( begin );

			for( const char* name : names ) {
				triggers::rule_t rule;
				rule.m_name = name;
				rule.m_kind = triggers::rule_kind_t::zone;
				rule.m_zone = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f };
				set.m_rules.push_back( rule );
			}

			return set;
		}

		// the splits panel lists the map's split triggers from the level's start; hits mark them, a restart
		// clears the marks, and another map shows only its own.
		bool test_route_splits( ) {
			route_rig_t rig;

			if( !rig.start( ) )
				return false;

			const triggers::trigger_set_t chamber = route_set( { "Entry", "Button", "Exit" } );
			const bool loaded = rig.load( "sp_route", &chamber ) && rig.rows( ) == "Entry -, Button -, Exit -";

			rig.m_events.dispatch( cm_timer_start_event_t{ rig.m_tick } );
			rig.frame( );
			const bool started = rig.rows( ) == "Entry -*, Button -, Exit -";
			rig.m_timer.split( "Entry", rig.m_tick + 100 );
			rig.frame( );
			const bool hit = rig.rows( ) == "Entry x, Button -*, Exit -";

			// a restart: the timer keeps the attempt's splits, the panel doesn't mark them.
			rig.m_events.dispatch( cm_timer_stop_event_t{ rig.m_tick, 200, false } );
			const bool restarted = rig.load( "sp_route", &chamber ) && rig.m_timer.split_count( ) == 1 &&
			                       rig.rows( ) == "Entry -, Button -, Exit -";

			const triggers::trigger_set_t next  = route_set( { "Gate" } );
			const bool                    moved = rig.load( "sp_next", &next ) && rig.rows( ) == "Gate -";

			const bool bare = rig.load( "sp_bare", nullptr ) && rig.m_hud.split_count( ) == 0;
			if( !( loaded && started && hit && restarted && moved && bare ) )
				std::printf( "  loaded=%d started=%d hit=%d restarted=%d moved=%d bare=%d rows=%s\n", loaded, started,
				             hit, restarted, moved, bare, rig.rows( ).c_str( ) );

			return loaded && started && hit && restarted && moved && bare;
		}

		// a coop chamber's pair of splits is one row, reached once both
		// players are there.
		bool test_coop_checkpoints( ) {
			route_rig_t rig;

			if( !rig.start( ) )
				return false;

			const triggers::trigger_set_t chamber = route_set( { "Ground Blue", "Ground Orange", "Portal" } );
			const bool loaded = rig.load( "mp_route", &chamber ) && rig.rows( ) == "Ground -, Portal -";
			rig.m_events.dispatch( cm_timer_start_event_t{ rig.m_tick } );
			rig.m_timer.split( "Ground Orange", rig.m_tick + 100 );
			rig.frame( );

			// a pill per player: Blue's muted; without a PB no delta,
			// so a dash, never the player's time.
			const auto pill = []( const pill_view_t& view, bool reached, const char* text ) {
				return view.m_shown && view.m_reached == reached && std::strcmp( view.m_text, text ) == 0;
			};

			const hud::split_row_t& ground = rig.m_hud.splits( )[ 0 ];
			const bool first = rig.rows( ) == "Ground -*, Portal -" && pill( ground.m_blue, false, "\xE2\x80\x94" ) &&
			                   pill( ground.m_orange, true, "\xE2\x80\x94" );
			rig.m_timer.split( "Ground Blue", rig.m_tick + 119 );
			rig.frame( );

			const bool both = rig.rows( ) == "Ground x, Portal -*" && pill( ground.m_blue, true, "\xE2\x80\x94" ) &&
			                  pill( ground.m_orange, true, "\xE2\x80\x94" ) &&
			                  !rig.m_hud.splits( )[ 1 ].m_blue.m_shown && !rig.m_hud.splits( )[ 1 ].m_orange.m_shown;
			if( !( loaded && first && both ) )
				std::printf( "  loaded=%d first=%d both=%d rows=%s blue=%s orange=%s\n", loaded, first, both,
				             rig.rows( ).c_str( ), ground.m_blue.m_text, ground.m_orange.m_text );

			return loaded && first && both;
		}

		// which split rows show: one the comparison has no time for
		// shows only once the attempt reaches it; a comparison without split
		// times hides none.
		bool test_split_row_shown( ) {
			return hud::split_row_shown( false, true, true ) && hud::split_row_shown( true, false, true ) &&
			       !hud::split_row_shown( false, false, true ) && hud::split_row_shown( false, false, false );
		}

		// the pill for a player at those ticks against that comparison, at 60 ticks a second.
		pill_view_t pill_for( std::int32_t ticks, std::int32_t compare, bool gold ) {
			timer::player_pill_t pill{ "Ground Blue", ticks, compare, gold };
			pill_view_t          out{ };
			pill_view( pill, out, 1.0f / 60.0f );

			return out;
		}

		bool pill_is( const pill_view_t& pill, bool reached, bool compared, bool gold, const char* text ) {
			return pill.m_shown && pill.m_reached == reached && pill.m_compared == compared && pill.m_gold == gold &&
			       std::strcmp( pill.m_text, text ) == 0;
		}

		// a pill holds only its player's delta: a dash before they
		// get there or without their split in the comparison, never their
		// time or the comparison's, and gold only with a delta.
		bool test_pill_delta( ) {
			const char*          dash = "\xE2\x80\x94";
			timer::player_pill_t none{ };
			none.m_ticks   = no_time;
			none.m_compare = no_time;
			pill_view_t absent{ };
			pill_view( none, absent );

			return pill_is( pill_for( no_time, 120, false ), false, true, false, dash ) &&
			       pill_is( pill_for( 130, no_time, true ), true, false, false, dash ) &&
			       pill_is( pill_for( 110, 120, true ), true, true, true, "-0.17" ) &&
			       pill_is( pill_for( 130, 120, false ), true, true, false, "+0.16" ) && !absent.m_shown;
		}

		// a coop run past where its PB reached: those rows hide until a player gets there; a row ahead shows
		// the PB's time as the target, a reached one the team's delta and each player's own.
		bool test_coop_rows_compared( ) {
			TempFolder folder{ "hud_coop_rows" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			attempt_t pb{ };
			std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_route" );
			std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
			pb.m_result     = attempt_result_t::finished;
			pb.m_ticks      = 600;
			pb.m_started_at = 1;
			const split_t splits[]{
			    { "Ground Blue", 100 }, { "Ground Orange", 120 }, { "Exit Blue", 500 }, { "Exit Orange", 520 } };
			store.record_attempt( pb, splits, 4 );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			bool passed = false;
			{
				route_rig_t rig;

				if( !rig.start( &store ) )
					return false;

				const triggers::trigger_set_t chamber =
				    route_set( { "Ground Blue", "Ground Orange", "Button Stick Blue", "Button Stick Orange",
				                 "Exit Blue", "Exit Orange", "End Trigger Blue", "End Trigger Orange" } );
				const bool              loaded = rig.load( "sp_route", &chamber );
				const std::string       before = rig.rows( );
				const hud::split_row_t& first  = rig.m_hud.splits( )[ 0 ];
				const bool              ahead  = loaded && before == "Ground -, Exit -" && first.m_target &&
				                   std::strcmp( first.m_time, "2.00" ) == 0 && first.m_delta[ 0 ] == '\0' &&
				                   rig.m_hud.splits( )[ 1 ].m_target &&
				                   std::strcmp( rig.m_hud.splits( )[ 1 ].m_time, "8.66" ) == 0;

				const std::int32_t start = rig.m_tick;
				rig.m_events.dispatch( cm_timer_start_event_t{ start } );
				rig.m_timer.split( "Ground Blue", start + 95 );
				rig.m_timer.split( "Ground Orange", start + 130 );
				rig.m_timer.split( "Button Stick Blue", start + 200 );
				rig.frame( );
				const hud::split_row_t& stick = rig.m_hud.splits( )[ 1 ];
				const bool reached            = rig.rows( ) == "Ground x, Button Stick -*, Exit -" && !first.m_target &&
				                     std::strcmp( first.m_time, "2.16" ) == 0 &&
				                     std::strcmp( first.m_delta, "+0.16" ) == 0 && first.m_behind &&
				                     std::strcmp( first.m_blue.m_text, "-0.08" ) == 0 &&
				                     std::strcmp( first.m_orange.m_text, "+0.16" ) == 0 && !stick.m_target &&
				                     std::strcmp( stick.m_time, "\xE2\x80\x94" ) == 0 && stick.m_delta[ 0 ] == '\0' &&
				                     stick.m_blue.m_reached && !stick.m_orange.m_reached &&
				                     rig.m_hud.splits( )[ 2 ].m_target;

				passed = ahead && reached;
				if( !passed )
					std::printf( "  ahead=%d reached=%d before=%s rows=%s first=%s/%s/%s/%s\n", ahead, reached,
					             before.c_str( ), rig.rows( ).c_str( ), first.m_time, first.m_delta,
					             first.m_blue.m_text, first.m_orange.m_text );
			}

			store.close( );
			return passed;
		}

		// a finished 9.41 with its two splits, stored and read back.
		bool record_guest_pb( Store& store, const TempFolder& folder ) {
			attempt_t pb{ };
			std::snprintf( pb.m_map, sizeof( pb.m_map ), "mp_coop_doors" );
			std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
			pb.m_result = attempt_result_t::finished;
			pb.m_ticks  = 565;
			const split_t own[]{ { "Entry", 118 }, { "Exit", 565 } };
			store.record_attempt( pb, own, 2 );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			return true;
		}

		// a start on load and a split zone, Entry.
		triggers::trigger_set_t guest_trigger_set( ) {
			triggers::trigger_set_t set;
			set.m_name           = "Doors";
			set.m_maps           = { "mp_coop_doors" };
			set.m_default_action = triggers::action_t::split;
			triggers::rule_t begin;
			begin.m_name   = "Begin";
			begin.m_kind   = triggers::rule_kind_t::load;
			begin.m_action = triggers::action_t::start;
			set.m_rules.push_back( begin );
			triggers::rule_t entry;
			entry.m_name = "Entry";
			entry.m_kind = triggers::rule_kind_t::zone;
			entry.m_zone = { { 100.0f, 0.0f, 0.0f }, { 20.0f, 20.0f, 20.0f }, 0.0f };
			set.m_rules.push_back( entry );

			return set;
		}

		// one frame at that tick, the player as EngineBridge::client_players hands it over.
		void guest_frame( Events& events, ClientButtons& buttons, game_state_t& state, std::int32_t tick ) {
			state.m_tick                  = tick;
			state.m_player.m_known        = true;
			state.m_player.m_buttons      = buttons.held( 0 );
			state.m_player.m_buttons_seen = buttons.take_seen( 0 );

			// every frame has its own number, taken from the tick.
			events.dispatch( frame_event_t{ static_cast< std::uint64_t >( tick ), 1.0f / 60.0f, &state } );
		}

		// ScoreboardTempUpdate's finish: the guest's timer stops on it and no key stays lit.
		bool guest_finishes( Events& events, ClientButtons& buttons, game_state_t& state, const hud::Hud& hud,
		                     const timer::Timer& timer ) {
			std::size_t forward{ };
			bool        down{ };
			parse_button_command( "+forward", forward, down );

			buttons.command( 0, forward, false, "87" );
			events.dispatch( cm_timer_stop_event_t{ 1540, 540, true } );

			// past the inputs element's shortest press (100 ms).
			for( std::int32_t tick = 1541; tick < 1551; ++tick )
				guest_frame( events, buttons, state, tick );

			return timer.state( ) == timer::timer_state_t::finished && std::strcmp( hud.time_text( ), "9.00" ) == 0 &&
			       std::strcmp( hud.delta_text( ), "-0.41" ) == 0 && !hud.key( 0 );
		}

		// a coop guest has no server players: the HUD runs on the client's entity, its button commands and
		// its own timer events, and still shows splits, the PB comparison, speed and inputs.
		bool test_guest_hud( ) {
			TempFolder        folder{ "hud_guest" };
			Events            events;
			Store             store;
			Ui                ui;
			timer::Timer      timer;
			triggers::Matcher matcher;
			hud::Hud          hud;
			ClientButtons     buttons;

			if( !store.open( folder.path( ) ) )
				return false;

			if( !record_guest_pb( store, folder ) )
				return false;

			const triggers::trigger_set_t set = guest_trigger_set( );

			hud::hud_sources_t sources{ };
			sources.m_ui       = &ui;
			sources.m_events   = &events;
			sources.m_timer    = &timer;
			sources.m_store    = &store;
			sources.m_triggers = &matcher;

			if( !timer.install( { &events, &store, nullptr } ) ||
			    !matcher.install( events, triggers::timer_listener( timer ) ) || !matcher.set( set, true, "cm" ) ||
			    !hud.install( sources ) )
				return false;

			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			state.m_challenge_mode    = true;
			state.m_coop_role         = coop_role_t::guest;
			state.m_server_visible    = false;
			std::snprintf( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			std::size_t jump{ }, forward{ };
			bool        down{ };
			parse_button_command( "+jump", jump, down );
			parse_button_command( "+forward", forward, down );
			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
			guest_frame( events, buttons, state, 1000 );
			const bool shown = hud.visible( ) && std::strcmp( hud.comparison_text( ), "vs PB 9.41" ) == 0;

			// running at 300 forward and 400 sideways, W held, a scroll-wheel
			// jump between two frames: the guest's own button commands.
			state.m_player.m_velocity = { 300.0f, 400.0f, 0.0f };
			buttons.command( 0, forward, true, "87" );
			buttons.command( 0, jump, true, "112" );
			buttons.command( 0, jump, false, "112" );
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			guest_frame( events, buttons, state, 1001 );
			const bool moving = hud.speed( ) == 500 && hud.key( 0 ) && hud.key( hud::Hud::key_jump ) &&
			                    timer.state( ) == timer::timer_state_t::running;

			// the networked position reaches the Entry zone at 1.92.
			guest_frame( events, buttons, state, 1114 );
			const bool before         = std::strcmp( hud.time_text( ), "1.90" ) == 0 && timer.split_count( ) == 0;
			state.m_player.m_position = { 100.0f, 0.0f, 5.0f };
			guest_frame( events, buttons, state, 1115 );
			const bool split = timer.split_count( ) == 1 && hud.split_count( ) >= 1 &&
			                   std::strcmp( hud.splits( )[ 0 ].m_name, "Entry" ) == 0 &&
			                   std::strcmp( hud.splits( )[ 0 ].m_delta, "-0.05" ) == 0 && hud.splits( )[ 0 ].m_ahead &&
			                   std::strcmp( hud.delta_text( ), "-0.05" ) == 0;

			const bool finished = guest_finishes( events, buttons, state, hud, timer );

			if( !( shown && moving && before && split && finished ) )
				std::printf(
				    "  shown=%d moving=%d before=%d split=%d finished=%d time=%s delta=%s comparison=%s speed=%d\n",
				    shown, moving, before, split, finished, hud.time_text( ), hud.delta_text( ), hud.comparison_text( ),
				    hud.speed( ) );

			hud.remove( );
			timer.remove( );
			store.close( );

			return shown && moving && before && split && finished;
		}

		// a small table like an element declares one, and its choices.
		constexpr setting_choice_t sample_choices[]{ { "short", "Short" }, { "long", "Long" } };
		constexpr hud::option_t    sample_options[]{
            { "rows", "Rows", hud::option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr },
            { "count", "Count", hud::option_type_t::number, 4, 0, 8, 2, nullptr, 0, nullptr, nullptr },
            { "style", "Style", hud::option_type_t::choice, 0, 0, 0, 0, sample_choices, 2, nullptr, nullptr },
            { "speed", "Speed", hud::option_type_t::number, 500, 100, 1000, 100, nullptr, 0, "u/s", nullptr },
        };

		// which tables are refused, and the headings over a table's groups.
		bool option_checks_ok( ) {
			using hud::option_t;
			using hud::option_type_t;

			const hud::option_table_t table{ sample_options, 4 };
			const option_t            same_id[]{ sample_options[ 0 ], sample_options[ 0 ] };
			const option_t            common_id[]{
                { "size", "Size", option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr } };
			const option_t bad_default[]{
			    { "count", "Count", option_type_t::number, 3, 0, 8, 2, nullptr, 0, nullptr, nullptr } };
			const option_t no_choices[]{
			    { "style", "Style", option_type_t::choice, 0, 0, 0, 0, nullptr, 0, nullptr, nullptr } };
			const option_t bad_id[]{
			    { "Rows", "Rows", option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr } };
			const bool checks = hud::valid_options( sample_options, 4 ) && hud::valid_options( nullptr, 0 ) &&
			                    !hud::valid_options( same_id, 2 ) && !hud::valid_options( common_id, 1 ) &&
			                    !hud::valid_options( bad_default, 1 ) && !hud::valid_options( no_choices, 1 ) &&
			                    !hud::valid_options( bad_id, 1 ) &&
			                    !hud::valid_options( sample_options, hud::max_element_options + 1 );

			// a group's heading over the option that starts it: 1 to 15 characters.
			option_t grouped[]{ sample_options[ 0 ], sample_options[ 1 ] };
			grouped[ 1 ].m_group = "Numbers";
			const hud::option_table_t grouped_table{ grouped, 2 };
			const bool                headings = hud::valid_options( grouped, 2 ) &&
			                      std::strcmp( hud::option_heading( grouped_table, 0 ), "Look" ) == 0 &&
			                      std::strcmp( hud::option_heading( grouped_table, 1 ), "" ) == 0 &&
			                      std::strcmp( hud::option_heading( grouped_table, 3 ), "Content" ) == 0 &&
			                      std::strcmp( hud::option_heading( grouped_table, 4 ), "Numbers" ) == 0 &&
			                      std::strcmp( hud::option_heading( grouped_table, 5 ), "" ) == 0;
			grouped[ 1 ].m_group     = "A heading too long";
			const bool long_heading  = !hud::valid_options( grouped, 2 );
			grouped[ 1 ].m_group     = "";
			const bool empty_heading = !hud::valid_options( grouped, 2 );

			if( !( checks && headings && long_heading && empty_heading ) )
				std::printf( "  checks=%d headings=%d long_heading=%d empty_heading=%d\n", checks, headings,
				             long_heading, empty_heading );

			return checks && headings && long_heading && empty_heading;
		}

		// how the editor shows each kind of value.
		bool option_values_shown( ) {
			const hud::option_table_t table{ sample_options, 4 };
			const hud::option_t&      style = sample_options[ 2 ];

			char percent[ 24 ], speed[ 24 ], choice[ 24 ], toggle[ 24 ];
			hud::format_value( *table.at( hud::option_size ), 120, percent, sizeof( percent ) );
			hud::format_value( sample_options[ 3 ], 500, speed, sizeof( speed ) );
			hud::format_value( style, 1, choice, sizeof( choice ) );
			hud::format_value( sample_options[ 0 ], 0, toggle, sizeof( toggle ) );
			const bool shown = std::strcmp( percent, "120%" ) == 0 && std::strcmp( speed, "500 u/s" ) == 0 &&
			                   std::strcmp( choice, "Long" ) == 0 && std::strcmp( toggle, "Off" ) == 0;

			if( !shown )
				std::printf( "  shown %s %s %s %s\n", percent, speed, choice, toggle );

			return shown;
		}

		// the table: its checks, defaults (the common options first), steps
		// within their ranges and how the editor shows each value.
		bool test_option_table( ) {
			using hud::option_t;
			using hud::option_type_t;
			const hud::option_table_t table{ sample_options, 4 };

			const hud::option_values_t values   = hud::default_values( table );
			const bool                 defaults = table.count( ) == 7 && values[ hud::option_size ] == 100 &&
			                      values[ hud::option_opacity ] == 100 && values[ hud::option_background ] == 1 &&
			                      values[ 3 ] == 1 && values[ 4 ] == 4 && values[ 5 ] == 0 && values[ 6 ] == 500 &&
			                      table.find( "count" ) == 4 && table.find( "size" ) == hud::option_size &&
			                      table.find( "none" ) == table.count( ) && !table.at( 7 );

			const option_t& count = sample_options[ 1 ];
			const option_t& style = sample_options[ 2 ];
			std::int32_t    typed{ };
			const bool      number = hud::parse_number( count, "5.9 lines", typed ) && typed == 6 &&
			                    hud::parse_number( count, "99", typed ) && typed == 8 &&
			                    !hud::parse_number( count, "", typed ) && typed == 8 &&
			                    hud::step_value( count, 2, 10 ) == 8 && hud::step_value( count, 2, 0.1 ) == 4;
			const bool steps = number && hud::step_value( count, 4, 1 ) == 6 && hud::step_value( count, 8, 1 ) == 8 &&
			                   hud::step_value( count, 0, -1 ) == 0 && hud::step_value( style, 0, 1 ) == 1 &&
			                   hud::step_value( style, 1, 1 ) == 1 &&
			                   hud::step_value( sample_options[ 0 ], 1, 1 ) == 0 && hud::valid_value( count, 6 ) &&
			                   !hud::valid_value( count, 5 ) && !hud::valid_value( count, 10 ) &&
			                   !hud::valid_value( style, 2 );

			// the size goes by tens, Alt a whole percent; a wide range
			// (the speed meter's, 100 to 2000 by 50) steps by its value's size.
			const option_t& size = *table.at( hud::option_size );
			const option_t  meter{ "meter", "Meter", option_type_t::number, 500, 100, 2000, 50, nullptr, 0,
                                  "u/s",   nullptr };
			const bool sized = hud::step_value( size, 105, 1 ) == 110 && hud::step_value( size, 105, 0.1 ) == 106 &&
			                   hud::step_value( size, 100, -1 ) == 90 && hud::step_value( meter, 100, 1 ) == 200 &&
			                   hud::step_value( meter, 100, -1 ) == 100 && hud::step_value( meter, 150, -1 ) == 100;

			const bool common = hud::scale_of( values ) == 1.0f && hud::opacity_of( values ) == 1.0f &&
			                    hud::panel_of( values );

			const bool checks = option_checks_ok( );
			const bool shown  = option_values_shown( );
			if( !( checks && defaults && steps && sized && shown && common ) )
				std::printf( "  checks=%d defaults=%d steps=%d sized=%d shown=%d common=%d\n", checks, defaults, steps,
				             sized, shown, common );

			return checks && defaults && steps && sized && shown && common;
		}

		// a layout's setting is the placement and the options off their defaults. four words read as all
		// defaults; an unknown option or a value it doesn't take is skipped.
		bool test_option_setting( ) {
			const hud::option_table_t table{ sample_options, 4 };
			hud::option_values_t      values = hud::default_values( table );
			values[ hud::option_size ]       = 120;
			values[ table.find( "style" ) ]  = 1;
			values[ table.find( "rows" ) ]   = 0;
			const hud::placement_t placement{ { hud::anchor_t::top_right, -0.025f, 0.044f }, true };
			const std::string      text  = hud::format_setting( placement, table, values );
			const bool             saved = text == "1 top_right -0.025 0.044 size=120 rows=0 style=long" &&
			                   hud::format_setting( placement, table, hud::default_values( table ) ) ==
			                       "1 top_right -0.025 0.044";

			hud::placement_t     read_place{ };
			hud::option_values_t read = hud::default_values( table );
			const bool back = hud::parse_setting( text.c_str( ), table, read_place, read ) && read == values &&
			                  hud::same_placement( read_place, placement );

			hud::option_values_t old  = values;
			const bool           four = hud::parse_setting( "0 center 0.1 -0.2", table, read_place, old ) &&
			                  old == hud::default_values( table ) && !read_place.m_visible;

			hud::option_values_t skipped = hud::default_values( table );
			const bool           loose =
			    hud::parse_setting( "1 top_left 0 0 size=250 count=3 nothing=1 style=wide opacity=50 rows=x speed=900",
			                        table, read_place, skipped ) &&
			    skipped[ hud::option_size ] == 100 && skipped[ table.find( "count" ) ] == 4 &&
			    skipped[ table.find( "style" ) ] == 0 && skipped[ hud::option_opacity ] == 50 &&
			    skipped[ table.find( "rows" ) ] == 1 && skipped[ table.find( "speed" ) ] == 900;

			hud::option_values_t untouched = values;
			const bool refused = !hud::parse_setting( "1 nowhere 0 0 size=50", table, read_place, untouched ) &&
			                     untouched == values;

			if( !( saved && back && four && loose && refused ) )
				std::printf( "saved=%d (%s) back=%d four=%d loose=%d refused=%d\n", saved, text.c_str( ), back, four,
				             loose, refused );

			return saved && back && four && loose && refused;
		}

		// what the HUD works out from its options: the decimal places cut a
		// formatted time or delta, the splits shown keep the next one and the
		// one after it in view, and the meter fills at the option's speed.
		bool test_option_values( ) {
			char time[ 16 ] = "1:02.37", delta[ 16 ] = "-0.04", plain[ 16 ] = "12", none[ 16 ] = "9.4";
			hud::trim_decimals( time, 1 );
			hud::trim_decimals( delta, 1 );
			hud::trim_decimals( plain, 1 );
			hud::trim_decimals( none, 2 );
			const bool trimmed = std::strcmp( time, "1:02.3" ) == 0 && std::strcmp( delta, "-0.0" ) == 0 &&
			                     std::strcmp( plain, "12" ) == 0 && std::strcmp( none, "9.4" ) == 0;

			const bool window = hud::split_window( 3, 1, 5 ) == 0 && hud::split_window( 10, 0, 3 ) == 0 &&
			                    hud::split_window( 10, 5, 3 ) == 4 && hud::split_window( 10, 9, 3 ) == 7 &&
			                    hud::split_window( 10, 10, 3 ) == 7 && hud::split_window( 10, 10, 0 ) == 10;

			const bool fill = hud::meter_fill( 250.0, 500.0f ) == 50 && hud::meter_fill( 250.0, 1000.0f ) == 25 &&
			                  hud::meter_fill( 900.0, 500.0f ) == 100;

			return trimmed && window && fill;
		}

		// another version and broken JSON are refused; wrong fields leave the defaults.
		bool layouts_file_refusals( ) {
			hud::stored_layouts_t layouts;
			const bool            refused = !hud::read_layouts( "{ \"version\": 2, \"layouts\": { } }", layouts ) &&
			                     !hud::read_layouts( "{ \"version\": 1, ", layouts ) &&
			                     hud::read_layouts( "{ \"version\": 1, \"layouts\": { \"nowhere\": { \"name\": \"x\" "
			                                        "}, \"cm\": { \"elements\": { \"a\": 1, \"b\": { } } } } }",
			                                        layouts ) &&
			                     layouts[ 0 ].m_ids.size( ) == 1 && layouts[ 0 ].m_ids[ 0 ] == "b";

			// fields of the wrong type or out of range leave the defaults.
			hud::placement_t      place{ { hud::anchor_t::top_left, 0.1f, 0.1f }, true };
			hud::option_values_t  values = hud::default_values( { sample_options, 4 } );
			hud::stored_layouts_t odd;
			hud::read_layouts( "{ \"version\": 1, \"layouts\": { \"cm\": { \"elements\": { \"a\": { \"shown\": 0, "
			                   "\"anchor\": \"nowhere\", \"x\": 3, \"y\": \"0.5\", "
			                   "\"options\": { \"count\": 7, \"size\": true } } } } } }",
			                   odd );
			hud::read_fields( odd[ 0 ].m_fields[ 0 ], { sample_options, 4 }, place, values );
			const bool loose = place.m_visible && place.m_layout.m_anchor == hud::anchor_t::top_left &&
			                   near( place.m_layout.m_x, 0.1f ) &&
			                   values == hud::default_values( { sample_options, 4 } );

			if( !( refused && loose ) )
				std::printf( "  refused=%d loose=%d\n", refused, loose );

			return refused && loose;
		}

		// hud_layouts.json holds only what differs from the defaults and reads back the same, keeping a mod's
		// element that isn't loaded; another version or a broken file doesn't read.
		bool test_layouts_file( ) {
			using hud::layout_id_t;
			TempFolder         folder{ "hud_layouts_file" };
			Ui                 ui;
			bool               written{ }, back{ }, kept{ };
			hud::hud_element_t element{ "chip", "x.rml", "Chip", 0.1f, 0.1f, true };
			element.m_options      = sample_options;
			element.m_option_count = 4;
			{
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				registry.add( element );
				registry.add( { "timer", "screens/hud/timer.rml", "Timer", 0.025f, 0.044f, true } );
				registry.add( { "mod_chip", "/mods/m/chip.rml", "Mod chip", 0.2f, 0.2f, true } );
				registry.select( layout_id_t::fullgame, 0.0, false );
				registry.set_placement( 0, layout_id_t::fullgame,
				                        { { hud::anchor_t::bottom_right, -0.025f, 0.1f }, true } );
				registry.set_value( 0, registry.options( 0 ).find( "count" ), 8 );
				registry.set_value( 0, hud::option_opacity, 60 );
				registry.set_visible( 2, false );
				registry.set_name( layout_id_t::fullgame, "Mine" );

				std::string text;

				written = registry.save_file( ) && read_file( folder.file( hud::layouts_file_name ), text ) &&
				          text == "{\n  \"version\": 1,\n  \"layouts\": {\n    \"fullgame\": {\n      \"name\": "
				                  "\"Mine\",\n      \"elements\": {\n        \"chip\": {\n"
				                  "          \"anchor\": \"bottom_right\",\n          \"x\": -0.025,\n          "
				                  "\"options\": {\n            \"opacity\": 60,\n            \"count\": 8\n"
				                  "          }\n        },\n        \"mod_chip\": {\n          \"shown\": false\n      "
				                  "  }\n      }\n    }\n  }\n}\n";
				if( !written )
					std::printf( "  written:\n%s\n", text.c_str( ) );
			}

			{
				// read back; the mod's element is not loaded this time.
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				registry.add( element );
				back = stored_text( registry, "fullgame", "chip" ) == "1 bottom_right -0.025 0.1 opacity=60 count=8" &&
				       stored_text( registry, "cm", "chip" ) == "1 top_left 0.1 0.1" &&
				       registry.name( layout_id_t::fullgame ) == "Mine" &&
				       registry.name( layout_id_t::practice ).empty( );
				registry.set_name( layout_id_t::practice, "Practice one" );
				std::string text;
				kept = registry.save_file( ) && read_file( folder.file( hud::layouts_file_name ), text ) &&
				       text.find( "\"mod_chip\": {\n          \"shown\": false" ) != std::string::npos &&
				       text.find( "\"Practice one\"" ) != std::string::npos;
			}

			const bool strict = layouts_file_refusals( );

			if( !( written && back && kept && strict ) )
				std::printf( "  written=%d back=%d kept=%d strict=%d\n", written, back, kept, strict );

			return written && back && kept && strict;
		}

		// one start on the old config: the layouts read as they were, from the file.
		bool layouts_moved( const TempFolder& folder, bool first, std::string& first_text ) {
			using hud::layout_id_t;
			Config             config;
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui        = &ui;
			sources.m_config    = &config;
			sources.m_events    = &events;
			sources.m_user_data = folder.path( );

			if( !config.load( folder.path( ) ) || !hud.install( sources ) )
				return false;

			const hud::HudRegistry& registry = hud.registry( );
			bool                    ok       = stored_text( registry, "cm", "timer" ) ==
			              "1 bottom 0 -0.10416669 splits=0 sum_of_best=0 gold_flash=0" &&
			          stored_text( registry, "fullgame", "timer" ) == "0 top_left 0.025 0.044" &&
			          stored_text( registry, "cm", "status" ) == "1 top_right -0.025 0.044" &&
			          stored_text( registry, "practice", "speed" ) == "1 bottom 0 -0.044" &&
			          stored_text( registry, "cm", "inputs" ).find( "hold=250" ) != std::string::npos &&
			          registry.name( layout_id_t::challenge_mode ) == "Bottom timer";

			if( first ) {
				ok = ok && std::strcmp( config.text( config.find( "hud.cm.timer" ) ), "" ) == 0 &&
				     std::strcmp( config.text( config.find( "hud_name.cm" ) ), "" ) == 0 &&
				     config.integer( config.find( "hud_inputs_hold" ) ) == hud::default_input_hold_ms &&
				     config.info( config.find( "hud.cm.timer" ) )->m_store == setting_store_t::state;
				ok = ok && config.save( );
			}
			else
				ok = ok && config.find( "hud.cm.timer" ) == invalid_setting &&
				     config.find( "hud_name.cm" ) == invalid_setting &&
				     config.find( "hud_inputs_hold" ) == invalid_setting &&
				     config.find( "hud_timer_x" ) == invalid_setting;
			hud.remove( );

			// the file, and the second start leaves it as it was.
			std::string text;
			ok = ok && read_file( folder.file( hud::layouts_file_name ), text ) &&
			     text.find( "\"name\": \"Bottom timer\"" ) != std::string::npos &&
			     text.find( "\"status\"" ) == std::string::npos && ( first || text == first_text );
			first_text = text;

			return ok;
		}

		// the per-mode config values from before hud_layouts.json move into the file at the first start and
		// leave the config; a second start changes nothing.
		bool test_layouts_migration( ) {
			using hud::layout_id_t;
			TempFolder folder{ "hud_layouts_migration" };
			write_file(
			    folder.file( config_file_name ),
			    "version = 2\nhud.cm.timer = \"1 bottom 0 -0.10416669 splits=0 sum_of_best=0 "
			    "gold_flash=0\"\nhud.cm.status = \"1 top_right -0.025 0.044\"\n"
			    "hud.practice.speed = \"1 bottom 0 -0.044\"\nhud_name.cm = \"Bottom timer\"\nhud_inputs_hold = 250\n" );
			std::string first_text;

			return layouts_moved( folder, true, first_text ) && layouts_moved( folder, false, first_text );
		}

		// each layout keeps its own options, read back by a
		// later install; Reset puts the defaults back; a mod's element (no
		// m_apply) takes the common options, and no others.
		bool test_option_layouts( ) {
			using hud::layout_id_t;
			TempFolder folder{ "hud_options" };
			Ui         ui;
			bool       saved{ }, back{ }, reset{ }, refused{ };
			{
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				hud::hud_element_t element{ "chip", "x.rml", "Chip", 0.1f, 0.1f, true };
				element.m_options      = sample_options;
				element.m_option_count = 4;
				element.m_apply        = []( void*, const char*, const hud::option_values_t& ) {};
				const bool added       = registry.add( element ) &&
				                   registry.add( { "mod_chip", "/mods/m/chip.rml", "Mod chip", 0.2f, 0.2f, true } );
				const std::size_t count = registry.options( 0 ).find( "count" );
				registry.select( layout_id_t::practice, 0.0, false );
				saved = added && registry.set_value( 0, count, 8 ) &&
				        registry.set_value( 0, hud::option_opacity, 60 ) && !registry.set_value( 0, count, 7 ) &&
				        stored_text( registry, "practice", "chip" ) == "1 top_left 0.1 0.1 opacity=60 count=8" &&
				        registry.values( 0, layout_id_t::challenge_mode ) ==
				            hud::default_values( registry.options( 0 ) ) &&
				        stored_text( registry, "cm", "chip" ) == "1 top_left 0.1 0.1";
				refused = registry.set_value( 1, hud::option_size, 120 ) &&
				          registry.applied( 1 )[ hud::option_size ] == 120 &&
				          !registry.set_value( 1, hud::common_option_count, 1 ) &&
				          registry.options( 1 ).count( ) == hud::common_option_count;
			}

			{
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				hud::hud_element_t element{ "chip", "x.rml", "Chip", 0.1f, 0.1f, true };
				element.m_options      = sample_options;
				element.m_option_count = 4;
				element.m_apply        = []( void*, const char*, const hud::option_values_t& ) {};
				registry.add( element );
				const hud::option_values_t practice = registry.values( 0, layout_id_t::practice );
				back = practice[ registry.options( 0 ).find( "count" ) ] == 8 && practice[ hud::option_opacity ] == 60;

				registry.select( layout_id_t::practice, 0.0, false );
				registry.reset( 0 );
				reset = registry.values( 0 ) == hud::default_values( registry.options( 0 ) );
			}

			if( !( saved && back && reset && refused ) )
				std::printf( "saved=%d back=%d reset=%d refused=%d\n", saved, back, reset, refused );

			return saved && back && reset && refused;
		}

		// an option change reaches only its element (the timer's also its view), the same value again pushes
		// nothing, and later frames push no more than before.
		bool test_option_isolation( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&          registry = rig.m_hud.registry( );
			const std::size_t          timer    = rig.find( "timer" );
			const std::size_t          chip     = rig.find( "hud_value_chip" );
			const hud::option_values_t speed    = *rig.m_hud.view( "speed" );
			const hud::option_values_t status   = *rig.m_hud.view( "status" );
			const hud::option_values_t styles[]{ registry.applied( rig.find( "speed" ) ),
			                                     registry.applied( rig.find( "status" ) ), registry.applied( chip ) };
			const std::size_t          splits = registry.options( timer ).find( "splits" );

			// frames with nothing changing push nothing, before and after.
			rig.frame( );
			const std::uint64_t idle = rig.m_hud.pushes( );
			rig.frame( );
			const bool quiet = rig.m_hud.pushes( ) == idle;

			const std::uint64_t before  = rig.m_hud.pushes( );
			const bool          changed = registry.set_value( timer, hud::option_size, 130 ) &&
			                     registry.set_value( timer, splits, 2 );
			const std::uint64_t pushed     = rig.m_hud.pushes( ) - before;
			const bool          timer_view = registry.applied( timer )[ hud::option_size ] == 130 &&
			                        ( *rig.m_hud.view( "timer" ) )[ splits ] == 2;
			const bool others = speed == *rig.m_hud.view( "speed" ) && status == *rig.m_hud.view( "status" ) &&
			                    styles[ 0 ] == registry.applied( rig.find( "speed" ) ) &&
			                    styles[ 1 ] == registry.applied( rig.find( "status" ) ) &&
			                    styles[ 2 ] == registry.applied( chip );

			const std::uint64_t again = rig.m_hud.pushes( );
			registry.set_value( timer, hud::option_size, 130 );
			const bool same = rig.m_hud.pushes( ) == again;

			rig.frame( );
			const std::uint64_t later = rig.m_hud.pushes( );
			rig.frame( );
			const bool still = rig.m_hud.pushes( ) == later;

			if( !( quiet && changed && pushed > 0 && timer_view && others && same && still ) )
				std::printf( "quiet=%d changed=%d pushed=%u view=%d others=%d same=%d still=%d\n", quiet, changed,
				             static_cast< unsigned >( pushed ), timer_view, others, same, still );

			return quiet && changed && pushed > 0 && timer_view && others && same && still;
		}

		// size, opacity and background reach every element through the UI, the fullgame timer's and a mod's
		// too, each only its own.
		bool test_option_any_element( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::Hud           hud;
			fullgame::Timer    timer;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;
			fullgame::FullgameHud fullgame_hud;

			if( !hud.install( sources ) || !timer.install( { &events, nullptr, &config, nullptr } ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			hud::HudRegistry& registry = hud.registry( );
			const bool        added = registry.add( { "mod_chip", "/mods/m/chip.rml", "Mod chip", 0.2f, 0.2f, true } );
			const std::size_t fullgame              = element_index( registry, fullgame::FullgameHud::element_id );
			const std::size_t chip                  = element_index( registry, "mod_chip" );
			const hud::option_values_t timer_before = registry.applied( element_index( registry, "timer" ) );
			const hud::option_values_t defaults     = hud::default_values( { } );
			const bool                 start = added && fullgame < registry.count( ) && chip < registry.count( ) &&
			                   registry.applied( fullgame ) == hud::default_values( registry.options( fullgame ) ) &&
			                   registry.applied( chip ) == defaults;

			const bool set = registry.set_value( fullgame, hud::option_size, 150 ) &&
			                 registry.set_value( fullgame, hud::option_background, 0 ) &&
			                 registry.set_value( chip, hud::option_opacity, 40 ) &&
			                 registry.set_value( chip, hud::option_size, 80 );
			const hud::option_values_t full_shown = registry.applied( fullgame );
			const hud::option_values_t chip_shown = registry.applied( chip );
			const bool fullgame_style = hud::scale_of( full_shown ) == 1.5f && hud::opacity_of( full_shown ) == 1.0f &&
			                            !hud::panel_of( full_shown );
			const bool chip_style = near( hud::scale_of( chip_shown ), 0.8f ) &&
			                        near( hud::opacity_of( chip_shown ), 0.4f ) && hud::panel_of( chip_shown );
			const bool alone = registry.applied( element_index( registry, "timer" ) ) == timer_before;

			// what the registry hands the UI, the UI takes for these ids.
			const bool taken = ui.set_hud_element_style( fullgame::FullgameHud::element_id, hud::scale_of( full_shown ),
			                                             hud::opacity_of( full_shown ), false ) &&
			                   ui.set_hud_element_style( "mod_chip", hud::scale_of( chip_shown ),
			                                             hud::opacity_of( chip_shown ), true );

			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			if( !( start && set && fullgame_style && chip_style && alone && taken ) )
				std::printf( "start=%d set=%d fullgame=%d chip=%d alone=%d taken=%d\n", start, set, fullgame_style,
				             chip_style, alone, taken );

			return start && set && fullgame_style && chip_style && alone && taken;
		}

		// the options panel lists, steps and picks the selected element's options, and Cancel puts them back.
		// the frame is the size the UI measures, which it scales itself.
		bool test_editor_options( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t timer    = rig.find( "timer" );
			rig.m_editor.select( static_cast< std::int32_t >( rig.find( "hud_value_chip" ) ) );
			const bool mod = rig.m_editor.options_shown( ) && rig.m_editor.option_count( ) == hud::common_option_count;

			rig.m_editor.select( static_cast< std::int32_t >( timer ) );
			const hud::option_table_t table = registry.options( timer );
			const bool listed = rig.m_editor.options_shown( ) && rig.m_editor.option_count( ) == table.count( ) &&
			                    std::strcmp( rig.m_editor.options( )[ 0 ].m_heading, "Look" ) == 0 &&
			                    std::strcmp( rig.m_editor.options( )[ 0 ].m_value, "100%" ) == 0 &&
			                    std::strcmp( rig.m_editor.options( )[ hud::common_option_count ].m_heading,
			                                 "Content" ) == 0;

			rig.m_editor.step_option( hud::option_size, 1 );
			rig.m_editor.step_option( hud::option_size, 1 );
			const std::size_t decimals = table.find( "decimals" );
			rig.m_editor.pick_option( decimals, 0 );
			rig.m_editor.step_option( table.find( "pace" ), 1 );
			rig.settle( );
			const bool stepped = registry.values( timer )[ hud::option_size ] == 120 &&
			                     near( rig.box( timer ).m_width, 288.0f ) &&
			                     registry.values( timer )[ decimals ] == 0 &&
			                     registry.values( timer )[ table.find( "pace" ) ] == 0 &&
			                     std::strcmp( rig.m_editor.options( )[ hud::option_size ].m_value, "120%" ) == 0;

			// an option pressed is marked focused, so the panel scrolls it into
			// view; another selection clears it and moves the serial,
			// which scrolls the panel back to its top.
			const std::int32_t serial = rig.m_editor.options_serial( );
			rig.m_editor.focus_option( table.count( ) - 1 );
			const bool focused = rig.m_editor.options( )[ table.count( ) - 1 ].m_focused &&
			                     !rig.m_editor.options( )[ 0 ].m_focused && rig.m_editor.options_serial( ) == serial;
			rig.m_editor.select( -1 );
			const bool cleared = rig.m_editor.options_serial( ) != serial;
			rig.m_editor.select( static_cast< std::int32_t >( timer ) );
			const bool unfocused = !rig.m_editor.options( )[ table.count( ) - 1 ].m_focused;

			rig.m_editor.cancel( );
			const bool cancelled = registry.values( timer ) == hud::default_values( table );

			if( !( mod && listed && stepped && focused && cleared && unfocused && cancelled ) )
				std::printf( "mod=%d listed=%d stepped=%d focused=%d cleared=%d unfocused=%d cancelled=%d\n", mod,
				             listed, stepped, focused, cleared, unfocused, cancelled );

			return mod && listed && stepped && focused && cleared && unfocused && cancelled;
		}

		// the editor's frame is the drawn box at every size and anchor; a new size tweens from the shown box,
		// before the UI has measured it. the bar keeps off the selected chips.
		bool test_editor_frames( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry&   registry = rig.m_hud.registry( );
			const std::size_t   chip     = rig.find( "hud_value_chip" );
			const hud::anchor_t anchors[]{ hud::anchor_t::top_left, hud::anchor_t::top_right, hud::anchor_t::center,
			                               hud::anchor_t::bottom, hud::anchor_t::bottom_right };
			const std::int32_t  sizes[]{ 50, 100, 150, 200 };
			bool                fits = true;

			for( const hud::anchor_t anchor : anchors ) {
				for( const std::int32_t size : sizes ) {
					registry.set_layout( chip, { anchor, 0.0f, 0.0f } );
					registry.set_value( chip, hud::option_size, size );
					rig.settle( );
					fits = fits && same_box( rig.box( chip ), rig.measured( chip ) );
				}
			}

			// the status chips, top right: selected at 100% and at 150%.
			const std::size_t status = rig.find( "status" );
			rig.m_editor.select( static_cast< std::int32_t >( status ) );
			rig.settle( );
			const hud::box_t small = rig.box( status );
			const bool       chips = same_box( small, rig.measured( status ) ) && rig.m_editor.bar_bottom( );
			rig.m_measured.m_held  = 1.0f;

			for( int step = 0; step < 5; ++step )
				rig.m_editor.step_option( hud::option_size, 1 );

			const hud::box_t start = rig.box( status );
			rig.frame( );
			const hud::box_t between = rig.box( status );
			const hud::box_t end     = rig.measured( status );
			rig.m_measured.m_held    = 0.0f;
			rig.settle( );
			const bool grown = same_box( start, small ) && between.m_width > small.m_width &&
			                   between.m_width < end.m_width &&
			                   near( between.m_x + between.m_width, end.m_x + end.m_width ) &&
			                   near( between.m_y, end.m_y ) && same_box( rig.box( status ), end ) &&
			                   near( end.m_width, 360.0f ) && rig.m_editor.bar_bottom( );

			if( !( fits && chips && grown ) )
				std::printf( "fits=%d chips=%d grown=%d\n", fits, chips, grown );

			return fits && chips && grown;
		}

		// nothing leaves the screen: a drop past an edge stays on it, and an element grown at an edge moves
		// back first, keeping its anchor, so it never grows through a place off the screen.
		bool test_editor_on_screen( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::size_t chip     = rig.find( "hud_value_chip" );
			registry.set_value( chip, hud::option_size, 150 );
			rig.settle( );

			// held by its middle (360x150) and dropped past the bottom right corner.
			const hud::box_t held = rig.box( chip );
			editor.press( held.m_x + 180.0f, held.m_y + 75.0f );
			editor.move( 1700.0f, 1000.0f, true );
			editor.release( 1700.0f, 1000.0f, true );
			rig.settle( );
			const hud::box_t dropped = rig.box( chip );
			const bool       drop    = near( dropped.m_x, 1240.0f ) && near( dropped.m_y, 750.0f ) &&
			                  same_box( dropped, rig.measured( chip ) );

			// top-left anchored, 10 px from the right edge at 100%: grown to
			// 200% it moves left by what it grew, anchored the same.
			registry.set_value( chip, hud::option_size, 100 );
			registry.set_layout( chip, { hud::anchor_t::top_left, ( 1600.0f - 250.0f ) / 1600.0f, 0.4f } );
			rig.settle( );
			editor.select( static_cast< std::int32_t >( chip ) );
			bool inside = true;

			for( int step = 0; step < 10; ++step ) {
				editor.step_option( hud::option_size, 1 );
				rig.frame( );
				inside = inside && on_screen( rig.box( chip ) );
			}

			rig.settle( );
			const hud::layout_t place = registry.layout( chip );
			const hud::box_t    grown = rig.box( chip );
			const bool          kept  = inside && place.m_anchor == hud::anchor_t::top_left &&
			                  near( grown.m_x + grown.m_width, 1600.0f ) && near( grown.m_width, 480.0f ) &&
			                  near( grown.m_y, 360.0f ) && same_box( grown, rig.measured( chip ) );

			// shrunk again it stays where it was moved to.
			editor.step_option( hud::option_size, -1 );
			rig.settle( );
			const bool shrunk = near( rig.box( chip ).m_x, grown.m_x ) && near( rig.box( chip ).m_width, 456.0f );

			if( !( drop && kept && shrunk ) )
				std::printf( "drop=%d kept=%d shrunk=%d\n", drop, kept, shrunk );

			return drop && kept && shrunk;
		}

		// the dragged element's frame never tweens: a size still on
		// its way ends when the element is grabbed, and the frame is where
		// the pointer holds it on every move.
		bool test_editor_drag_direct( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudEditor&   editor = rig.m_editor;
			const std::size_t chip   = rig.find( "hud_value_chip" );
			editor.select( static_cast< std::int32_t >( chip ) );

			for( int step = 0; step < 5; ++step )
				editor.step_option( hud::option_size, 1 );

			const hud::box_t tweening = rig.box( chip );
			const hud::box_t target   = rig.measured( chip );

			editor.press( tweening.m_x + 10.0f, tweening.m_y + 10.0f );
			const bool grabbed = same_box( rig.box( chip ), target ) && !same_box( tweening, target );
			bool       direct  = true;

			for( int step = 1; step <= 5; ++step ) {
				const float x = 300.0f + 37.0f * static_cast< float >( step );
				const float y = 300.0f + 23.0f * static_cast< float >( step );
				editor.move( x, y, true );
				const hud::box_t moved{ x - 10.0f, y - 10.0f, target.m_width, target.m_height };
				direct = direct && same_box( rig.box( chip ), moved );
				rig.frame( );
				direct = direct && same_box( rig.box( chip ), moved );
			}

			editor.release( 300.0f, 300.0f, true );
			const bool dropped = same_box( rig.box( chip ), { 290.0f, 290.0f, target.m_width, target.m_height } );

			if( !( grabbed && direct && dropped ) )
				std::printf( "grabbed=%d direct=%d dropped=%d\n", grabbed, direct, dropped );

			return grabbed && direct && dropped;
		}

		// does the value read as expected? prints the two when not.
		bool reads_as( float value, std::size_t decimals, const char* expected ) {
			char text[ 24 ];
			hud::format_readout( hud::readout_steps( value, decimals ), decimals, text, sizeof( text ) );

			if( std::strcmp( text, expected ) == 0 )
				return true;

			std::printf( "  %g at %u: \"%s\", wanted \"%s\"\n", static_cast< double >( value ),
			             static_cast< unsigned >( decimals ), text, expected );

			return false;
		}

		// the readouts' numbers: rounded to the decimal places, a dot
		// whatever the locale, never "-0", an em dash for nothing to show.
		bool test_readout_format( ) {
			const bool numbers = reads_as( 1024.5f, 2, "1024.50" ) && reads_as( -1243.518f, 2, "-1243.52" ) &&
			                     reads_as( 12.5f, 0, "13" ) && reads_as( -97.31f, 1, "-97.3" ) &&
			                     reads_as( 0.1234f, 3, "0.123" ) && reads_as( 3.0f, 12, "3.000000000" );

			// 9 decimals are the float's own: the map's edge, the smallest step
			// from 0.1, and the longest text there is.
			const bool full = reads_as( -1243.518f, 9, "-1243.517944336" ) &&
			                  reads_as( 16383.9990234375f, 9, "16383.999023438" ) &&
			                  reads_as( -16383.9990234375f, 9, "-16383.999023438" ) &&
			                  reads_as( 0.1f, 9, "0.100000001" ) &&
			                  reads_as( std::nextafter( 0.1f, 1.0f ), 9, "0.100000009" ) &&
			                  reads_as( -0.0f, 9, "0.000000000" ) && reads_as( -1e30f, 9, "-1000000.000000000" );
			const bool zero = reads_as( -0.004f, 2, "0.00" ) && reads_as( -0.4f, 0, "0" ) &&
			                  reads_as( -0.006f, 2, "-0.01" ) && reads_as( 0.0f, 0, "0" );
			const bool missing = reads_as( std::nanf( "" ), 2, "\xE2\x80\x94" ) &&
			                     hud::readout_steps( std::numeric_limits< float >::infinity( ), 1 ) == hud::no_reading;

			// an axis formats only when it reads differently at its decimals.
			hud::readout_axis_t axis{ };
			const bool          first = hud::read_axis( axis, 1.234f, true, 2, false ) &&
			                   std::strcmp( axis.m_text, "1.23" ) == 0;
			const bool same = !hud::read_axis( axis, 1.2349f, true, 2, false ) &&
			                  hud::read_axis( axis, 1.2349f, true, 2, true );
			const bool moved = hud::read_axis( axis, 1.236f, true, 2, false ) &&
			                   std::strcmp( axis.m_text, "1.24" ) == 0;
			const bool gone = hud::read_axis( axis, 1.236f, false, 2, false ) &&
			                  std::strcmp( axis.m_text, "\xE2\x80\x94" ) == 0;

			if( !( numbers && full && zero && missing && first && same && moved && gone ) )
				std::printf( "numbers=%d full=%d zero=%d missing=%d first=%d same=%d moved=%d gone=%d\n", numbers, full,
				             zero, missing, first, same, moved, gone );

			return numbers && full && zero && missing && first && same && moved && gone;
		}

		// position, angles and velocity are off in every layout by default,
		// each with its axes, decimal places (2), title, labels and layout;
		// the angles' roll starts off.
		bool test_readout_options( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			bool              ok       = true;
			const char*       ids[]{ "position", "angles", "velocity" };
			const char*       axes[][ 3 ]{ { "x", "y", "z" }, { "pitch", "yaw", "roll" }, { "x", "y", "z" } };

			for( std::size_t readout = 0; readout < 3; ++readout ) {
				const std::size_t index = rig.find( ids[ readout ] );
				if( index >= registry.count( ) )
					return false;

				for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
					ok = ok && !registry.placement( index, static_cast< hud::layout_id_t >( layout ) ).m_visible;

				const hud::option_table_t  table  = registry.options( index );
				const hud::option_values_t values = registry.values( index );

				for( std::size_t axis = 0; axis < 3; ++axis ) {
					const std::size_t option = table.find( axes[ readout ][ axis ] );
					ok                       = ok && option == hud::common_option_count + axis &&
					     values[ option ] == ( readout == 1 && axis == 2 ? 0 : 1 );
				}

				// the position alone has a point, its origin by default.
				const std::size_t point = table.find( "point" );
				ok = ok && values[ table.find( "decimals" ) ] == 2 && values[ table.find( "title" ) ] == 1 &&
				     values[ table.find( "labels" ) ] == 1 && values[ table.find( "layout" ) ] == 0 &&
				     ( readout == 0
				           ? point < table.count( ) && table.at( point )->m_type == hud::option_type_t::choice &&
				                 values[ point ] == 0 && table.count( ) == hud::common_option_count + 8
				           : point >= table.count( ) && table.count( ) == hud::common_option_count + 7 );
			}

			// a decimals choice is saved by its id.
			const std::size_t position = rig.find( "position" );
			const std::size_t decimals = registry.options( position ).find( "decimals" );
			const bool        saved =
			    registry.set_value( position, decimals, 0 ) && !registry.set_value( position, decimals, 10 ) &&
			    std::strstr( stored_text( rig.m_hud.registry( ), "cm", "position" ).c_str( ), "decimals=0" ) != nullptr;

			// what the layouts' file holds reads back: a new 9, and the 3 that was
			// the most before.
			bool filed = true;

			for( const std::int32_t places : { 9, 3 } ) {
				const hud::option_table_t table  = registry.options( position );
				hud::option_values_t      stored = hud::default_values( table );
				hud::option_values_t      read   = stored;
				hud::placement_t          place  = registry.placement( position, hud::layout_id_t::practice );
				stored[ decimals ]               = places;
				hud::read_fields( hud::element_fields( place, place, table, stored ), table, place, read );
				filed = filed && read == stored;
			}

			if( !( ok && saved && filed ) )
				std::printf( "ok=%d saved=%d filed=%d\n", ok, saved, filed );

			return ok && saved && filed;
		}

		// a readout formats nothing while its element or the axis is hidden,
		// and only an axis whose value reads differently at its decimal
		// places while it shows; new decimal places format it again.
		bool test_readout_cost( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::Hud&         hud      = rig.m_hud;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_position = { 100.0f, -200.5f, 64.03125f };
			rig.settle( );

			// hidden: the position moves, nothing is formatted or pushed.
			std::uint64_t before                = hud.pushes( );
			rig.m_state.m_player.m_position.m_x = 150.0f;
			rig.m_state.m_player.m_angles       = { 10.0f, 20.0f, 0.0f };
			rig.frame( );
			const bool hidden = hud.pushes( ) == before && hud.readout_text( 0, 0 )[ 0 ] == '\0' &&
			                    hud.readout_text( 1, 1 )[ 0 ] == '\0';

			// shown: each axis formatted once.
			const std::size_t position = rig.find( "position" );
			const bool        shown    = registry.set_visible( position, true );
			rig.frame( );
			const bool formatted = shown && std::strcmp( hud.readout_text( 0, 0 ), "150.00" ) == 0 &&
			                       std::strcmp( hud.readout_text( 0, 1 ), "-200.50" ) == 0 &&
			                       std::strcmp( hud.readout_text( 0, 2 ), "64.03" ) == 0 &&
			                       hud.readout_text( 1, 0 )[ 0 ] == '\0';

			// a move under a hundredth formats nothing; a move past one, that axis only.
			before                              = hud.pushes( );
			rig.m_state.m_player.m_position.m_x = 150.004f;
			rig.frame( );
			const bool still                    = hud.pushes( ) == before;
			rig.m_state.m_player.m_position.m_y = -200.52f;
			rig.frame( );
			const bool one = hud.pushes( ) == before + 1 && std::strcmp( hud.readout_text( 0, 1 ), "-200.52" ) == 0;

			// an axis switched off formats nothing; whole units read the rest again.
			const hud::option_table_t table = registry.options( position );
			const bool                off   = registry.set_value( position, table.find( "z" ), 0 ) &&
			                 registry.set_value( position, table.find( "decimals" ), 0 );
			before                              = hud.pushes( );
			rig.m_state.m_player.m_position.m_z = 900.0f;
			rig.frame( );

			// (each with its width, at once: the decimals changed)
			const bool whole = off && std::strcmp( hud.readout_text( 0, 0 ), "150" ) == 0 &&
			                   std::strcmp( hud.readout_text( 0, 1 ), "-201" ) == 0 &&
			                   std::strcmp( hud.readout_text( 0, 2 ), "64.03" ) == 0 && hud.pushes( ) == before + 4;
			before = hud.pushes( );
			rig.frame( );
			const bool quiet = hud.pushes( ) == before;

			if( !( hidden && formatted && still && one && whole && quiet ) )
				std::printf( "hidden=%d formatted=%d (%s %s %s) still=%d one=%d whole=%d quiet=%d\n", hidden, formatted,
				             hud.readout_text( 0, 0 ), hud.readout_text( 0, 1 ), hud.readout_text( 0, 2 ), still, one,
				             whole, quiet );

			return hidden && formatted && still && one && whole && quiet;
		}

		// the position shows the origin and reads no view offset; pointed at the eye it adds the offset, an
		// em dash where the eye isn't known. the choice is saved by its id.
		bool test_readout_eye( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::Hud&         hud      = rig.m_hud;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_position = { 100.0f, -200.5f, 0.03125f };
			const std::size_t position      = rig.find( "position" );
			const bool        shown         = registry.set_visible( position, true );
			rig.settle( );
			const bool origin = shown && std::strcmp( hud.readout_text( 0, 2 ), "0.03" ) == 0 &&
			                    rig.m_view_offset_reads == 0;

			// the eye: the point changed reads it at once, then each frame it shows.
			const std::size_t point = registry.options( position ).find( "point" );
			const bool        set   = registry.set_value( position, point, 1 );
			const bool        read  = rig.m_view_offset_reads == 1;
			rig.frame( );
			const bool eye = set && read && std::strcmp( hud.readout_text( 0, 0 ), "100.00" ) == 0 &&
			                 std::strcmp( hud.readout_text( 0, 1 ), "-200.50" ) == 0 &&
			                 std::strcmp( hud.readout_text( 0, 2 ), "64.03" ) == 0 && rig.m_view_offset_reads == 2;
			const bool saved = std::strstr( stored_text( registry, "cm", "position" ).c_str( ), "point=eye" ) !=
			                   nullptr;

			// ducked: the offset follows; unknown: an em dash.
			rig.m_view_offset.m_z = 28.0f;
			rig.frame( );
			const bool ducked       = std::strcmp( hud.readout_text( 0, 2 ), "28.03" ) == 0;
			rig.m_view_offset_known = false;
			rig.frame( );
			const bool unknown = std::strcmp( hud.readout_text( 0, 2 ), "\xE2\x80\x94" ) == 0;

			// hidden: no reads; back to the origin: none either.
			rig.m_view_offset_known    = true;
			const std::uint32_t reads  = rig.m_view_offset_reads;
			const bool          hidden = registry.set_visible( position, false );
			rig.settle( );
			const bool no_hidden = hidden && rig.m_view_offset_reads == reads;
			const bool back      = registry.set_visible( position, true ) && registry.set_value( position, point, 0 );
			rig.settle( );
			const bool feet = back && std::strcmp( hud.readout_text( 0, 2 ), "0.03" ) == 0 &&
			                  rig.m_view_offset_reads == reads;

			if( !( origin && eye && saved && ducked && unknown && no_hidden && feet ) )
				std::printf( "origin=%d eye=%d (%s %u) saved=%d ducked=%d unknown=%d no_hidden=%d feet=%d (%s %u)\n",
				             origin, eye, hud.readout_text( 0, 2 ), rig.m_view_offset_reads, saved, ducked, unknown,
				             no_hidden, feet, hud.readout_text( 0, 2 ), rig.m_view_offset_reads );

			return origin && eye && saved && ducked && unknown && no_hidden && feet;
		}

		// the editor's preview shows every readout, hidden ones too, and an
		// option changed there shows at once.
		bool test_readout_preview( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_velocity = { 290.25f, -87.0f, 0.0f };
			rig.frame( );
			const bool none = rig.m_hud.readout_text( 2, 0 )[ 0 ] == '\0';

			const bool opened   = rig.open( );
			const bool previews = std::strcmp( rig.m_hud.readout_text( 2, 0 ), "290.25" ) == 0 &&
			                      std::strcmp( rig.m_hud.readout_text( 2, 1 ), "-87.00" ) == 0;
			const std::size_t velocity = rig.find( "velocity" );
			const bool        changed  = rig.m_hud.registry( ).set_value(
                                     velocity, rig.m_hud.registry( ).options( velocity ).find( "decimals" ), 1 ) &&
			                     std::strcmp( rig.m_hud.readout_text( 2, 0 ), "290.3" ) == 0;

			if( !( none && opened && previews && changed ) )
				std::printf( "none=%d opened=%d previews=%d (%s) changed=%d\n", none, opened, previews,
				             rig.m_hud.readout_text( 2, 0 ), changed );

			return none && opened && previews && changed;
		}

		// in a level, a shown readout follows the mode at the next frame.
		bool readout_run_mode_in_level( ) {
			// the same in a level, where a shown readout reads at the next frame.
			editor_rig_t level;

			if( !level.start( ) )
				return false;

			std::snprintf( level.m_state.m_map, sizeof( level.m_state.m_map ), "sp_a1_intro2" );
			level.m_state.m_player.m_known    = true;
			level.m_state.m_player.m_velocity = { 290.1f, -87.0f, 0.0f };
			hud::HudRegistry& registry        = level.m_hud.registry( );
			const std::size_t shown           = level.find( "velocity" );
			const bool        set             = registry.set_visible( shown, true ) &&
			                 registry.set_value( shown, registry.options( shown ).find( "decimals" ), 9 );
			level.frame( );
			const bool level_run = std::strcmp( level.m_hud.readout_text( 2, 0 ), "290.10" ) == 0;
			level.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );

			for( int frame = 0; frame < 120 && registry.switching( ); ++frame )
				level.frame( );

			// each layout keeps its own options: the practice one is set to 9 too.
			const bool also = !registry.switching( ) && registry.set_visible( shown, true ) &&
			                  registry.set_value( shown, registry.options( shown ).find( "decimals" ), 9 );
			level.frame( );
			const bool level_practice = std::strcmp( level.m_hud.readout_text( 2, 0 ), "290.100006104" ) == 0;
			level.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			for( int frame = 0; frame < 120 && registry.switching( ); ++frame )
				level.frame( );

			level.frame( );
			const bool level_back = std::strcmp( level.m_hud.readout_text( 2, 0 ), "290.10" ) == 0;

			const bool level_ok = set && level_run && also && level_practice && level_back;
			if( !level_ok )
				std::printf( "  set=%d level_run=%d also=%d level_practice=%d level_back=%d (%s)\n", set, level_run,
				             also, level_practice, level_back, level.m_hud.readout_text( 2, 0 ) );

			return level_ok;
		}

		// Run mode shows a readout at most 2 decimal places, as the speedrun
		// rules allow: a layout set to 9 shows 2 in Run mode and 9 in
		// Practice, and switching the mode reads the axes again.
		bool test_readout_run_mode( ) {
			const bool capped = hud::shown_decimals( 9, run_mode_t::run ) == 2 &&
			                    hud::shown_decimals( 9, run_mode_t::practice ) == 9 &&
			                    hud::shown_decimals( 1, run_mode_t::run ) == 1 &&
			                    hud::shown_decimals( 0, run_mode_t::run ) == 0 &&
			                    hud::shown_decimals( 10, run_mode_t::practice ) == hud::max_readout_decimals;

			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_player.m_known    = true;
			rig.m_state.m_player.m_velocity = { 290.1f, -87.0f, 0.0f };
			rig.frame( );

			const std::size_t velocity = rig.find( "velocity" );
			const bool        nine     = rig.open( ) &&
			                  rig.m_hud.registry( ).set_value(
			                      velocity, rig.m_hud.registry( ).options( velocity ).find( "decimals" ), 9 );
			const bool run = std::strcmp( rig.m_hud.readout_text( 2, 0 ), "290.10" ) == 0;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.frame( );
			const bool practice = std::strcmp( rig.m_hud.readout_text( 2, 0 ), "290.100006104" ) == 0;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.frame( );
			const bool back = std::strcmp( rig.m_hud.readout_text( 2, 0 ), "290.10" ) == 0;

			const bool level_ok = readout_run_mode_in_level( );

			const bool preview_ok = capped && nine && run && practice && back;
			if( !preview_ok )
				std::printf( "  capped=%d nine=%d run=%d practice=%d back=%d\n", capped, nine, run, practice, back );

			return preview_ok && level_ok;
		}

		// what falls in the five seconds and in the half second the average covers.
		bool frame_windows_ok( ) {
			hud::frame_ring_t frames;

			// 150 frames: the 1% low is the slowest frame alone. a frame 6 s
			// ago falls out of the 5 s window, and one 0.4 s ago is in the
			// half second's average while one 0.6 s ago isn't.
			frames.clear( );
			frames.push( 0.5f );

			for( int frame = 0; frame < 149; ++frame )
				frames.push( 0.04f );

			const hud::frame_stats_t window = hud::frame_stats( frames );
			const bool windows = near( window.m_low_fps, 25.0f, 0.01f ) && near( window.m_min_fps, 25.0f, 0.01f ) &&
			                     near( window.m_fps, 25.0f, 0.01f );
			frames.clear( );
			frames.push( 0.1f );

			for( int frame = 0; frame < 10; ++frame )
				frames.push( 0.04f );

			const hud::frame_stats_t average = hud::frame_stats( frames );
			const bool               half    = near( average.m_fps, 11.0f / 0.5f, 0.01f ) &&
			                  near( average.m_frame_ms, 500.0f / 11.0f, 0.01f ) &&
			                  near( average.m_min_fps, 10.0f, 0.01f );
			frames.clear( );

			for( int frame = 0; frame < 15; ++frame )
				frames.push( 0.04f );

			const bool crossing = near( hud::frame_stats( frames ).m_fps, 25.0f, 0.01f );

			if( !( windows && half && crossing ) )
				std::printf( "  windows=%d half=%d crossing=%d\n", windows, half, crossing );

			return windows && half && crossing;
		}

		// the overlay's numbers: rate and frame time over half a second, the 1% low and the slowest and
		// fastest frames over five seconds; nothing without a frame.
		bool test_perf_stats( ) {
			hud::frame_ring_t frames;
			const bool        empty = !hud::frame_stats( frames ).m_known;

			// 4 ms frames: 250 FPS, 4.00 ms, every number the same.
			for( int frame = 0; frame < 500; ++frame )
				frames.push( 0.004f );

			const hud::frame_stats_t steady = hud::frame_stats( frames );
			const bool               even   = steady.m_known && near( steady.m_fps, 250.0f, 0.1f ) &&
			                  near( steady.m_frame_ms, 4.0f, 0.001f ) && near( steady.m_low_fps, 250.0f, 0.1f ) &&
			                  near( steady.m_min_fps, 250.0f, 0.1f ) && near( steady.m_max_fps, 250.0f, 0.1f );

			// 990 frames of 4 ms and 10 of 20 ms (4.16 s, all in the window):
			// the 1% low is the ten slow ones' rate, 50; min 50, max 250.
			frames.clear( );

			for( int frame = 0; frame < 1000; ++frame )
				frames.push( frame % 100 == 50 ? 0.02f : 0.004f );

			const hud::frame_stats_t hitches = hud::frame_stats( frames );
			const bool low = near( hitches.m_low_fps, 50.0f, 0.01f ) && near( hitches.m_min_fps, 50.0f, 0.01f ) &&
			                 near( hitches.m_max_fps, 250.0f, 0.1f );

			const bool windows = frame_windows_ok( );

			// the ring: the newest max_frames, the oldest dropped.
			frames.clear( );

			for( std::size_t frame = 0; frame < hud::max_frames + 10; ++frame )
				frames.push( static_cast< float >( frame ) );

			const bool ring = frames.count( ) == hud::max_frames &&
			                  frames.newest( 0 ) == static_cast< float >( hud::max_frames + 9 ) &&
			                  frames.newest( hud::max_frames - 1 ) == 10.0f;

			if( !( empty && even && low && windows && ring ) )
				std::printf( "  empty=%d even=%d low=%d (%g %g %g) windows=%d ring=%d\n", empty, even, low,
				             static_cast< double >( hitches.m_low_fps ), static_cast< double >( hitches.m_min_fps ),
				             static_cast< double >( hitches.m_max_fps ), windows, ring );

			return empty && even && low && windows && ring;
		}

		// the graphs: frames into columns of 1/30 s, a long frame
		// filling each column it covers; a column's points as a fraction of
		// the graph's top, the columns not there yet empty.
		bool test_perf_graph( ) {
			const bool points = graph_point( 0.0f ) == graph_lowest && graph_point( -1.0f ) == graph_lowest &&
			                    graph_point( std::nanf( "" ) ) == graph_lowest &&
			                    graph_point( 2.0f ) == static_cast< char >( graph_lowest + graph_levels - 1 ) &&
			                    near( graph_fraction( graph_point( 0.5f ) ), 0.5f ) &&
			                    near( graph_fraction( graph_point( 1.0f ) ), 1.0f, 0.0001f ) &&
			                    graph_fraction( graph_no_point ) < 0.0f;

			// a second at 60 FPS: 30 columns of two frames each.
			hud::GraphColumns columns;
			bool              completed = false;

			for( int frame = 0; frame < 60; ++frame )
				completed = columns.add( 1.0f / 60.0f ) || completed;

			const bool second = completed && columns.columns( ).count( ) == 30 &&
			                    near( columns.columns( ).newest( 0 ).m_slowest, 1.0f / 60.0f, 0.0001f );

			// a 100 ms frame: three more columns, each with that frame.
			columns.add( 0.1f );
			const bool hitch = columns.columns( ).count( ) == 33 &&
			                   near( columns.columns( ).newest( 0 ).m_slowest, 0.1f ) &&
			                   near( columns.columns( ).newest( 2 ).m_slowest, 0.1f ) &&
			                   near( columns.columns( ).newest( 3 ).m_slowest, 1.0f / 60.0f, 0.0001f );

			// a 5 s graph (150 columns): 117 empty, then the 30 at 16.7 ms of
			// a 20 ms top and the three at the top; the FPS graph at 120.
			char frame_time[ hud::max_graph_columns + 1 ];
			char fps[ hud::max_graph_columns + 1 ];
			hud::graph_points( columns.columns( ), 150, hud::graph_kind_t::frame_time, 20.0f, frame_time,
			                   sizeof( frame_time ) );
			hud::graph_points( columns.columns( ), 150, hud::graph_kind_t::fps, 120.0f, fps, sizeof( fps ) );
			const bool drawn = std::strlen( frame_time ) == 150 && frame_time[ 116 ] == graph_no_point &&
			                   near( graph_fraction( frame_time[ 117 ] ), 1000.0f / 60.0f / 20.0f ) &&
			                   frame_time[ 149 ] == graph_point( 1.0f ) && near( graph_fraction( fps[ 117 ] ), 0.5f ) &&
			                   near( graph_fraction( fps[ 149 ] ), 10.0f / 120.0f );

			// a buffer too small for the length holds what fits.
			char small[ 8 ];
			hud::graph_points( columns.columns( ), 150, hud::graph_kind_t::frame_time, 20.0f, small, sizeof( small ) );
			const bool capped = std::strlen( small ) == 7;

			if( !( points && second && hitch && drawn && capped ) )
				std::printf( "points=%d second=%d (%u) hitch=%d drawn=%d capped=%d\n", points, second,
				             static_cast< unsigned >( columns.columns( ).count( ) ), hitch, drawn, capped );

			return points && second && hitch && drawn && capped;
		}

		// an option's value by its id; -1 when the table has none.
		std::int32_t option_value( const hud::option_table_t& table, const hud::option_values_t& values,
		                           const char* id ) {
			const std::size_t option = table.find( id );

			return option < table.count( ) ? values[ option ] : -1;
		}

		// the overlay is off in every layout by default, the frame rate its
		// only part on, its graphs 5 s long with tops of 20 ms and 300 FPS.
		bool test_perf_options( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t index    = rig.find( "performance" );
			if( index >= registry.count( ) )
				return false;

			bool hidden = true;

			for( std::size_t layout = 0; layout < hud::layout_count; ++layout )
				hidden = hidden && !registry.placement( index, static_cast< hud::layout_id_t >( layout ) ).m_visible;

			const hud::option_table_t  table  = registry.options( index );
			const hud::option_values_t values = registry.values( index );
			const bool                 defaults =
			    table.count( ) == hud::common_option_count + hud::max_element_options &&
			    option_value( table, values, "fps" ) == 1 && option_value( table, values, "frame_time" ) == 0 &&
			    option_value( table, values, "low" ) == 0 && option_value( table, values, "min_max" ) == 0 &&
			    option_value( table, values, "frame_graph" ) == 0 && option_value( table, values, "fps_graph" ) == 0 &&
			    option_value( table, values, "graph_length" ) == 5 && option_value( table, values, "graph_ms" ) == 20 &&
			    option_value( table, values, "graph_fps" ) == 300 && option_value( table, values, "title" ) == 0 &&
			    option_value( table, values, "labels" ) == 1 && option_value( table, values, "layout" ) == 0;

			// the length takes 2 to 10 s; a change is saved with the layout.
			const std::size_t length = table.find( "graph_length" );
			const bool saved = registry.set_value( index, length, 10 ) && !registry.set_value( index, length, 11 ) &&
			                   !registry.set_value( index, length, 1 ) &&
			                   std::strstr( stored_text( rig.m_hud.registry( ), "cm", "performance" ).c_str( ),
			                                "graph_length=10" ) != nullptr;

			if( !( hidden && defaults && saved ) )
				std::printf( "hidden=%d defaults=%d saved=%d\n", hidden, defaults, saved );

			return hidden && defaults && saved;
		}

		// the overlay costs nothing off. on, numbers are formatted at most four times a second and only when
		// they read differently, a graph only while shown and at most once per column.
		bool test_perf_cost( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&       registry    = rig.m_hud.registry( );
			const hud::Performance& performance = rig.m_hud.performance( );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.settle( );
			// off: a second of frames formats and pushes nothing.
			std::uint64_t       pushes  = rig.m_hud.pushes( );
			const std::uint64_t formats = performance.formats( );
			run_frames( rig, 100, 0.01f );
			const bool off = rig.m_hud.pushes( ) == pushes && performance.formats( ) == formats;

			// on: a second at 100 FPS formats the frame rate once on, then at
			// each refresh it reads differently (once here: "100" from then);
			// its width follows when its length changes.
			const std::size_t index = rig.find( "performance" );
			const bool        shown = registry.set_visible( index, true );
			pushes                  = rig.m_hud.pushes( );
			run_frames( rig, 100, 0.01f );
			const std::uint64_t first = performance.formats( ) - formats;
			const bool          on = shown && std::strcmp( performance.text( hud::perf_value_t::fps ), "100" ) == 0 &&
			                first >= 1 && first <= 3 && rig.m_hud.pushes( ) - pushes >= first &&
			                rig.m_hud.pushes( ) - pushes <= 2 * first;
			const std::uint64_t steady = performance.formats( );
			run_frames( rig, 100, 0.01f );
			const bool still = performance.formats( ) == steady &&
			                   performance.text( hud::perf_value_t::frame_time )[ 0 ] == '\0';

			// the frame time turned on: formatted at once, "10.00".
			const hud::option_table_t table = registry.options( index );
			const bool                part  = registry.set_value( index, table.find( "frame_time" ), 1 ) &&
			                  std::strcmp( performance.text( hud::perf_value_t::frame_time ), "10.00" ) == 0;

			// the frame time graph: points at most once per column, 30 a second.
			pushes           = rig.m_hud.pushes( );
			const bool graph = registry.set_value( index, table.find( "frame_graph" ), 1 ) &&
			                   std::strlen( performance.text( hud::perf_value_t::frame_graph ) ) == 150;
			run_frames( rig, 50, 0.02f );
			const std::uint64_t graphed = rig.m_hud.pushes( ) - pushes;
			const bool          drawn   = graph && graphed >= 25 && graphed <= 1 + 30 + 4 * 3 &&
			                   performance.text( hud::perf_value_t::frame_graph )[ 149 ] == graph_point( 1.0f );

			// off again: nothing.
			const bool          hide   = registry.set_visible( index, false );
			const std::uint64_t before = performance.formats( );
			pushes                     = rig.m_hud.pushes( );
			run_frames( rig, 100, 0.005f );
			const bool quiet = hide && rig.m_hud.pushes( ) == pushes && performance.formats( ) == before;

			if( !( off && on && still && part && drawn && quiet ) )
				std::printf( "off=%d on=%d (%s, %u formats) still=%d part=%d drawn=%d (%u pushes) quiet=%d\n", off, on,
				             performance.text( hud::perf_value_t::fps ), static_cast< unsigned >( first ), still, part,
				             drawn, static_cast< unsigned >( graphed ), quiet );

			return off && on && still && part && drawn && quiet;
		}

		// the editor's preview works the overlay out, hidden or not, with
		// every part, so each shows as soon as the player turns it on.
		bool test_perf_preview( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			const bool opened = rig.open( );

			for( int frame = 0; frame < 40; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, 0.01f, &rig.m_state } );

			const hud::Performance& performance = rig.m_hud.performance( );
			const bool              parts = std::strcmp( performance.text( hud::perf_value_t::fps ), "100" ) == 0 &&
			                   std::strcmp( performance.text( hud::perf_value_t::frame_time ), "10.00" ) == 0 &&
			                   std::strcmp( performance.text( hud::perf_value_t::low ), "100" ) == 0 &&
			                   std::strcmp( performance.text( hud::perf_value_t::max ), "100" ) == 0 &&
			                   std::strlen( performance.text( hud::perf_value_t::fps_graph ) ) == 150;

			if( !( opened && parts ) )
				std::printf( "opened=%d parts=%d (%s %s)\n", opened, parts, performance.text( hud::perf_value_t::fps ),
				             performance.text( hud::perf_value_t::frame_time ) );

			return opened && parts;
		}

		// a value's width follows its text: wider at once, narrower
		// only once a shorter text held for fit_hold_seconds (the longest of
		// them), at once when an option changed what shows.
		bool test_fit_hold( ) {
			hud::fit_t fit{ };
			const bool grew = hud::fit_length( fit, 2, 0.0 ) && fit.m_width == 2 && hud::fit_length( fit, 3, 1.0 ) &&
			                  fit.m_width == 3;
			const bool held = !hud::fit_length( fit, 2, 1.5 ) && !hud::fit_length( fit, 1, 2.0 ) && fit.m_width == 3 &&
			                  !hud::settle_fit( fit, 3.4 ) && fit.m_width == 3;
			const bool settled = hud::settle_fit( fit, 3.5 ) && fit.m_width == 2 &&
			                     hud::next_narrowing( 0.0, fit ) == 5.5 && hud::settle_fit( fit, 5.5 ) &&
			                     fit.m_width == 1 && hud::next_narrowing( 0.0, fit ) == 0.0;
			const bool flicker = hud::fit_length( fit, 3, 6.0 ) && !hud::fit_length( fit, 2, 6.1 ) &&
			                     !hud::fit_length( fit, 3, 6.2 ) && hud::next_narrowing( 0.0, fit ) == 0.0 &&
			                     fit.m_width == 3;

			const bool at_once = hud::fit_length( fit, 1, 7.0, true ) && fit.m_width == 1 &&
			                     hud::text_length( "\xE2\x80\x94" ) == 1 && hud::text_length( "-12.48" ) == 6;
			if( !( grew && held && settled && flicker && at_once ) )
				std::printf( "grew=%d held=%d settled=%d flicker=%d at_once=%d\n", grew, held, settled, flicker,
				             at_once );

			return grew && held && settled && flicker && at_once;
		}

		// 10 ms frames with these latencies, 0 for none; every 40th present of 20 ms spikes to 100.
		void latency_frames( hud::Performance& performance, const hud::perf_view_t& view, int count, float present_ms,
		                     float screen_ms ) {
			for( int frame = 0; frame < count; ++frame ) {
				if( present_ms > 0.0f ) {
					const bool spike = frame % 40 == 0 && present_ms == 20.0f;
					performance.add_latency( { spike ? 100.0f : present_ms, latency_kind_t::to_present } );
				}

				if( screen_ms > 0.0f )
					performance.add_latency( { screen_ms, latency_kind_t::to_screen } );

				performance.frame( 0.01f, view, false );
			}
		}

		// latencies: the input delay's half-second average and five-second 1% high, to the display or, after
		// two seconds without one, to present; render time only with readings; the graph takes the longest.
		bool test_perf_latency( ) {
			hud::Performance performance;
			hud::perf_view_t view{ };
			view.m_fps         = false;
			view.m_delay       = 2;
			view.m_render      = true;
			view.m_delay_graph = true;
			const auto text    = [ & ]( hud::perf_value_t value ) { return std::string{ performance.text( value ) }; };

			// four seconds with a 100 ms spike every 40 frames, then one plain:
			// the average 20, the 1% high the spikes'.
			latency_frames( performance, view, 400, 20.0f, 0.0f );
			latency_frames( performance, view, 100, 25.0f, 0.0f );
			const bool present = text( hud::perf_value_t::delay ) == "25.0" &&
			                     text( hud::perf_value_t::delay_high ) == "100.0" && !performance.row( ).m_to_screen &&
			                     !performance.row( ).m_render_known;

			// a display time: the input delay runs to the screen from then on.
			latency_frames( performance, view, 60, 20.0f, 30.0f );
			const std::string graph  = text( hud::perf_value_t::delay_graph );
			const bool        screen = performance.row( ).m_to_screen && text( hud::perf_value_t::delay ) == "30.0" &&
			                    text( hud::perf_value_t::delay_high ) == "30.0" && graph.size( ) == 150 &&
			                    graph.back( ) == graph_point( 30.0f / 40.0f );

			// render times, 16 at once: shown while they come, gone two seconds on.
			for( int reading = 0; reading < 16; ++reading )
				performance.add_latency( { 6.0f, latency_kind_t::render } );

			latency_frames( performance, view, 30, 0.0f, 30.0f );
			const bool render = performance.row( ).m_render_known && text( hud::perf_value_t::render ) == "6.0";
			latency_frames( performance, view, 250, 22.0f, 0.0f );
			const bool fell = !performance.row( ).m_render_known && !performance.row( ).m_to_screen &&
			                  text( hud::perf_value_t::delay ) == "22.0";

			if( !( present && screen && render && fell ) )
				std::printf( "present=%d screen=%d render=%d fell=%d (%s / %s / %s)\n", present, screen, render, fell,
				             text( hud::perf_value_t::delay ).c_str( ), text( hud::perf_value_t::delay_high ).c_str( ),
				             text( hud::perf_value_t::render ).c_str( ) );

			return present && screen && render && fell;
		}

		// nothing is timed unless a latency shows: the source isn't
		// asked while every latency option is off or the overlay hidden, is
		// told once when they stop, and is asked for only what shows.
		bool test_perf_latency_source( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&         registry = rig.m_hud.registry( );
			const std::size_t         index    = rig.find( "performance" );
			const hud::option_table_t table    = registry.options( index );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.settle( );
			// shown, with the frame rate alone: never asked.
			const bool shown = registry.set_visible( index, true );
			run_frames( rig, 50, 0.01f );
			const bool idle = shown && rig.m_latency_calls == 0;

			// the input delay: asked each frame for it alone.
			const bool delay_on = registry.set_value( index, table.find( "input_delay" ), 1 );
			run_frames( rig, 50, 0.01f );
			const hud::Performance& performance = rig.m_hud.performance( );
			const bool delay = delay_on && rig.m_latency_calls == 50 && rig.m_latency_delay && !rig.m_latency_render &&
			                   std::strcmp( performance.text( hud::perf_value_t::delay ), "16.0" ) == 0 &&
			                   performance.row( ).m_to_screen;

			// the render time too, then both off: told once, then left alone.
			const bool render = registry.set_value( index, table.find( "render_time" ), 1 ) &&
			                    ( run_frames( rig, 1, 0.01f ), rig.m_latency_render );
			registry.set_value( index, table.find( "input_delay" ), 0 );
			registry.set_value( index, table.find( "render_time" ), 0 );
			const std::uint32_t before = rig.m_latency_calls;
			run_frames( rig, 50, 0.01f );
			const bool stopped = rig.m_latency_calls == before + 1 && !rig.m_latency_delay && !rig.m_latency_render;

			// the graph alone times the input delay; hiding the overlay stops it.
			registry.set_value( index, table.find( "delay_graph" ), 1 );
			run_frames( rig, 5, 0.01f );
			const bool          graph  = rig.m_latency_delay;
			const bool          hidden = registry.set_visible( index, false );
			const std::uint32_t asked  = rig.m_latency_calls;
			run_frames( rig, 50, 0.01f );
			const bool quiet = hidden && rig.m_latency_calls == asked + 1 && !rig.m_latency_delay;

			if( !( idle && delay && render && stopped && graph && quiet ) )
				std::printf( "idle=%d delay=%d render=%d stopped=%d graph=%d quiet=%d (%u calls)\n", idle, delay,
				             render, stopped, graph, quiet, static_cast< unsigned >( rig.m_latency_calls ) );

			return idle && delay && render && stopped && graph && quiet;
		}

		// a rate past what fps_max allows reads as 999, so the overlay's rates
		// are three digits at most.
		bool test_perf_rate_cap( ) {
			hud::Performance performance;
			hud::perf_view_t view{ };
			view.m_low     = true;
			view.m_min_max = true;

			for( int frame = 0; frame < 4000; ++frame )
				performance.frame( 0.0004f, view, false );

			bool capped = true;

			for( const hud::perf_value_t value :
			     { hud::perf_value_t::fps, hud::perf_value_t::low, hud::perf_value_t::min, hud::perf_value_t::max } )
				capped = capped && std::strcmp( performance.text( value ), "999" ) == 0;

			if( !capped )
				std::printf( "fps=%s low=%s\n", performance.text( hud::perf_value_t::fps ),
				             performance.text( hud::perf_value_t::low ) );

			return capped;
		}

		// one recorded tick of the player for the movement stats.
		struct recorded_tick_t {
			std::int32_t m_tick;
			bool         m_grounded;
			vector_t     m_position;
			vector_t     m_velocity;
			float        m_yaw;
			float        m_side_move;
		};

		player_state_t player_at( const recorded_tick_t& tick ) {
			player_state_t player{ };
			player.m_known     = true;
			player.m_grounded  = tick.m_grounded;
			player.m_position  = tick.m_position;
			player.m_velocity  = tick.m_velocity;
			player.m_angles    = { 0.0f, tick.m_yaw, 0.0f };
			player.m_side_move = tick.m_side_move;

			return player;
		}

		// a recorded jump at 300 u/s: two ticks turning right with the right key, one with the left, one
		// with neither, landing 50 units away. its sync is 2 of 3 ticks.
		constexpr recorded_tick_t recorded_jump[]{
		    { 100, true, { 0.0f, 0.0f, 0.0f }, { 290.0f, 0.0f, 0.0f }, 0.0f, 0.0f },
		    { 101, false, { 5.0f, 0.0f, 3.6f }, { 300.0f, 0.0f, 200.0f }, -1.0f, 1.0f },
		    { 102, false, { 10.0f, 0.0f, 6.0f }, { 306.0f, 0.0f, 190.0f }, -2.0f, 1.0f },
		    { 103, false, { 15.0f, 0.0f, 8.0f }, { 310.0f, 0.0f, 20.0f }, -3.0f, -1.0f },
		    { 104, false, { 20.0f, 0.0f, 7.5f }, { 312.0f, 0.0f, -30.0f }, -3.0f, 0.0f },
		    { 105, true, { 30.0f, 40.0f, 0.0f }, { 280.0f, 0.0f, 0.0f }, -3.0f, 0.0f },
		};

		// the tracker shows nothing before a jump lands but the live sync; a tick seen again changes nothing,
		// and a ledge, a tick back in time or an unknown player is no jump.
		bool test_jump_tracker( ) {
			static_assert( std::is_trivially_copyable_v< hud::JumpTracker >,
			               "the tracker is plain data: following a tick never allocates" );

			hud::JumpTracker tracker;
			bool             changed[ 6 ]{ };
			std::int32_t     live[ 6 ]{ };

			for( std::size_t at = 0; at < 6; ++at ) {
				changed[ at ] = tracker.sample( player_at( recorded_jump[ at ] ), recorded_jump[ at ].m_tick );
				live[ at ]    = hud::sync_percent( tracker.sync( ) );
			}

			const bool again = !tracker.sample( player_at( recorded_jump[ 5 ] ), 105 );

			const hud::jump_t& jump = tracker.last( );
			const bool ticks        = !changed[ 0 ] && changed[ 1 ] && !changed[ 2 ] && changed[ 3 ] && !changed[ 4 ] &&
			                   changed[ 5 ] && live[ 0 ] == -1 && live[ 2 ] == 100 && live[ 3 ] == 67 &&
			                   live[ 5 ] == 67;
			const bool stats = tracker.landed( ) && !tracker.jumping( ) && near( jump.m_takeoff_speed, 300.0f ) &&
			                   near( jump.m_gain, 12.0f ) && near( jump.m_distance, 50.0f ) &&
			                   near( jump.m_height, 8.0f ) && tracker.sync( ).m_synced == 2 &&
			                   tracker.sync( ).m_counted == 3;

			// the yaw turns the short way round.
			const bool wrap = near( hud::yaw_turn( 179.0f, -179.0f ), 2.0f ) &&
			                  near( hud::yaw_turn( -179.0f, 179.0f ), -2.0f ) &&
			                  near( hud::yaw_turn( 10.0f, 10.0f ), 0.0f );

			// off a ledge going down: no jump, the last one's stats stay.
			hud::JumpTracker ledge;
			ledge.sample( player_at( { 1, true, { }, { 200.0f, 0.0f, 0.0f }, 0.0f, 0.0f } ), 1 );
			ledge.sample( player_at( { 2, false, { 3.0f, 0.0f, -1.0f }, { 200.0f, 0.0f, -10.0f }, 0.0f, 0.0f } ), 2 );
			const bool walked =
			    !ledge.jumping( ) &&
			    !ledge.sample( player_at( { 3, true, { 6.0f, 0.0f, -2.0f }, { 200.0f, 0.0f, 0.0f }, 0.0f, 0.0f } ),
			                   3 ) &&
			    !ledge.landed( );

			// time going back mid-jump, and an unknown player: the jump is dropped.
			hud::JumpTracker dropped;

			for( std::size_t at = 0; at < 3; ++at )
				dropped.sample( player_at( recorded_jump[ at ] ), recorded_jump[ at ].m_tick );

			const bool back = dropped.jumping( ) && dropped.sample( player_at( recorded_jump[ 1 ] ), 50 ) &&
			                  !dropped.jumping( ) && !dropped.landed( );

			for( std::size_t at = 0; at < 3; ++at )
				dropped.sample( player_at( recorded_jump[ at ] ), 200 + recorded_jump[ at ].m_tick );

			const bool unknown = dropped.jumping( ) && dropped.sample( player_state_t{ }, 303 ) &&
			                     !dropped.jumping( ) && hud::sync_percent( dropped.sync( ) ) == -1;

			if( !( again && ticks && stats && wrap && walked && back && unknown ) )
				std::printf( "again=%d ticks=%d (%d %d %d %d %d %d) stats=%d (%.2f %.2f %.2f %.2f) wrap=%d walked=%d "
				             "back=%d unknown=%d\n",
				             again, ticks, live[ 0 ], live[ 1 ], live[ 2 ], live[ 3 ], live[ 4 ], live[ 5 ], stats,
				             jump.m_takeoff_speed, jump.m_gain, jump.m_distance, jump.m_height, wrap, walked, back,
				             unknown );

			return again && ticks && stats && wrap && walked && back && unknown;
		}

		// a gain reads with its sign, a sync in percent, a missing value as
		// the em dash; the same number shown again formats nothing.
		bool test_movement_format( ) {
			hud::readout_axis_t gain{ };
			const bool up = hud::read_gain( gain, 17.6f, true, false ) && std::strcmp( gain.m_text, "+18" ) == 0 &&
			                !hud::read_gain( gain, 18.2f, true, false );
			const bool down = hud::read_gain( gain, -7.0f, true, false ) && std::strcmp( gain.m_text, "-7" ) == 0;
			const bool zero = hud::read_gain( gain, 0.2f, true, false ) && std::strcmp( gain.m_text, "0" ) == 0;
			const bool none = hud::read_gain( gain, 5.0f, false, false ) &&
			                  std::strcmp( gain.m_text, "\xE2\x80\x94" ) == 0;

			hud::readout_axis_t sync{ };
			const bool percent = hud::read_percent( sync, 82, false ) && std::strcmp( sync.m_text, "82%" ) == 0 &&
			                     !hud::read_percent( sync, 82, false ) && hud::read_percent( sync, 82, true ) &&
			                     std::strcmp( sync.m_text, "82%" ) == 0;
			const bool missing = hud::read_percent( sync, -1, false ) &&
			                     std::strcmp( sync.m_text, "\xE2\x80\x94" ) == 0;
			const bool counted = hud::sync_percent( { 2, 3 } ) == 67 && hud::sync_percent( { 0, 0 } ) == -1 &&
			                     hud::sync_percent( { 5, 5 } ) == 100;

			if( !( up && down && zero && none && percent && missing && counted ) )
				std::printf( "up=%d down=%d zero=%d none=%d percent=%d missing=%d counted=%d (%s %s)\n", up, down, zero,
				             none, percent, missing, counted, gain.m_text, sync.m_text );

			return up && down && zero && none && percent && missing && counted;
		}

		// one recorded tick as the level's state, and its frame.
		void play_tick( editor_rig_t& rig, const recorded_tick_t& tick ) {
			rig.m_state.m_tick   = tick.m_tick;
			rig.m_state.m_player = player_at( tick );
			rig.frame( );
		}

		// the picker lists the two stats in the practice layout only, with sample values.
		bool movement_picker_ok( editor_rig_t& rig, std::size_t jump, std::size_t sync ) {
			using hud::layout_id_t;
			hud::Hud& hud = rig.m_hud;

			// the picker: not in the challenge mode layout, listed in the practice one.
			const bool opened = rig.open( );
			rig.m_editor.open_picker( );
			const std::size_t run_listed = rig.m_editor.picker( ).count( );
			rig.m_editor.pick_layout( layout_id_t::practice );
			const bool listed = opened && run_listed + 2 == rig.m_editor.picker( ).count( ) &&
			                    rig.m_editor.set_shown( jump, true ) && rig.m_editor.set_shown( sync, true ) &&
			                    std::strcmp( hud.jump_text( 0 ), "+18" ) == 0 &&
			                    std::strcmp( hud.sync_text( ), "82%" ) == 0;
			rig.m_editor.done( );

			return listed;
		}

		// the movement stats are practice only: run layouts can't show them, and jumps are followed only in
		// Practice while one shows, pushing nothing without a new tick.
		bool test_movement_practice_only( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::Hud&         hud      = rig.m_hud;
			const std::size_t jump     = rig.find( "jump_stats" );
			const std::size_t sync     = rig.find( "strafe_sync" );
			const bool        refused  = jump < registry.count( ) && sync < registry.count( ) &&
			                     !registry.set_visible( jump, true ) && !registry.visible( jump ) &&
			                     !registry.set_placement( sync, layout_id_t::fullgame, { { }, true } ) &&
			                     !registry.placement( sync, layout_id_t::fullgame ).m_visible;

			const bool listed = movement_picker_ok( rig, jump, sync );

			// in Practice, a level running: the recorded jump.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_challenge_mode = false;
			play_tick( rig, recorded_jump[ 0 ] );
			const bool fresh = hud.layout( ) == layout_id_t::practice && registry.visible( jump ) &&
			                   std::strcmp( hud.jump_text( 0 ), "\xE2\x80\x94" ) == 0 &&
			                   std::strcmp( hud.sync_text( ), "\xE2\x80\x94" ) == 0;

			for( const recorded_tick_t& tick : recorded_jump )
				play_tick( rig, tick );

			const bool stats = std::strcmp( hud.jump_text( 0 ), "+12" ) == 0 &&
			                   std::strcmp( hud.jump_text( 1 ), "300" ) == 0 &&
			                   std::strcmp( hud.jump_text( 2 ), "50.0" ) == 0 &&
			                   std::strcmp( hud.jump_text( 3 ), "8.0" ) == 0 &&
			                   std::strcmp( hud.sync_text( ), "67%" ) == 0;
			std::uint64_t before = hud.pushes( );
			play_tick( rig, recorded_jump[ 5 ] );
			const bool quiet = hud.pushes( ) == before;

			// Run mode: the challenge mode layout, where they never show; a
			// longer jump there is not followed.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.m_state.m_challenge_mode = true;
			rig.settle( );

			for( const recorded_tick_t& tick : recorded_jump ) {
				recorded_tick_t later = tick;
				later.m_tick += 100;
				later.m_position.m_y *= 2.0f;
				play_tick( rig, later );
			}

			const bool run = hud.layout( ) == layout_id_t::challenge_mode && !registry.visible( jump ) &&
			                 !registry.visible( sync ) && std::strcmp( hud.jump_text( 2 ), "50.0" ) == 0;

			if( !( refused && listed && fresh && stats && quiet && run ) )
				std::printf( "refused=%d listed=%d fresh=%d stats=%d (%s %s %s %s %s) quiet=%d run=%d\n", refused,
				             listed, fresh, stats, hud.jump_text( 0 ), hud.jump_text( 1 ), hud.jump_text( 2 ),
				             hud.jump_text( 3 ), hud.sync_text( ), quiet, run );

			return refused && listed && fresh && stats && quiet && run;
		}

		// ---- coop connection ------------------------------------------------------

		// a connection reads calm with its numbers rounded, warns at a limit
		// and keeps warning for its hold, and shows what stands in for a
		// channel without one; the same numbers again change nothing.
		bool test_connection_monitor( ) {
			using hud::ConnectionMonitor;
			constexpr coop_link_t         online = coop_link_t::online;
			const char*                   dash   = "\xE2\x80\x94";
			ConnectionMonitor             monitor;
			const hud::connection_view_t& view = monitor.view( );
			const auto is = []( const char* text, const char* expected ) { return std::strcmp( text, expected ) == 0; };

			const bool good = monitor.show( { online, 0.0424f, 0.004f, 0.0f }, 0.0, true ) &&
			                  is( view.m_status, "Good" ) && !view.m_warning && is( view.m_ping.m_text, "42" ) &&
			                  is( view.m_loss.m_text, "0" ) && is( view.m_choke.m_text, "0" );
			const bool same = !monitor.show( { online, 0.0421f, 0.0f, 0.0f }, 0.5, false ) && !monitor.due( 0.9 ) &&
			                  monitor.due( 1.0 );

			// past the ping's limit, then fine again: warning for the hold, then calm.
			const bool lagging = monitor.show( { online, 0.16f, 0.0f, 0.0f }, 1.0, false ) &&
			                     is( view.m_status, "Lagging" ) && view.m_warning && view.m_ping_high &&
			                     is( view.m_ping.m_text, "160" );
			const bool held = monitor.show( { online, 0.04f, 0.0f, 0.0f }, 2.0, false ) &&
			                  is( view.m_status, "Lagging" ) && view.m_warning && !view.m_ping_high;
			const bool calm = monitor.show( { online, 0.04f, 0.0f, 0.0f }, 4.0, false ) &&
			                  is( view.m_status, "Good" ) && !view.m_warning;

			// loss and choke at their limits, and just under them.
			const bool limits = monitor.show( { online, 0.04f, 0.02f, 0.1f }, 5.0, false ) && view.m_loss_high &&
			                    view.m_choke_high && is( view.m_loss.m_text, "2" ) && is( view.m_choke.m_text, "10" ) &&
			                    view.m_warning;
			const bool under = monitor.show( { online, 0.04f, 0.014f, 0.094f }, 9.0, false ) && !view.m_loss_high &&
			                   !view.m_choke_high && !view.m_warning && is( view.m_loss.m_text, "1" ) &&
			                   is( view.m_choke.m_text, "9" );

			// no channel to the partner: em dashes, and what stands in for one.
			const bool waiting = monitor.show( { coop_link_t::waiting, 0.0f, 0.0f, 0.0f }, 10.0, false ) &&
			                     is( view.m_status, "No partner" ) && is( view.m_ping.m_text, dash ) &&
			                     is( view.m_loss.m_text, dash ) && !view.m_warning;
			const bool local = monitor.show( { coop_link_t::local, 0.0f, 0.0f, 0.0f }, 11.0, false ) &&
			                   is( view.m_status, "Split screen" ) && is( view.m_choke.m_text, dash );

			const hud::connection_reading_t reading = hud::read_connection( { online, 0.1496f, 0.026f, 0.104f } );
			const bool rounded = reading.m_ping == 150 && reading.m_loss == 3 && reading.m_choke == 10;

			if( !( good && same && lagging && held && calm && limits && under && waiting && local && rounded ) )
				std::printf( "good=%d same=%d lagging=%d held=%d calm=%d limits=%d under=%d waiting=%d local=%d "
				             "rounded=%d (%s %s %s %s)\n",
				             good, same, lagging, held, calm, limits, under, waiting, local, rounded, view.m_status,
				             view.m_ping.m_text, view.m_loss.m_text, view.m_choke.m_text );

			return good && same && lagging && held && calm && limits && under && waiting && local && rounded;
		}

		// the editor's preview shows a sample out of coop, and the element is held hidden after.
		bool connection_preview_ok( editor_rig_t& rig, std::size_t index ) {
			hud::Hud&         hud      = rig.m_hud;
			hud::HudRegistry& registry = hud.registry( );

			// the editor's preview: a good sample where nothing is read; out
			// of coop it shows too, saying it is for coop only, and is
			// held hidden again once the editor closes.
			rig.m_state.m_coop_role = coop_role_t::none;
			registry.set_visible( index, true );
			rig.frame( );
			const bool opened = rig.open( );
			const bool sample = opened && std::strcmp( hud.connection( ).m_status, "Coop only" ) == 0 &&
			                    std::strcmp( hud.connection( ).m_ping.m_text, "42" ) == 0 && registry.drawn( index ) &&
			                    rig.m_connection_reads == 5;
			rig.m_editor.done( );
			const bool held = registry.visible( index ) && !registry.drawn( index );

			if( !( sample && held ) )
				std::printf( "  sample=%d held=%d\n", sample, held );

			return sample && held;
		}

		// the connection is never read in single player; in coop it reads every half second and warns on a
		// high ping, until coop ends or it is hidden. the preview shows a sample.
		bool test_connection_element( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::Hud&         hud      = rig.m_hud;
			hud::HudRegistry& registry = hud.registry( );
			const std::size_t index    = rig.find( hud::Hud::connection_id );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "mp_coop_doors" );
			rig.m_state.m_challenge_mode = false;
			rig.settle( );

			// single player: never read, nothing pushed.
			std::uint64_t pushes = hud.pushes( );
			run_frames( rig, 100 );
			const bool single = index < registry.count( ) && registry.visible( index ) && rig.m_connection_reads == 0 &&
			                    hud.pushes( ) == pushes;

			// a coop host with its guest: read on the first frame, then every half second.
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_connection        = { coop_link_t::online, 0.05f, 0.0f, 0.0f };
			pushes                  = hud.pushes( );
			rig.frame( );
			const bool read = rig.m_connection_reads == 1 && hud.pushes( ) == pushes + 1 &&
			                  std::strcmp( hud.connection( ).m_status, "Good" ) == 0 &&
			                  std::strcmp( hud.connection( ).m_ping.m_text, "50" ) == 0;
			run_frames( rig, 25 );
			const bool waits = rig.m_connection_reads == 1;
			run_frames( rig, 10 );
			const bool again = rig.m_connection_reads == 2;

			// the ping climbs: the next reading warns.
			rig.m_connection.m_latency = 0.2f;
			run_frames( rig, 32 );
			const bool warns = rig.m_connection_reads == 3 && hud.connection( ).m_warning &&
			                   hud.connection( ).m_ping_high &&
			                   std::strcmp( hud.connection( ).m_status, "Lagging" ) == 0;

			// split screen: nothing to report, so held hidden (no space left)
			// though still read now and then; a channel again shows it.
			rig.m_connection = { coop_link_t::local, 0.0f, 0.0f, 0.0f };
			run_frames( rig, 32 );
			const bool split = rig.m_connection_reads == 4 && registry.visible( index ) && !registry.drawn( index );
			rig.m_connection = { coop_link_t::online, 0.05f, 0.0f, 0.0f };
			run_frames( rig, 32 );
			const bool online = rig.m_connection_reads == 5 && registry.drawn( index );

			// out of coop, or hidden by the player: not read any more.
			rig.m_state.m_coop_role = coop_role_t::none;
			run_frames( rig, 100 );
			const bool left         = rig.m_connection_reads == 5;
			rig.m_state.m_coop_role = coop_role_t::guest;
			const bool hidden       = registry.set_visible( index, false );
			run_frames( rig, 100 );
			const bool off = hidden && rig.m_connection_reads == 5;

			const bool preview = connection_preview_ok( rig, index );

			if( !( single && read && waits && again && warns && split && online && left && off && preview ) )
				std::printf(
				    "single=%d read=%d waits=%d again=%d warns=%d split=%d online=%d left=%d off=%d preview=%d "
				    "(%u reads, %s)\n",
				    single, read, waits, again, warns, split, online, left, off, preview,
				    static_cast< unsigned >( rig.m_connection_reads ), hud.connection( ).m_status );

			return single && read && waits && again && warns && split && online && left && off && preview;
		}

		// ---- sharing ------------------------------------------------------------

		// what the share tests put on the clipboard, in place of the player's.
		std::string g_clipboard;

		bool fake_copy( const char* text ) {
			g_clipboard = text ? text : "";
			return true;
		}

		bool fake_paste( std::string& text ) {
			text = g_clipboard;
			return !text.empty( );
		}

		// base64 both ways, and the lengths and characters it refuses.
		bool base64_ok( ) {
			std::string bytes;
			const bool  base64 = share::base64_encode( "" ).empty( ) && share::base64_encode( "f" ) == "Zg" &&
			                    share::base64_encode( "fo" ) == "Zm8" && share::base64_encode( "foo" ) == "Zm9v" &&
			                    share::base64_encode( "foob" ) == "Zm9vYg" &&
			                    share::base64_encode( "\xFB\xFF" ) == "-_8" &&
			                    share::base64_decode( "Zm9vYg", bytes ) && bytes == "foob" &&
			                    share::base64_decode( "-_8", bytes ) && bytes == "\xFB\xFF" &&
			                    !share::base64_decode( "Zm9vY", bytes ) && !share::base64_decode( "Zm9v+g", bytes ) &&
			                    bytes.empty( );

			return base64;
		}

		// each refusal is a sentence for the player.
		bool refusals_are_said( ) {
			using share::decode_t;
			using share::kind_t;

			// each refusal is a sentence for the player.
			const bool said =
			    share::refusal( decode_t::newer, kind_t::hud_layout, kind_t::hud_layout ) ==
			        "This HUD layout comes from a newer version of the client. Update the client to import it." &&
			    share::refusal( decode_t::wrong_kind, kind_t::hud_layout, kind_t::trigger_set ) ==
			        "That's a trigger set, not a HUD layout. Import it in the trigger editor." &&
			    share::refusal( decode_t::damaged, kind_t::trigger_set, kind_t::trigger_set ).find( "cut short" ) !=
			        std::string::npos &&
			    share::refusal( decode_t::not_code, kind_t::trigger_set, kind_t::count ) ==
			        "That isn't a trigger set code. Copy the whole code and try again." &&
			    share::refusal( decode_t::ok, kind_t::hud_layout, kind_t::hud_layout ).empty( );

			return said;
		}

		// a share code: base64 as RFC 4648 writes it (URL-safe, no padding),
		// a round trip, and every way a pasted code goes wrong refused with
		// its own sentence, a newer version before anything after it is read.
		bool test_share_code( ) {
			using share::decode_t;
			using share::kind_t;
			const bool base64 = base64_ok( );

			const std::string payload = "Speedrun layout\ntimer 1 top_right -0.025 0.044 size=120\n";
			const std::string code    = share::encode( kind_t::hud_layout, 1, payload );
			std::string       out;
			kind_t            kind{ };
			std::int32_t      version{ };
			const bool        round = code.rfind( "p2sr.hud.1.", 0 ) == 0 &&
			                   code.find_first_of( " \n+/=" ) == std::string::npos &&
			                   share::decode( code, kind_t::hud_layout, 1, out, kind, version ) == decode_t::ok &&
			                   out == payload && kind == kind_t::hud_layout && version == 1;

			// a chat wraps it and puts it in a code block: still the same.
			std::string wrapped = "```\n" + code.substr( 0, 20 ) + "\n  " + code.substr( 20 ) + "\n```";
			const bool  blanks  = share::decode( wrapped, kind_t::hud_layout, 1, out, kind, version ) == decode_t::ok &&
			                    out == payload;

			// cut short, one character changed, the check gone: damaged.
			std::string changed = code;
			changed[ 14 ]       = changed[ 14 ] == 'A' ? 'B' : 'A';
			const bool damaged =
			    share::decode( code.substr( 0, code.size( ) - 12 ), kind_t::hud_layout, 1, out, kind, version ) ==
			        decode_t::damaged &&
			    share::decode( changed, kind_t::hud_layout, 1, out, kind, version ) == decode_t::damaged &&
			    out.empty( ) &&
			    share::decode( code.substr( 0, code.rfind( '.' ) ), kind_t::hud_layout, 1, out, kind, version ) ==
			        decode_t::damaged;

			// a newer client's code is refused by its version, whatever follows.
			const bool newer = share::decode( "p2sr.hud.2.anything at all", kind_t::hud_layout, 1, out, kind,
			                                  version ) == decode_t::newer &&
			                   version == 2 &&
			                   share::decode( share::encode( kind_t::hud_layout, 2, payload ), kind_t::hud_layout, 1,
			                                  out, kind, version ) == decode_t::newer;

			// the other kind, no code at all, nothing.
			const bool other = share::decode( share::encode( kind_t::trigger_set, 1, "{}" ), kind_t::hud_layout, 1, out,
			                                  kind, version ) == decode_t::wrong_kind &&
			                   kind == kind_t::trigger_set &&
			                   share::decode( "hello there", kind_t::hud_layout, 1, out, kind, version ) ==
			                       decode_t::not_code &&
			                   share::decode( "p2sr.splits.1.abc.0", kind_t::hud_layout, 1, out, kind, version ) ==
			                       decode_t::not_code &&
			                   share::decode( " \n\t", kind_t::hud_layout, 1, out, kind, version ) == decode_t::empty;

			const bool said = refusals_are_said( );
			if( !( base64 && round && blanks && damaged && newer && other && said ) )
				std::printf( "base64=%d round=%d blanks=%d damaged=%d newer=%d other=%d said=%d\n", base64, round,
				             blanks, damaged, newer, other, said );

			return base64 && round && blanks && damaged && newer && other && said;
		}

		// shared files: a name made safe for a file, a taken name numbered,
		// and each kind listing only its own files, newest first.
		bool test_share_files( ) {
			TempFolder root{ "share_files" };
			const bool stems = share::file_stem( "My layout: v2/final?" ) == "My layout_ v2_final_" &&
			                   share::file_stem( "  " ) == "Shared" &&
			                   share::file_stem( std::string( 80, 'a' ) ).size( ) == 48 &&
			                   share::file_stem( " Doors (fast) " ) == "Doors (fast)";

			std::string first, second, other;
			const bool  saved =
			    share::save_file( root.path( ), share::kind_t::hud_layout, "Run", "p2sr.hud.1.a.b", first ) &&
			    share::save_file( root.path( ), share::kind_t::hud_layout, "Run", "p2sr.hud.1.c.d", second ) &&
			    share::save_file( root.path( ), share::kind_t::trigger_set, "Doors", "p2sr.triggers.1.e.f", other ) &&
			    ends_with( first, "/Run.p2sr-hud.txt" ) && ends_with( second, "/Run 2.p2sr-hud.txt" ) &&
			    read_text( first ) == "p2sr.hud.1.a.b\n" &&
			    !share::save_file( nullptr, share::kind_t::hud_layout, "Run", "x", other );

			// newest first: Run 2 was written last; make Run older still to be sure.
			std::error_code error;
			std::filesystem::last_write_time( std::filesystem::u8path( first ),
			                                  std::filesystem::last_write_time( std::filesystem::u8path( second ) ) -
			                                      std::chrono::hours{ 1 },
			                                  error );
			const std::vector< share::file_t > hud = share::list_files( root.path( ), share::kind_t::hud_layout, 6 );
			const std::vector< share::file_t > triggers = share::list_files( root.path( ), share::kind_t::trigger_set,
			                                                                 6 );
			const bool listed = hud.size( ) == 2 && hud[ 0 ].m_name == "Run 2" && hud[ 1 ].m_name == "Run" &&
			                    triggers.size( ) == 1 && triggers[ 0 ].m_name == "Doors" &&
			                    share::list_files( root.path( ), share::kind_t::hud_layout, 1 ).size( ) == 1 &&
			                    share::list_files( nullptr, share::kind_t::hud_layout, 6 ).empty( );

			return stems && saved && listed;
		}

		// another client's code: unknown ids left out, practice-only held hidden.
		bool foreign_layout_held( hud::HudRegistry& registry, std::size_t timer, std::size_t chip ) {
			using hud::layout_id_t;

			// a code from a client with a mod this one lacks, which shows a
			// practice-only element in its fullgame layout: the mod's element
			// is left out, the practice-only one stays hidden, the chip as it was.
			std::size_t practice_only = registry.count( );

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				if( registry.element( index )->m_practice_only )
					practice_only = index;
			}

			const hud::placement_t chip_before = registry.placement( chip, layout_id_t::fullgame );
			hud::shared_layout_t   foreign{
                "Theirs", { { "other_mod_panel", "1 top 0 0.1" }, { "timer", "1 top_left 0.1 0.1 size=90" } } };
			if( practice_only < registry.count( ) )
				foreign.m_elements.push_back( { registry.element( practice_only )->m_id, "1 left 0 0" } );

			const hud::shared_import_t mixed = hud::import_layout( registry, layout_id_t::fullgame, foreign );

			const bool held = practice_only < registry.count( ) && mixed.m_unknown == 1 && mixed.m_held == 1 &&
			                  mixed.m_shown == 1 &&
			                  !registry.placement( practice_only, layout_id_t::fullgame ).m_visible &&
			                  hud::same_placement( registry.placement( chip, layout_id_t::fullgame ), chip_before ) &&
			                  registry.values( timer, layout_id_t::fullgame )[ hud::option_size ] == 90;

			return held;
		}

		// a layout exported as a code imports with the same places, visibility and options; unnamed
		// elements stay, unknown ids are left out and practice-only ones stay hidden.
		bool test_hud_share_round_trip( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry&    registry = rig.m_hud.registry( );
			const std::size_t    timer    = rig.find( "timer" );
			const std::size_t    chip     = rig.find( "hud_value_chip" );
			hud::option_values_t larger   = registry.values( timer, layout_id_t::challenge_mode );
			larger[ hud::option_size ]    = 120;
			larger[ hud::option_opacity ] = 80;

			const bool edited = registry.set_placement( timer, layout_id_t::challenge_mode,
			                                            { { hud::anchor_t::bottom_right, -0.03f, -0.07f }, true } ) &&
			                    registry.set_values( timer, layout_id_t::challenge_mode, larger ) &&
			                    registry.set_placement( chip, layout_id_t::challenge_mode,
			                                            { { hud::anchor_t::center, 0.0f, 0.125f }, false } );

			// out through a code, as another player's client reads it.
			const std::string code = share::encode(
			    share::kind_t::hud_layout, hud::share_version,
			    hud::write_shared( hud::share_layout( registry, layout_id_t::challenge_mode, "Tidy CM" ) ) );
			std::string          payload, error;
			share::kind_t        kind{ };
			std::int32_t         version{ };
			hud::shared_layout_t shared;
			const bool read = share::decode( code, share::kind_t::hud_layout, hud::share_version, payload, kind,
			                                 version ) == share::decode_t::ok &&
			                  hud::read_shared( payload, shared, error ) && shared.m_name == "Tidy CM" &&
			                  shared.m_elements.size( ) == registry.count( );

			const hud::shared_import_t result = hud::import_layout( registry, layout_id_t::fullgame, shared );
			bool                       same   = result.m_placed == registry.count( ) && result.m_unknown == 0;

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				same = same &&
				       hud::same_placement( registry.placement( index, layout_id_t::fullgame ),
				                            registry.placement( index, layout_id_t::challenge_mode ) ) &&
				       registry.values( index, layout_id_t::fullgame ) ==
				           registry.values( index, layout_id_t::challenge_mode );
			}

			const bool timer_moved = registry.placement( timer, layout_id_t::fullgame ).m_layout.m_anchor ==
			                             hud::anchor_t::bottom_right &&
			                         registry.values( timer, layout_id_t::fullgame )[ hud::option_size ] == 120;

			const bool held = foreign_layout_held( registry, timer, chip );

			if( !( edited && read && same && timer_moved && held ) )
				std::printf( "edited=%d read=%d (%s) same=%d moved=%d held=%d\n", edited, read, error.c_str( ), same,
				             timer_moved, held );

			return edited && read && same && timer_moved && held;
		}

		// refused with that reason, and nothing read.
		bool payload_refused( const char* payload, const char* reason ) {
			hud::shared_layout_t layout;
			std::string          error;

			return !hud::read_shared( payload, layout, error ) && error.find( reason ) != std::string::npos &&
			       layout.m_elements.empty( );
		}

		// a payload that isn't a layout is refused with the reason, never read in part.
		bool test_hud_share_refused( ) {
			hud::shared_layout_t layout;
			std::string          error;

			const bool bad = payload_refused( "Name only\n", "no elements" ) && payload_refused( "", "no elements" ) &&
			                 payload_refused( "Name\ntimer 1 top_left 0 0\nTimer! 1 top 0 0\n", "line 3" ) &&
			                 payload_refused( "Name\ntimer 1 nowhere 0 0\n", "line 2" ) &&
			                 payload_refused( "Name\ntimer 1 top_left 0 5\n", "line 2" ) &&
			                 payload_refused( "Name\ntimer 1 top_left 0 0\ntimer 0 top 0 0\n", "twice" ) &&
			                 payload_refused( "Name\ntimer\n", "line 2" );
			const bool good = hud::read_shared( "  Spaced name \r\ntimer 1 top_left 0 0 size=120 unknown=3\r\n\r\n",
			                                    layout, error ) &&
			                  layout.m_name == "Spaced name" && layout.m_elements.size( ) == 1 &&
			                  layout.m_elements[ 0 ].m_setting == "1 top_left 0 0 size=120 unknown=3";

			return bad && good;
		}

		// export copies the edited layout's code under a name it needs.
		bool share_export_ok( editor_rig_t& rig ) {
			using hud::layout_id_t;
			share::SharePanel& panel = rig.m_editor.share_panel( );

			// export: the name starts from the layout's, the code goes on the clipboard.
			g_clipboard.clear( );
			rig.m_editor.open_picker( );
			const bool exported = panel.act( "toggle" ) && panel.mode( ) == share::panel_mode_t::exporting &&
			                      !rig.m_editor.picker_open( ) &&
			                      std::strcmp( panel.name( ), "Challenge mode layout" ) == 0 && panel.act( "copy" ) &&
			                      g_clipboard == panel.code( ) && !panel.failed( ) &&
			                      g_clipboard.rfind( "p2sr.hud.1.", 0 ) == 0;
			panel.set_name( " " );
			const bool unnamed = !panel.act( "copy" ) && panel.failed( ) &&
			                     std::strcmp( panel.note( ), "Give it a name first." ) == 0;

			if( !( exported && unnamed ) )
				std::printf( "  exported=%d unnamed=%d\n", exported, unnamed );

			return exported && unnamed;
		}

		// a newer or broken code says why and changes nothing.
		bool share_refuses_bad_codes( editor_rig_t& rig, std::size_t timer, const hud::placement_t& before ) {
			using hud::layout_id_t;
			hud::HudRegistry&  registry = rig.m_hud.registry( );
			share::SharePanel& panel    = rig.m_editor.share_panel( );

			// a newer code and a broken one: said why, nothing changes.
			panel.act( "import" );
			g_clipboard      = "p2sr.hud.9.whatever";
			const bool newer = !panel.act( "paste" ) && panel.failed( ) &&
			                   std::strstr( panel.note( ), "newer version" ) && !panel.ready( );
			g_clipboard = share::encode( share::kind_t::hud_layout, hud::share_version, "Name\ntimer nonsense\n" );
			const bool broken = !panel.act( "paste" ) && panel.failed( ) &&
			                    std::strstr( panel.note( ), "can't be read" ) && !panel.ready( ) &&
			                    hud::same_placement( registry.placement( timer, layout_id_t::challenge_mode ), before );
			const bool keep_none = !panel.act( "keep" );

			if( !( newer && broken && keep_none ) )
				std::printf( "  newer=%d broken=%d keep_none=%d\n", newer, broken, keep_none );

			return newer && broken && keep_none;
		}

		// the Share panel copies the layout's code and previews a pasted one at once; Close puts it back,
		// Import keeps it and Cancel undoes that too. a bad code changes nothing.
		bool test_editor_share( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry&  registry = rig.m_hud.registry( );
			share::SharePanel& panel    = rig.m_editor.share_panel( );
			panel.set_clipboard( fake_copy, fake_paste );
			const std::size_t      timer  = rig.find( "timer" );
			const hud::placement_t before = registry.placement( timer, layout_id_t::challenge_mode );

			const bool exports = share_export_ok( rig );

			// someone else's layout: the timer at the bottom right.
			hud::shared_layout_t theirs = hud::share_layout( registry, layout_id_t::challenge_mode, "Bottom timer" );
			for( hud::shared_element_t& element : theirs.m_elements ) {
				if( element.m_id == "timer" )
					element.m_setting = "1 bottom_right -0.02 -0.05";
			}

			g_clipboard = share::encode( share::kind_t::hud_layout, hud::share_version, hud::write_shared( theirs ) );

			// import: previewed at once, Close puts the timer back.
			panel.act( "import" );
			const bool previewed = panel.act( "paste" ) && panel.ready( ) &&
			                       std::strcmp( panel.name( ), "Bottom timer" ) == 0 &&
			                       registry.placement( timer, layout_id_t::challenge_mode ).m_layout.m_anchor ==
			                           hud::anchor_t::bottom_right &&
			                       std::strstr( panel.summary( ), "Challenge mode layout" );
			rig.m_editor.key( ui_key::escape, false );
			const bool dropped = !panel.showing( ) && rig.m_editor.showing( ) &&
			                     hud::same_placement( registry.placement( timer, layout_id_t::challenge_mode ),
			                                          before );

			const bool strict = share_refuses_bad_codes( rig, timer, before );

			// Import keeps it under the name given; the editor's Cancel puts back both.
			g_clipboard = share::encode( share::kind_t::hud_layout, hud::share_version, hud::write_shared( theirs ) );
			panel.act( "paste" );
			panel.set_name( "Mine now" );
			const bool kept = panel.act( "keep" ) && !panel.showing( ) &&
			                  registry.placement( timer, layout_id_t::challenge_mode ).m_layout.m_anchor ==
			                      hud::anchor_t::bottom_right &&
			                  registry.name( layout_id_t::challenge_mode ) == "Mine now" &&
			                  rig.m_editor.layout_name_text( layout_id_t::challenge_mode ) == "Mine now";
			rig.m_editor.cancel( );

			const bool cancelled = hud::same_placement( registry.placement( timer, layout_id_t::challenge_mode ),
			                                            before ) &&
			                       registry.name( layout_id_t::challenge_mode ).empty( );
			if( !( exports && previewed && dropped && strict && kept && cancelled ) )
				std::printf( "  exports=%d previewed=%d dropped=%d strict=%d kept=%d cancelled=%d note=%s\n", exports,
				             previewed, dropped, strict, kept, cancelled, panel.note( ) );

			g_clipboard.clear( );

			return exports && previewed && dropped && strict && kept && cancelled;
		}

		std::size_t lit_keys( const hud::Hud& hud ) {
			std::size_t lit{ };

			for( std::size_t key = 0; key < hud::Hud::key_count; ++key )
				lit += hud.key( key ) ? 1 : 0;

			return lit;
		}

		// a demo's values are its recording player's, never the viewer's;
		// with the demo UI hidden nothing is pushed, and it all comes back after.
		bool test_demo_playback( ) {
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			player_state_t     recorded{ };
			hud::hud_sources_t sources{ };
			recorded.m_known              = true;
			recorded.m_velocity           = { 300.0f, 0.0f, 0.0f };
			recorded.m_buttons            = button_jump;
			sources.m_ui                  = &ui;
			sources.m_events              = &events;
			sources.m_demo_player_context = &recorded;
			sources.m_demo_player         = []( void* context ) { return *static_cast< player_state_t* >( context ); };

			if( !hud.install( sources ) )
				return false;

			game_state_t state{ };
			state.m_map[ 0 ]          = 'x';
			state.m_demo_playback     = true;
			state.m_player.m_known    = true;
			state.m_player.m_velocity = { 10.0f, 0.0f, 0.0f };
			state.m_player.m_buttons  = button_forward;
			const auto frame          = [ & ] { events.dispatch( frame_event_t{ 0, 1.0f, &state } ); };
			frame( );
			const bool shown = hud.speed( ) == 300 && lit_keys( hud ) == 1;

			hud.registry( ).set_away( true );
			recorded.m_velocity        = { 400.0f, 0.0f, 0.0f };
			const std::uint64_t pushed = hud.pushes( );
			frame( );
			const bool away = hud.pushes( ) == pushed && hud.speed( ) == 300;
			hud.registry( ).set_away( false );
			frame( );
			const bool back = hud.speed( ) == 400 && hud.pushes( ) > pushed;

			// a demo nothing is known of shows nothing of the player here.
			recorded = { };
			frame( );
			frame( );
			const bool unknown = hud.speed( ) == 0 && lit_keys( hud ) == 0;
			hud.remove( );

			return shown && away && back && unknown;
		}

		// the bottom elements are lifted clear of the playback bar only
		// while it shows, tweened both ways from wherever they are; nothing
		// moves until the next tick, and nothing runs once they arrived.
		bool test_playback_lift( ) {
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, nullptr );

			if( !registry.add( { "bottom_chip", "screens/hud/timer.rml", "Bottom chip", 0.4f, 0.9f, true } ) )
				return false;

			const bool still = !registry.lifting( ) && !registry.lifted( ) && registry.lift( ) == 0.0f;
			registry.set_lifted( true );
			registry.set_lifted( true );
			const bool waiting = registry.lifting( ) && registry.lifted( ) && registry.lift( ) == 0.0f;
			registry.tick( 1.0 );
			const bool started = registry.lifting( ) && registry.lift( ) == 0.0f;
			registry.tick( 1.0 + screen_fade_seconds / 2.0 );

			// eased out: past halfway at half the time.
			const float half   = registry.lift( );
			const bool  midway = registry.lifting( ) && half > 0.5f && half < 1.0f;
			registry.tick( 1.0 + screen_fade_seconds );
			const bool up = !registry.lifting( ) && registry.lift( ) == 1.0f;

			// hidden: back down from the top, and turned round midway it goes
			// back from where it is, never jumping.
			registry.set_lifted( false );
			registry.tick( 2.0 );
			registry.tick( 2.0 + screen_fade_seconds / 2.0 );
			const float going = registry.lift( );
			registry.set_lifted( true );
			registry.tick( 2.0 + screen_fade_seconds / 2.0 );
			const bool turned = registry.lifting( ) && registry.lift( ) == going && going > 0.0f && going < 0.5f;
			registry.tick( 3.0 );
			registry.set_lifted( false );
			registry.tick( 3.0 );
			registry.tick( 3.0 + screen_fade_seconds );
			const bool down = !registry.lifting( ) && !registry.lifted( ) && registry.lift( ) == 0.0f;
			registry.remove( );

			return still && waiting && started && midway && up && turned && down;
		}

		constexpr test_t tests[]{
		    { "hud demo playback", test_demo_playback },
		    { "hud playback lift", test_playback_lift },
		    { "jump_tracker", test_jump_tracker },
		    { "movement_format", test_movement_format },
		    { "movement_practice_only", test_movement_practice_only },
		    { "connection_monitor", test_connection_monitor },
		    { "connection_element", test_connection_element },
		    { "watched_demo", test_watched_demo },
		    { "readout_format", test_readout_format },
		    { "readout_options", test_readout_options },
		    { "readout_cost", test_readout_cost },
		    { "readout_eye", test_readout_eye },
		    { "readout_run_mode", test_readout_run_mode },
		    { "readout_preview", test_readout_preview },
		    { "perf_stats", test_perf_stats },
		    { "perf_graph", test_perf_graph },
		    { "perf_options", test_perf_options },
		    { "perf_cost", test_perf_cost },
		    { "perf_preview", test_perf_preview },
		    { "perf_rate_cap", test_perf_rate_cap },
		    { "perf_latency", test_perf_latency },
		    { "perf_latency_source", test_perf_latency_source },
		    { "fit hold", test_fit_hold },
		    { "hold_key", test_hold_key },
		    { "one_command_jump", test_one_command_jump },
		    { "inputs_hold_moved", test_inputs_hold_moved },
		    { "held_keys", test_held_keys },
		    { "hidden_elements_unfed", test_hidden_elements_unfed },
		    { "layout_anchors", test_layout_anchors },
		    { "anchor_resize", test_anchor_resize },
		    { "default_anchors", test_default_anchors },
		    { "layout_choice", test_layout_choice },
		    { "layout_defaults", test_layout_defaults },
		    { "practice out of challenge mode shows no chamber timer", test_practice_out_of_challenge },
		    { "single_layout_migration", test_single_layout_migration },
		    { "layouts_file", test_layouts_file },
		    { "layouts_migration", test_layouts_migration },
		    { "snap", test_snap },
		    { "registry_layout", test_registry_layout },
		    { "editor_closed_cost", test_editor_closed_cost },
		    { "editor_drag", test_editor_drag },
		    { "editor_reset_cancel", test_editor_reset_cancel },
		    { "editor_layouts", test_editor_layouts },
		    { "editor_all_layouts", test_editor_all_layouts },
		    { "picker_list", test_picker_list },
		    { "editor_picker", test_editor_picker },
		    { "editor_bar_rule", test_editor_bar_rule },
		    { "editor_resize_rule", test_editor_resize_rule },
		    { "editor_undo", test_editor_undo },
		    { "editor_resize", test_editor_resize },
		    { "editor_bar", test_editor_bar },
		    { "partner_delta", test_partner_delta },
		    { "partner_delta_hidden", test_partner_delta_hidden },
		    { "route_splits", test_route_splits },
		    { "hud coop checkpoints", test_coop_checkpoints },
		    { "hud split row shown", test_split_row_shown },
		    { "hud pill delta", test_pill_delta },
		    { "hud coop rows compared", test_coop_rows_compared },
		    { "guest_hud", test_guest_hud },
		    { "option_table", test_option_table },
		    { "option_setting", test_option_setting },
		    { "option_values", test_option_values },
		    { "option_layouts", test_option_layouts },
		    { "option_isolation", test_option_isolation },
		    { "option_any_element", test_option_any_element },
		    { "editor_options", test_editor_options },
		    { "editor_frames", test_editor_frames },
		    { "editor_on_screen", test_editor_on_screen },
		    { "editor_drag_direct", test_editor_drag_direct },
		    { "share_code", test_share_code },
		    { "share_files", test_share_files },
		    { "hud_share_round_trip", test_hud_share_round_trip },
		    { "hud_share_refused", test_hud_share_refused },
		    { "editor_share", test_editor_share },
		};
	}

	test_table_t hud_tests( ) noexcept {
		return make_table( tests );
	}
}
