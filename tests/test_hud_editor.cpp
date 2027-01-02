#include "tests.h"

#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "menus/menu_screen.h"
#include "screen_input.h"
#include "ui.h"
#include "hud_test_support.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

namespace p2sr::tests {
	namespace {
		bool on_screen( const hud::box_t& box ) {
			return box.m_x >= -0.01f && box.m_y >= -0.01f && box.m_x + box.m_width <= 1600.01f &&
			       box.m_y + box.m_height <= 900.01f;
		}

		// the editor costs nothing closed: it has no frames, and what the UI measures never reaches it. open, it follows
		// every frame and shows sample values; closed again, nothing.
		bool test_editor_closed_cost( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			rig.settle( );
			const std::size_t chip   = rig.find( "hud_value_chip" );
			const bool        closed = rig.m_editor.item_count( ) == 0 && !rig.m_editor.showing( ) && !rig.preview( );

			const bool opened = rig.open( ) && rig.m_editor.showing( ) &&
			                    rig.m_ui.showing( hud::HudEditor::screen_id ) && rig.preview( );
			rig.frame( );
			const bool sample = split_rows( ).count( ) == 3;

			// a frame for each element shown, as large as the UI draws it now.
			const float width = rig.box( chip ).m_width;
			rig.m_held_scale  = 1.5f;
			rig.settle( );
			const bool measuring = near_to( rig.box( chip ).m_width, width * 1.5f ) &&
			                       rig.m_editor.item_count( ) == rig.shown_count( ) &&
			                       rig.shown_count( ) == editor_rig_t::shown_by_default;

			rig.m_editor.done( );
			rig.m_held_scale = 2.0f;
			rig.settle( );

			const bool quiet = near_to( rig.box( chip ).m_width, width * 1.5f ) && !rig.preview( ) &&
			                   !rig.m_editor.showing( ) && !rig.m_ui.showing( hud::HudEditor::screen_id );

			if( !( closed && opened && sample && measuring && quiet ) )
				std::printf( "  closed=%d opened=%d sample=%d measuring=%d quiet=%d\n", closed, opened, sample, measuring,
				             quiet );

			return closed && opened && sample && measuring && quiet;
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
			const bool grabbed = rig.dragging( ) && rig.selected( ) == static_cast< std::int32_t >( chip );
			editor.move( 1600.0f - 5.0f - 120.0f, 400.0f, false );
			const hud::box_t snapped = rig.box( chip );
			const bool       snap    = near_to( snapped.m_x + snapped.m_width, 1600.0f ) && rig.guides( ).count( ) >= 1 &&
			                  rig.guides( )[ 0 ].m_vertical && near_to( rig.guides( )[ 0 ].m_position, 1600.0f );

			// with Alt, 5 px short stays 5 px short; past the edge stays on screen.
			editor.move( 1600.0f - 5.0f - 120.0f, 400.0f, true );
			const bool free = near_to( rig.box( chip ).m_x + 240.0f, 1595.0f ) && rig.guides( ).count( ) == 0;
			editor.move( 2400.0f, -300.0f, true );
			const bool inside = near_to( rig.box( chip ).m_x, 1360.0f ) && near_to( rig.box( chip ).m_y, 0.0f );

			// dropped at the top right: saved anchored there, the right edge on the screen's.
			editor.release( 2400.0f, -300.0f, true );
			const hud::layout_t saved   = rig.m_hud.registry( ).layout( chip );
			const bool          dropped = !rig.dragging( ) && rig.guides( ).count( ) == 0 &&
			                     saved.m_anchor == hud::anchor_t::top_right && near_to( saved.m_x, 0.0f, 0.0001f ) &&
			                     near_to( saved.m_y, 0.0f, 0.0001f ) &&
			                     std::strncmp( stored_text( rig.m_hud.registry( ), "cm", "hud_value_chip" ).c_str( ),
			                                   "1 top_right ", 12 ) == 0;

			// arrows: 1 px, 10 with Shift; clamped at the edge.
			editor.key( ui_key::left, false );
			editor.key( ui_key::down, true );
			const hud::box_t nudged = rig.box( chip );
			editor.key( ui_key::right, true );
			const bool nudge = near_to( nudged.m_x, 1359.0f ) && near_to( nudged.m_y, 10.0f ) &&
			                   near_to( rig.box( chip ).m_x, 1360.0f );

			// a click on nothing selects nothing and drags nothing.
			editor.press( 800.0f, 450.0f );
			const bool empty = rig.selected( ) == -1 && !rig.dragging( );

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
			const bool listed = !rig.item( rig.find( "attempt" ) ) && rig.item( chip ) &&
			                    rig.item( chip )->m_measured;
			rig.m_editor.select( static_cast< std::int32_t >( rig.find( "attempt" ) ) );
			const bool unselected = rig.selected( ) == -1;

			// drag the chip so its left edge lands 4 px off the speed element's.
			const hud::box_t target = rig.box( speed );
			const hud::box_t held   = rig.box( chip );
			rig.m_editor.press( held.m_x + 10.0f, held.m_y + 10.0f );
			rig.m_editor.move( target.m_x + 4.0f + 10.0f, 500.0f, false );
			bool guide = false;

			for( std::size_t index = 0; index < rig.guides( ).count( ); ++index )
				guide = guide || ( rig.guides( )[ index ].m_vertical &&
				                   near_to( rig.guides( )[ index ].m_position, target.m_x ) );

			const bool aligned = near_to( rig.box( chip ).m_x, target.m_x ) && guide;
			rig.m_editor.release( target.m_x + 4.0f + 10.0f, 500.0f, false );

			// Reset puts the selected element back.
			rig.m_editor.reset_selected( );
			const bool reset = registry.layout( chip ).m_anchor == hud::anchor_t::top_left &&
			                   near_to( registry.layout( chip ).m_x, 0.4f );

			// move the timer, remove it (Delete), then Cancel: as it was, hidden attempt included.
			rig.m_editor.select( static_cast< std::int32_t >( timer ) );
			rig.m_editor.key( ui_key::down, true );
			rig.m_editor.key( ui_key::del, false );
			const bool moved = !near_to( registry.layout( timer ).m_y, before.m_y, 0.0001f ) &&
			                   !registry.visible( timer ) && rig.selected( ) == -1 &&
			                   !rig.item( timer )->m_shown;
			rig.m_editor.cancel( );
			const hud::layout_t after     = registry.layout( timer );
			const bool          cancelled = !rig.m_editor.showing( ) &&
			                       after.m_anchor == before.m_anchor && near_to( after.m_x, before.m_x, 0.0001f ) &&
			                       near_to( after.m_y, before.m_y, 0.0001f ) && registry.visible( timer ) &&
			                       !registry.visible( rig.find( "attempt" ) );

			// Reset all, then Enter keeps it.
			registry.set_layout( timer, { hud::anchor_t::bottom_right, -0.1f, -0.1f } );
			const bool again = rig.open( );
			rig.m_editor.reset_all( );
			rig.m_editor.key( ui_key::enter, false );
			const bool all = again && registry.layout( timer ).m_anchor == hud::anchor_t::top_left &&
			                 near_to( registry.layout( timer ).m_x, 0.025f ) &&
			                 !registry.visible( rig.find( "attempt" ) ) && !rig.m_editor.showing( );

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
			                  !near_to( registry.placement( chip, layout_id_t::fullgame ).m_layout.m_x, 0.4f, 0.0001f );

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
			const bool hidden_there = !rig.item( timer )->m_shown;
			const bool added        = editor.set_shown( timer, true ) &&
			                   rig.selected( ) == static_cast< std::int32_t >( timer );
			rig.frame( );
			editor.key( ui_key::down, true );
			const hud::placement_t full   = registry.placement( timer, layout_id_t::fullgame );
			const hud::placement_t cm     = registry.placement( timer, layout_id_t::challenge_mode );
			const bool             edited = hidden_there && added && full.m_visible &&
			                    !near_to( full.m_layout.m_y, 0.044f, 0.0001f ) && cm.m_visible &&
			                    near_to( cm.m_layout.m_y, 0.044f, 0.0001f ) &&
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

			const bool moved = !hud::same_placement( cm, cm_before ) && hud::same_placement( full, cm ) &&
			                   practice.m_layout.m_anchor == cm.m_layout.m_anchor &&
			                   near_to( practice.m_layout.m_x, cm.m_layout.m_x, 0.0001f ) &&
			                   near_to( practice.m_layout.m_y, cm.m_layout.m_y, 0.0001f ) && !practice.m_visible;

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
		bool reset_copy_cancel( editor_rig_t& rig, std::size_t chip, const hud::placement_t& cm_before ) {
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
			// practice-only ones hidden elsewhere.
			const bool copied = editor.copy_to_all( );
			bool       same   = copied;

			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				for( const layout_id_t other : { layout_id_t::challenge_mode, layout_id_t::fullgame } ) {
					hud::placement_t expected = registry.placement( index, layout_id_t::practice );

					if( registry.element( index )->m_practice_only )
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
			const std::size_t practice_only = rig.find( "strafe_sync" );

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
			const bool rest     = reset_copy_cancel( rig, chip, cm_before );
			const bool reopened = rig.open( ) && !editor.all_layouts( );

			if( !( off_at_open && edits && rest && reopened ) )
				std::printf( "  off=%d edits=%d rest=%d reopened=%d\n", off_at_open, edits, rest, reopened );

			editor.cancel( );

			return off_at_open && edits && rest && reopened;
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
			const bool mod = rig.editor_shows( "options_shown" ) && rig.m_editor.option_count( ) == hud::common_option_count;

			rig.m_editor.select( static_cast< std::int32_t >( timer ) );
			const hud::option_table_t table = registry.options( timer );

			const bool listed = rig.editor_shows( "options_shown" ) && rig.m_editor.option_count( ) == table.count( ) &&
			                    std::strcmp( rig.options( )[ 0 ].m_heading, "Look" ) == 0 &&
			                    std::strcmp( rig.options( )[ 0 ].m_value, "100%" ) == 0 &&
			                    std::strcmp( rig.options( )[ hud::common_option_count ].m_heading,
			                                 "Content" ) == 0;

			rig.m_editor.step_option( hud::option_size, 1 );
			rig.m_editor.step_option( hud::option_size, 1 );
			const std::size_t decimals = table.find( "decimals" );
			rig.m_editor.pick_option( decimals, 0 );
			rig.m_editor.step_option( table.find( "pace" ), 1 );
			rig.settle( );
			const bool stepped = registry.values( timer )[ hud::option_size ] == 120 &&
			                     near_to( rig.box( timer ).m_width, 288.0f ) &&
			                     registry.values( timer )[ decimals ] == 0 &&
			                     registry.values( timer )[ table.find( "pace" ) ] == 0 &&
			                     std::strcmp( rig.options( )[ hud::option_size ].m_value, "120%" ) == 0;

			// an option pressed is marked focused, so the panel scrolls it into
			// view; another selection clears it and moves the serial,
			// which scrolls the panel back to its top.
			const auto        serial = [] { return shown( hud::HudEditor::model_name, "options_serial" ); };
			const std::string before = serial( );
			rig.m_editor.focus_option( table.count( ) - 1 );
			const bool focused = rig.options( )[ table.count( ) - 1 ].m_focused &&
			                     !rig.options( )[ 0 ].m_focused && serial( ) == before;
			rig.m_editor.select( -1 );
			const bool cleared = serial( ) != before;
			rig.m_editor.select( static_cast< std::int32_t >( timer ) );
			const bool unfocused = !rig.options( )[ table.count( ) - 1 ].m_focused;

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
			const bool       chips = same_box( small, rig.measured( status ) ) && rig.editor_shows( "bar_bottom" );
			rig.m_held_scale       = 1.0f;

			for( int step = 0; step < 5; ++step )
				rig.m_editor.step_option( hud::option_size, 1 );

			const hud::box_t start = rig.box( status );
			rig.frame( );
			const hud::box_t between = rig.box( status );
			const hud::box_t end     = rig.measured( status );
			rig.m_held_scale         = 0.0f;
			rig.settle( );
			const bool grown = same_box( start, small ) && between.m_width > small.m_width &&
			                   between.m_width < end.m_width &&
			                   near_to( between.m_x + between.m_width, end.m_x + end.m_width ) &&
			                   near_to( between.m_y, end.m_y ) && same_box( rig.box( status ), end ) &&
			                   near_to( end.m_width, 360.0f ) && rig.editor_shows( "bar_bottom" );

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
			const bool       drop    = near_to( dropped.m_x, 1240.0f ) && near_to( dropped.m_y, 750.0f ) &&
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
			                  near_to( grown.m_x + grown.m_width, 1600.0f ) && near_to( grown.m_width, 480.0f ) &&
			                  near_to( grown.m_y, 360.0f ) && same_box( grown, rig.measured( chip ) );

			// shrunk again it stays where it was moved to.
			editor.step_option( hud::option_size, -1 );
			rig.settle( );
			const bool shrunk = near_to( rig.box( chip ).m_x, grown.m_x ) && near_to( rig.box( chip ).m_width, 456.0f );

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

			// the UI drew it larger by now, and its frame still tweens there.
			rig.measure( );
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

		// the main menu makes room for the editor, and comes back after Done and after Cancel.
		bool test_editor_covered_screens( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			rig.m_ui.open( menu::MenuScreen::screen_id );

			const bool opened = rig.m_editor.edit_layout( ) && !rig.m_ui.showing( menu::MenuScreen::screen_id );
			rig.m_editor.done( );
			const bool after_done = !rig.m_editor.showing( ) && rig.m_ui.showing( menu::MenuScreen::screen_id );

			const bool again = rig.m_editor.edit_layout( ) && !rig.m_ui.showing( menu::MenuScreen::screen_id );
			rig.m_editor.cancel( );
			const bool after_cancel = !rig.m_editor.showing( ) && rig.m_ui.showing( menu::MenuScreen::screen_id );

			return opened && after_done && again && after_cancel;
		}

		// where the HUD couldn't start there is nothing to edit: the editor says so, and the main menu stays.
		bool test_editor_without_hud( ) {
			TestClient client;  // it has no display
			Ui&        ui = client.ui( );

			client.start< hud::Hud, hud::HudEditor >( );
			ui.open( menu::MenuScreen::screen_id );

			hud::HudEditor& editor = client.get< hud::HudEditor >( );
			const bool      opened = editor.edit_layout( );

			return !client.get< hud::Hud >( ).works( ) && !opened && !editor.showing( ) &&
			       !ui.showing( hud::HudEditor::screen_id ) && ui.showing( menu::MenuScreen::screen_id );
		}

		constexpr test_t tests[]{
		    { "editor_closed_cost", test_editor_closed_cost },
		    { "editor_drag", test_editor_drag },
		    { "editor_reset_cancel", test_editor_reset_cancel },
		    { "editor_layouts", test_editor_layouts },
		    { "editor_all_layouts", test_editor_all_layouts },
		    { "editor_options", test_editor_options },
		    { "editor_frames", test_editor_frames },
		    { "editor_on_screen", test_editor_on_screen },
		    { "editor_drag_direct", test_editor_drag_direct },
		    { "editor_covered_screens", test_editor_covered_screens },
		    { "editor_without_hud", test_editor_without_hud },
		};
	}

	const add_tests_t add{ tests };
}
