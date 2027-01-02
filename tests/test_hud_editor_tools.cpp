#include "tests.h"

#include "abi.h"
#include "engine/engine_vgui.h"
#include "fake_object.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_picker.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"
#include "private_member.h"
#include "screen_input.h"
#include "hud_test_support.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the elements that are on, as the groups' headings count them ("5 of 37").
		std::size_t listed_on( hud::ElementPicker picker ) {
			std::map< std::string, int > groups;

			for( std::size_t line = 0; line < picker.line_count( ); ++line ) {
				picker.scroll_to( line );
				const hud::picker_row_t& top = picker.rows( )[ 0 ];

				if( top.m_heading )
					groups[ top.m_label ] = std::atoi( top.m_count );
			}

			std::size_t on{ };

			for( const auto& [ label, count ] : groups )
				on += static_cast< std::size_t >( count );

			return on;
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
			const bool grouped = picker.count( ) == 150 && listed_on( picker ) == 5 && picker.line_count( ) == 154 &&
			                     *picker.row_count( ) == hud::ElementPicker::shown_rows && rows[ 0 ].m_heading &&
			                     std::strcmp( rows[ 0 ].m_label, hud::client_source ) == 0 &&
			                     std::strcmp( rows[ 0 ].m_count, "5 of 37" ) == 0 && !rows[ 1 ].m_heading &&
			                     std::strcmp( rows[ 1 ].m_label, "Element 853" ) == 0 &&
			                     std::strcmp( rows[ 2 ].m_label, "Element 857" ) == 0;

			// the mods after it by name, ignoring case: alpha, Mid, Zeta.
			picker.scroll_to( 38 );
			const bool second = rows[ 0 ].m_heading && std::strcmp( rows[ 0 ].m_label, "alpha hud" ) == 0 &&
			                    std::strcmp( rows[ 0 ].m_count, "0 of 38" ) == 0;
			picker.scroll( 1000 );
			const bool end = picker.first( ) == 154 - hud::ElementPicker::shown_rows &&
			                 !rows[ hud::ElementPicker::shown_rows - 1 ].m_heading && picker.scrolls( ) &&
			                 near_to( picker.thumb_top( ) + picker.thumb_size( ), 100.0f, 0.01f );
			picker.scroll( -2000 );
			const bool top = picker.first( ) == 0 && near_to( picker.thumb_top( ), 0.0f );

			// turned on: its row and its heading show it.
			const auto element = static_cast< std::size_t >( rows[ 1 ].m_element );
			const bool on      = !rows[ 1 ].m_on && picker.set_on( element, true ) && rows[ 1 ].m_on &&
			                std::strcmp( rows[ 0 ].m_count, "6 of 37" ) == 0 && listed_on( picker ) == 6 &&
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
		bool picker_keys_work( editor_rig_t& rig, std::size_t fake ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;

			// with the picker open the selected element still nudges and takes its options.
			const hud::layout_t before = registry.layout( fake );
			editor.key( ui_key::right, false );
			const bool nudged = rig.editor_shows( "picker_shown" ) &&
			                    !hud::same_placement( { registry.layout( fake ), true }, { before, true } ) &&
			                    rig.editor_shows( "options_shown" );
			const std::int32_t opacity = registry.values( fake )[ hud::option_opacity ];
			editor.step_option( hud::option_opacity, -1.0 );
			const bool edited = rig.editor_shows( "picker_shown" ) && registry.values( fake )[ hud::option_opacity ] != opacity;

			// while the search has the focus the keys are its own: no nudge, no hiding the bar, no removing.
			editor.set_searching( true );
			const hud::layout_t place = registry.layout( fake );
			editor.key( ui_key::right, true );
			editor.key( ui_key::a + ( 'h' - 'a' ), false );
			editor.key( ui_key::del, false );
			const bool typed = hud::same_placement( { registry.layout( fake ), true }, { place, true } ) &&
			                   !rig.editor_shows( "bar_hidden" ) && registry.visible( fake ) && editor.showing( );

			// Escape closes the picker first, with the search focused or not, then the editor would go.
			editor.key( ui_key::escape, false );
			const bool closed = !rig.editor_shows( "picker_shown" ) && editor.showing( ) && rig.editor_shows( "options_shown" );
			editor.open_picker( );
			editor.key( ui_key::escape, false );
			const bool closed_again = !rig.editor_shows( "picker_shown" ) && editor.showing( );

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

			const hud::ElementPicker& picker = rig.picker( );

			// Remove: hidden again, its frame fading out, off in the picker.
			editor.remove_selected( );
			editor.open_picker( );
			editor.search( "fake 50" );
			const bool removed = !registry.visible( fake ) && rig.selected( ) == -1 &&
			                     !rig.item( fake )->m_shown && !picker.rows( )[ 1 ].m_on &&
			                     std::strncmp( stored_text( rig.m_hud.registry( ), "cm", "fake_50" ).c_str( ), "0 ",
			                                   2 ) == 0;

			// another layout: the picker shows its elements.
			editor.pick_layout( layout_id_t::fullgame );
			editor.search( "" );
			const bool other = listed_on( picker ) == rig.shown_count( ) && !registry.visible( rig.find( "timer" ) );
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
			const bool        framed   = rig.shown_count( ) == editor_rig_t::shown_by_default + 3 &&
			                    editor.item_count( ) == rig.shown_count( ) && !rig.item( rig.find( "fake_50" ) );

			// every element listed but the four practice-only ones, the shown
			// ones on; closed, nothing of it bound.
			editor.open_picker( );
			const hud::ElementPicker& picker   = rig.picker( );
			const std::size_t         listable = elements - 4;
			const bool                listed   = rig.editor_shows( "picker_shown" ) && picker.count( ) == listable &&
			                    listed_on( picker ) == rig.shown_count( ) && picker.line_count( ) == listable + 3 &&
			                    picker.scrolls( );

			// found and turned on: a frame, selected, saved in the CM layout only.
			editor.search( "fake 50" );
			const hud::picker_row_t* rows  = picker.rows( );
			const bool               found = *picker.row_count( ) == 2 && rows[ 0 ].m_heading &&
			                   std::strcmp( rows[ 0 ].m_label, "Even mod" ) == 0 && !rows[ 1 ].m_on;
			const auto fake = static_cast< std::size_t >( rows[ 1 ].m_element );
			const bool added =
			    editor.set_shown( fake, true ) && rows[ 1 ].m_on && registry.visible( fake ) &&
			    rig.selected( ) == static_cast< std::int32_t >( fake ) && rig.item( fake ) &&
			    rig.item( fake )->m_shown && !registry.placement( fake, layout_id_t::fullgame ).m_visible &&
			    std::strncmp( stored_text( rig.m_hud.registry( ), "cm", "fake_50" ).c_str( ), "1 ", 2 ) == 0 &&
			    rig.editor_shows( "options_shown" );
			rig.frame( );
			const bool measured = rig.item( fake )->m_measured;

			const bool keys = picker_keys_work( rig, fake );

			const bool removes = picker_removes( rig, fake );

			const bool passed = framed && listed && found && added && measured && keys && removes;
			if( !passed )
				std::printf( "  framed=%d listed=%d found=%d added=%d measured=%d keys=%d removes=%d\n", framed, listed,
				             found, added, measured, keys, removes );

			return passed;
		}

		// the info bar moves to the top when an element reaches into its strip at the bottom (103 dp, 159 on
		// screens up to 1580 dp wide); with nothing selected it takes the edge the elements cover less.
		bool test_editor_bar_rule( ) {
			const bool low = !hud::editor_bar_bottom( { 640.0f, 980.0f, 240.0f, 100.0f }, 1920.0f, 1080.0f ) &&
			                 !hud::editor_bar_bottom( { 0.0f, 930.0f, 50.0f, 50.0f }, 1920.0f, 1080.0f );
			const bool above = hud::editor_bar_bottom( { 640.0f, 870.0f, 240.0f, 100.0f }, 1920.0f, 1080.0f ) &&
			                   hud::editor_bar_bottom( { 640.0f, 0.0f, 240.0f, 100.0f }, 1920.0f, 1080.0f );
			const bool tall   = hud::editor_bar_bottom( { 0.0f, 0.0f, 240.0f, 1080.0f }, 1920.0f, 1080.0f );
			const bool none   = hud::editor_bar_bottom( { }, 1920.0f, 1080.0f );
			const bool scaled = !hud::editor_bar_bottom( { 0.0f, 1910.0f, 50.0f, 50.0f }, 3840.0f, 2160.0f ) &&
			                    hud::editor_bar_bottom( { 0.0f, 1890.0f, 50.0f, 50.0f }, 3840.0f, 2160.0f );
			const bool wrapped = near_to( hud::editor_bar_strip( 1920.0f, 1080.0f ), 103.0f ) &&
			                     near_to( hud::editor_bar_strip( 1440.0f, 1080.0f ), 159.0f ) &&
			                     !hud::editor_bar_bottom( { 0.0f, 890.0f, 50.0f, 50.0f }, 1440.0f, 1080.0f ) &&
			                     hud::editor_bar_bottom( { 0.0f, 890.0f, 50.0f, 50.0f }, 1920.0f, 1080.0f );

			// nothing selected: a timer and chips at the top keep it at the
			// bottom; an element at the bottom covering more sends it to the top.
			const hud::box_t defaults[]{ { 40.0f, 40.0f, 320.0f, 260.0f },
			                             { 1300.0f, 40.0f, 260.0f, 36.0f },
			                             { 600.0f, 800.0f, 200.0f, 60.0f } };
			const hud::box_t bottom_heavy[]{ { 40.0f, 40.0f, 100.0f, 30.0f }, { 400.0f, 820.0f, 800.0f, 80.0f } };
			const bool       start = hud::editor_bar_bottom( defaults, 3, 1600.0f, 900.0f ) &&
			                   !hud::editor_bar_bottom( bottom_heavy, 2, 1600.0f, 900.0f ) &&
			                   hud::editor_bar_bottom( nullptr, 0, 1600.0f, 900.0f );

			return low && above && tall && none && scaled && wrapped && start;
		}

		// resizing keeps the corner and the shape, follows the farther edge, snaps to targets with a guide
		// (not with Alt) and stays within the size range and the screen; one that sticks out may keep its size.
		bool test_editor_resize_rule( ) {
			const hud::box_t box{ 100.0f, 100.0f, 200.0f, 100.0f };
			const bool       hit = hud::editor_handle_hit( box, 300.0f, 200.0f, 18.0f ) &&
			                 hud::editor_handle_hit( box, 306.0f, 194.0f, 18.0f ) &&
			                 !hud::editor_handle_hit( box, 280.0f, 200.0f, 18.0f ) &&
			                 !hud::editor_handle_hit( { }, 0.0f, 0.0f, 18.0f );

			// free: the farther edge follows, the shape stays.
			const hud::snap_t free     = hud::snap_resize( box, 400.0f, 220.0f, 0.5f, 2.0f, { nullptr, 0, 1600.0f, 900.0f, 0.0f, 0.0f } );
			const bool        followed = near_to( free.m_box.m_x, 100.0f ) && near_to( free.m_box.m_y, 100.0f ) &&
			                      near_to( free.m_box.m_width, 300.0f ) && near_to( free.m_box.m_height, 150.0f ) &&
			                      free.m_guide_count == 0;

			// the right edge 4 px short of another box's left edge: onto it, with a guide.
			const hud::box_t  other{ 500.0f, 600.0f, 100.0f, 100.0f };
			const hud::snap_t snapped = hud::snap_resize( box, 496.0f, 150.0f, 0.5f, 2.0f, { &other, 1, 1600.0f, 900.0f, 40.0f, 8.0f } );
			bool              guide   = false;

			for( std::size_t index = 0; index < snapped.m_guide_count; ++index )
				guide = guide || ( snapped.m_guides[ index ].m_vertical &&
				                   near_to( snapped.m_guides[ index ].m_position, 500.0f ) );

			const bool onto = near_to( snapped.m_box.m_width, 400.0f ) && near_to( snapped.m_box.m_height, 200.0f ) && guide;

			// within the range and the screen.
			const bool least =
			    near_to( hud::snap_resize( box, 110.0f, 105.0f, 0.5f, 2.0f, { nullptr, 0, 1600.0f, 900.0f, 0.0f, 0.0f } )
			                 .m_box.m_width,
			             100.0f );
			const bool most =
			    near_to( hud::snap_resize( box, 1500.0f, 105.0f, 0.5f, 2.0f, { nullptr, 0, 1600.0f, 900.0f, 0.0f, 0.0f } )
			                 .m_box.m_width,
			             400.0f );
			const bool inside =
			    near_to( hud::snap_resize( box, 1500.0f, 105.0f, 0.5f, 20.0f, { nullptr, 0, 1000.0f, 900.0f, 0.0f, 0.0f } )
			                 .m_box.m_width,
			             900.0f );
			const bool past =
			    near_to( hud::snap_resize( box, 300.0f, 200.0f, 0.5f, 2.0f, { nullptr, 0, 290.0f, 900.0f, 0.0f, 0.0f } )
			                 .m_box.m_width,
			             200.0f );

			return hit && followed && onto && least && most && inside && past;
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
			const bool back    = editor.undo( ) && registry.visible( chip ) && rig.selected( ) == selected &&
			                  !editor.can_undo( );

			// Reset after a nudge, undone with Ctrl+Z.
			rig.frame( );
			editor.key( ui_key::right, true );
			const hud::layout_t moved = registry.layout( chip );
			editor.reset_selected( );
			const bool reset = !near_to( registry.layout( chip ).m_x, moved.m_x, 0.0001f );
			editor.key( ui_key::z, false, true );
			const bool unreset = near_to( registry.layout( chip ).m_x, moved.m_x, 0.0001f ) &&
			                     rig.selected( ) == selected;

			// Reset layout, then Copy to all layouts: undone in turn.
			editor.reset_all( );
			editor.copy_to_all( );
			const bool copied   = registry.placement( chip, layout_id_t::practice ).m_visible;
			const bool uncopied = editor.undo( ) &&
			                      hud::same_placement( registry.placement( chip, layout_id_t::practice ), practice ) &&
			                      !near_to( registry.layout( chip ).m_x, moved.m_x, 0.0001f );
			const bool unreset_all = editor.undo( ) && near_to( registry.layout( chip ).m_x, moved.m_x, 0.0001f );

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

		// one Undo puts every layout back as it was, and there is nothing more to undo.
		bool one_step( editor_rig_t& rig, const std::string& before ) {
			const bool undone = rig.m_editor.undo( );
			rig.settle( );

			return undone && layouts_text( rig.m_hud.registry( ) ) == before && !rig.m_editor.can_undo( );
		}

		// nothing changed, and there is nothing to undo.
		bool no_step( editor_rig_t& rig, const std::string& before ) {
			return !rig.m_editor.can_undo( ) && layouts_text( rig.m_hud.registry( ) ) == before;
		}

		void drag( editor_rig_t& rig, float x, float y, float to_x, float to_y ) {
			rig.m_editor.press( x, y );
			rig.m_editor.move( to_x, to_y, true );
			rig.measure( );
			rig.m_editor.release( to_x, to_y, true );
		}

		// a drag and a resize whose release never came, as outside the window: the next click leaves the element as it is
		// held, and that is one step.
		bool unheard_is_a_step( editor_rig_t& rig, std::size_t chip, const std::string& before ) {
			hud::HudEditor&  editor = rig.m_editor;
			const hud::box_t box    = rig.box( chip );
			bool             ended  = true;

			// by its middle, then by its handle.
			for( const float part : { 0.5f, 1.0f } ) {
				const float x = box.m_x + box.m_width * part;
				const float y = box.m_y + box.m_height * part;
				editor.press( x, y );
				editor.move( x + 120.0f, y + 90.0f, false );
				rig.measure( );
				const hud::box_t held = rig.box( chip );
				drag( rig, x + 120.0f, y + 90.0f, x + 120.0f, y + 90.0f );
				ended = ended && !same_box( held, box ) && same_box( rig.box( chip ), held ) && one_step( rig, before );
			}

			return ended;
		}

		// a mod's element that joins while the editor is open comes back after a Remove, like any other.
		bool joined_is_a_step( editor_rig_t& rig ) {
			rig.m_hud.registry( ).add( { "late_chip", "/mods/late/chip.rml", "Late chip", 0.6f, 0.3f, true } );
			rig.frame( );
			const std::string before = layouts_text( rig.m_hud.registry( ) );

			return rig.m_editor.set_shown( rig.find( "late_chip" ), false ) && one_step( rig, before );
		}

		// each kind of change is one step for Undo: a drag, a resize, arrow presses in a row, one option's presses in a
		// row and an element shown.
		bool test_editor_undo_steps( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::size_t chip     = rig.find( "hud_value_chip" );
			const std::string before   = layouts_text( registry );
			const hud::box_t  box      = rig.box( chip );

			drag( rig, box.m_x + 10.0f, box.m_y + 10.0f, 300.0f, 400.0f );
			const bool dragged = one_step( rig, before );

			drag( rig, box.m_x + box.m_width, box.m_y + box.m_height, box.m_x + box.m_width * 1.5f, box.m_y + 10.0f );
			const bool resized = registry.values( chip )[ hud::option_size ] == 150 && one_step( rig, before );

			for( int press = 0; press < 5; ++press )
				editor.key( ui_key::right, false );

			const bool nudged = near_to( rig.box( chip ).m_x, box.m_x + 5.0f ) && one_step( rig, before );

			for( int press = 0; press < 3; ++press )
				editor.step_option( hud::option_opacity, -1.0 );

			const bool option = registry.values( chip )[ hud::option_opacity ] == 70 && one_step( rig, before );

			const std::size_t speed   = rig.find( "speed" );
			const bool        shown   = editor.set_shown( speed, true ) && one_step( rig, before );
			const bool        unheard = unheard_is_a_step( rig, chip, before );
			const bool        joined  = joined_is_a_step( rig );
			editor.cancel( );

			if( !( dragged && resized && nudged && option && shown && unheard && joined ) )
				std::printf( "  dragged=%d resized=%d nudged=%d option=%d shown=%d unheard=%d joined=%d\n", dragged, resized,
				             nudged, option, shown, unheard, joined );

			return dragged && resized && nudged && option && shown && unheard && joined;
		}

		// nudges go on as one step only in the same layout, and not once every layout is edited.
		bool layouts_are_steps( editor_rig_t& rig, const std::string& before ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			editor.select( static_cast< std::int32_t >( rig.find( "hud_value_chip" ) ) );
			editor.key( ui_key::right, false );
			const std::string first = layouts_text( registry );

			editor.pick_layout( hud::layout_id_t::practice );
			editor.key( ui_key::right, false );
			const std::string second = layouts_text( registry );

			editor.set_all_layouts( true );
			editor.key( ui_key::right, false );
			editor.set_all_layouts( false );
			const bool undone = editor.undo( ) && layouts_text( registry ) == second && editor.undo( ) &&
			                    layouts_text( registry ) == first;
			editor.pick_layout( hud::layout_id_t::challenge_mode );

			return undone && one_step( rig, before );
		}

		// Undo takes back the last change only: a move after a Remove, one option after another, a nudge after another
		// element's or another layout's; and only the last max_undo of them.
		bool test_editor_undo_last( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const auto        chip     = static_cast< std::int32_t >( rig.find( "hud_value_chip" ) );
			const auto        timer    = static_cast< std::int32_t >( rig.find( "timer" ) );
			const std::string opened   = layouts_text( registry );

			// Remove the timer, then drag the chip.
			editor.select( timer );
			editor.remove_selected( );
			const std::string removed = layouts_text( registry );
			const hud::box_t  box     = rig.box( static_cast< std::size_t >( chip ) );
			drag( rig, box.m_x + 10.0f, box.m_y + 10.0f, 300.0f, 400.0f );
			const bool moved = editor.undo( ) && layouts_text( registry ) == removed && rig.selected( ) == chip &&
			                   one_step( rig, opened ) && rig.selected( ) == timer;

			// two options, then two elements.
			editor.step_option( hud::option_opacity, -1.0 );
			const std::string faded = layouts_text( registry );
			editor.step_option( hud::option_size, 1.0 );
			editor.select( chip );
			const std::string sized = layouts_text( registry );
			editor.key( ui_key::down, true );
			const bool each = editor.undo( ) && layouts_text( registry ) == sized && editor.undo( ) &&
			                  layouts_text( registry ) == faded && one_step( rig, opened );

			const bool layouts = layouts_are_steps( rig, opened );

			// the oldest steps go.
			for( std::size_t change = 0; change < hud::HudEditor::max_undo + 5; ++change ) {
				editor.select( chip );
				editor.key( ui_key::right, false );
			}

			std::size_t steps{ };

			while( editor.undo( ) )
				++steps;

			editor.cancel( );

			if( !( moved && each && layouts && steps == hud::HudEditor::max_undo ) )
				std::printf( "  moved=%d each=%d layouts=%d steps=%u\n", moved, each, layouts,
				             static_cast< unsigned >( steps ) );

			return moved && each && layouts && steps == hud::HudEditor::max_undo;
		}

		// with every layout edited, a click on an element or its handle copies nothing into the others.
		bool click_copies_nothing( editor_rig_t& rig, const hud::box_t& box, const std::string& before ) {
			hud::HudEditor& editor = rig.m_editor;
			editor.set_all_layouts( true );
			drag( rig, box.m_x + 10.0f, box.m_y + 10.0f, box.m_x + 10.0f, box.m_y + 10.0f );
			drag( rig, box.m_x + box.m_width, box.m_y + box.m_height, box.m_x + box.m_width, box.m_y + box.m_height );
			editor.set_all_layouts( false );

			return no_step( rig, before );
		}

		// a nudge taken back after a Reset leaves only the Reset, whose place isn't measured from the nearest anchor.
		bool reset_stays( editor_rig_t& rig, const std::string& before ) {
			rig.m_editor.reset_selected( );
			rig.m_editor.key( ui_key::down, false );
			rig.m_editor.key( ui_key::up, false );

			return one_step( rig, before );
		}

		// what leaves everything as it was is no step: a click, a drag back to where it began, and a nudge or an option
		// taken back.
		bool test_editor_undo_none( ) {
			using hud::layout_id_t;
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			// 3 px left of the screen's middle, where a drag would snap; elsewhere and larger in another layout.
			hud::HudRegistry&    registry = rig.m_hud.registry( );
			hud::HudEditor&      editor   = rig.m_editor;
			const std::size_t    chip     = rig.find( "hud_value_chip" );
			hud::option_values_t larger   = registry.values( chip );
			larger[ hud::option_size ]    = 130;
			registry.set_layout( chip, { hud::anchor_t::top_left, 677.0f / 1600.0f, 0.4f } );
			registry.set_placement( chip, layout_id_t::fullgame, { { hud::anchor_t::bottom, 0.0f, -0.2f }, true } );
			registry.set_values( chip, layout_id_t::fullgame, larger );

			if( !rig.open( ) )
				return false;

			const std::string before = layouts_text( registry );
			const hud::box_t  box    = rig.box( chip );
			const float       x      = box.m_x + 10.0f;
			const float       y      = box.m_y + 10.0f;
			editor.press( x, y );
			editor.release( x, y, false );
			const bool clicked = rig.selected( ) == static_cast< std::int32_t >( chip ) && no_step( rig, before ) &&
			                     same_box( rig.box( chip ), box );

			// away and back, without Alt; and the same with the handle.
			editor.press( x, y );
			editor.move( 300.0f, 600.0f, false );
			editor.release( x, y, false );
			editor.press( box.m_x + box.m_width, box.m_y + box.m_height );
			editor.move( box.m_x + box.m_width * 1.5f, box.m_y + box.m_height, false );
			editor.release( box.m_x + box.m_width, box.m_y + box.m_height, false );
			const bool returned = no_step( rig, before ) && same_box( rig.box( chip ), box );

			const bool copied_nothing = click_copies_nothing( rig, box, before );

			// there and back again.
			editor.key( ui_key::left, true );
			editor.key( ui_key::right, true );
			editor.step_option( hud::option_size, 1.0 );
			editor.step_option( hud::option_size, -1.0 );
			const bool back = no_step( rig, before ) && reset_stays( rig, before );

			if( !( clicked && returned && copied_nothing && back ) )
				std::printf( "  clicked=%d returned=%d copied_nothing=%d back=%d\n", clicked, returned, copied_nothing,
				             back );

			return clicked && returned && copied_nothing && back;
		}

		// what can't go further is no step either: an element in the corner, an option at its end, a Reset at the defaults
		// and a second copy.
		bool test_editor_undo_ends( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::size_t chip     = rig.find( "hud_value_chip" );
			editor.select( static_cast< std::int32_t >( chip ) );
			const std::string before = layouts_text( registry );

			editor.reset_selected( );
			editor.step_option( hud::option_opacity, 1.0 );
			const bool defaults = no_step( rig, before );

			// the drag into the corner is one step, and the nudges against it are none.
			const hud::box_t box = rig.box( chip );
			drag( rig, box.m_x + 10.0f, box.m_y + 10.0f, 10.0f, 10.0f );
			editor.key( ui_key::left, true );
			editor.key( ui_key::up, false );
			const bool edge = near_to( rig.box( chip ).m_x, 0.0f ) && near_to( rig.box( chip ).m_y, 0.0f ) &&
			                  one_step( rig, before );

			// the same again in every layout changes nothing.
			editor.copy_to_all( );
			const std::string copied = layouts_text( registry );
			editor.copy_to_all( );
			editor.apply_all( );
			const bool once = layouts_text( registry ) == copied && one_step( rig, before );

			if( !( defaults && edge && once ) )
				std::printf( "  defaults=%d edge=%d once=%d\n", defaults, edge, once );

			return defaults && edge && once;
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
			const bool resizing = rig.resizing( ) && rig.dragging( );
			editor.move( box.m_x + box.m_width * 1.5f, box.m_y + box.m_height * 1.2f, true );
			const hud::box_t held  = rig.box( chip );
			const bool       grown = near_to( held.m_x, box.m_x ) && near_to( held.m_y, box.m_y ) &&
			                   near_to( held.m_width, box.m_width * 1.5f ) && near_to( held.m_height, box.m_height * 1.5f ) &&
			                   registry.values( chip )[ hud::option_size ] == 100;
			editor.release( box.m_x + box.m_width * 1.5f, box.m_y + box.m_height * 1.2f, true );
			rig.settle( );
			const hud::box_t drawn = rig.measured( chip );
			const bool       saved = !rig.resizing( ) && registry.values( chip )[ hud::option_size ] == 150 &&
			                   near_to( drawn.m_x, box.m_x, 1.0f ) && near_to( drawn.m_y, box.m_y, 1.0f );

			// snapped: the right edge 4 px past the screen's centre line goes onto it.
			const hud::box_t now = rig.box( chip );
			editor.press( now.m_x + now.m_width, now.m_y + now.m_height );
			editor.move( 804.0f, now.m_y + 10.0f, false );
			bool guide = false;

			for( std::size_t index = 0; index < rig.guides( ).count( ); ++index )
				guide = guide || ( rig.guides( )[ index ].m_vertical &&
				                   near_to( rig.guides( )[ index ].m_position, 800.0f ) );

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
		// through) while an element is dragged, sits at the top while the
		// selected element is at the bottom, and H hides and shows it.
		bool test_editor_bar( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			// it starts at the bottom.
			hud::HudEditor& editor = rig.m_editor;
			const bool      opened = !rig.editor_shows( "bar_hidden" ) && rig.editor_shows( "bar_bottom" ) && !rig.editor_shows( "bar_passive" );

			// dragging the chip mid-screen: out of the way, still at the bottom.
			const std::size_t chip  = rig.find( "hud_value_chip" );
			const hud::box_t  start = rig.box( chip );
			editor.press( start.m_x + 120.0f, start.m_y + 50.0f );
			editor.move( 800.0f, 400.0f, true );
			const bool dragged = rig.editor_shows( "bar_passive" ) && rig.editor_shows( "bar_bottom" );

			// down to the bottom edge: the bar goes to the top, and stays there
			// after the drop while the chip is selected; after it the bar is
			// back at the bottom, since the elements cover more of the top.
			editor.move( 800.0f, 850.0f, true );
			const bool moved = !rig.editor_shows( "bar_bottom" );
			editor.release( 800.0f, 850.0f, true );
			const bool dropped = near_to( rig.box( chip ).m_y + start.m_height, 900.0f ) && !rig.editor_shows( "bar_bottom" ) &&
			                     !rig.editor_shows( "bar_passive" );
			editor.press( 800.0f, 450.0f );
			const bool back = rig.editor_shows( "bar_bottom" ) && !rig.editor_shows( "bar_passive" ) && rig.selected( ) == -1;

			// H hides it and lets clicks through; H again brings it back.
			const std::int32_t h = ui_key::a + ( 'h' - 'a' );
			editor.key( h, false );
			const bool hidden = rig.editor_shows( "bar_hidden" ) && rig.editor_shows( "bar_passive" ) && editor.showing( );
			editor.key( h, false );
			const bool shown = !rig.editor_shows( "bar_hidden" ) && !rig.editor_shows( "bar_passive" );

			// it opens shown again after being hidden.
			editor.key( h, false );
			editor.done( );
			const bool reopened = rig.open( ) && !rig.editor_shows( "bar_hidden" ) && !rig.editor_shows( "bar_passive" );

			return opened && dragged && moved && dropped && back && hidden && shown && reopened;
		}

		// Escape and Cancel close at once while every layout is as it was when the editor opened: nothing changed, it
		// was undone, or the element is back in its place.
		bool test_editor_cancel_at_once( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudEditor&   editor = rig.m_editor;
			const std::string before = layouts_text( rig.m_hud.registry( ) );
			const std::size_t chip   = rig.find( "hud_value_chip" );
			const hud::box_t  box    = rig.box( chip );
			editor.key( ui_key::escape, false );
			const bool untouched = !editor.showing( ) && !editor.asking( );

			// changed and undone.
			rig.open( );
			editor.select( static_cast< std::int32_t >( chip ) );
			editor.key( ui_key::right, true );
			editor.undo( );
			editor.request_cancel( );
			const bool undone = !editor.showing( ) && !editor.asking( ) && layouts_text( rig.m_hud.registry( ) ) == before;

			// dragged away, on, and back by hand, three steps.
			rig.open( );
			drag( rig, box.m_x + 10.0f, box.m_y + 10.0f, 300.0f, 700.0f );
			drag( rig, 300.0f, 700.0f, 900.0f, 300.0f );
			drag( rig, 910.0f, 310.0f, box.m_x + 20.0f, box.m_y + 20.0f );
			const bool steps = editor.can_undo( );
			editor.key( ui_key::escape, false );
			const bool returned = steps && !editor.showing( ) && !editor.asking( ) &&
			                      layouts_text( rig.m_hud.registry( ) ) == before;

			if( !( untouched && undone && returned ) )
				std::printf( "  untouched=%d undone=%d returned=%d\n", untouched, undone, returned );

			return untouched && undone && returned;
		}

		// with something changed Escape and Cancel ask once; Escape goes on editing, Discard puts everything back, and
		// Done and Enter save without asking. while an element is dragged Escape does nothing.
		bool test_editor_cancel_asks( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudEditor&   editor = rig.m_editor;
			const auto        chip   = static_cast< std::int32_t >( rig.find( "hud_value_chip" ) );
			const std::string before = layouts_text( rig.m_hud.registry( ) );
			const hud::box_t  box    = rig.box( static_cast< std::size_t >( chip ) );

			// dragging.
			editor.press( box.m_x + 10.0f, box.m_y + 10.0f );
			editor.key( ui_key::escape, false );
			const bool held = rig.dragging( ) && editor.showing( ) && !editor.asking( );
			editor.release( box.m_x + 10.0f, box.m_y + 10.0f, true );

			// a nudge.
			editor.key( ui_key::right, true );
			const std::string changed = layouts_text( rig.m_hud.registry( ) );

			// asked, and answered with Escape: everything stays.
			editor.key( ui_key::escape, false );
			const bool asked = editor.asking( ) && editor.showing( );
			editor.key( ui_key::escape, false );
			const bool kept = !editor.asking( ) && editor.showing( ) && editor.can_undo( ) &&
			                  layouts_text( rig.m_hud.registry( ) ) == changed;

			// a hidden bar comes back to ask, and hiding it takes the question along.
			const std::int32_t h = ui_key::a + ( 'h' - 'a' );
			editor.key( h, false );
			editor.request_cancel( );
			const bool on_bar = editor.asking( ) && !rig.editor_shows( "bar_hidden" );
			editor.key( h, false );
			const bool hidden = !editor.asking( ) && editor.showing( );

			// Discard.
			editor.request_cancel( );
			editor.cancel( );
			const bool discarded = !editor.showing( ) && !editor.asking( ) &&
			                       layouts_text( rig.m_hud.registry( ) ) == before;

			// Enter saves: on the question too, and without one.
			rig.open( );
			editor.select( chip );
			editor.key( ui_key::right, true );
			editor.request_cancel( );
			editor.key( ui_key::enter, false );
			const bool saved = !editor.showing( ) && !editor.asking( ) &&
			                   layouts_text( rig.m_hud.registry( ) ) == changed;
			rig.open( );
			editor.select( chip );
			editor.key( ui_key::right, true );
			const std::string further = layouts_text( rig.m_hud.registry( ) );
			editor.key( ui_key::enter, false );
			const bool done = !editor.showing( ) && further != changed &&
			                  layouts_text( rig.m_hud.registry( ) ) == further;

			if( !( held && asked && kept && on_bar && hidden && discarded && saved && done ) )
				std::printf( "  held=%d asked=%d kept=%d on_bar=%d hidden=%d discarded=%d saved=%d done=%d\n", held, asked,
				             kept, on_bar, hidden, discarded, saved, done );

			return held && asked && kept && on_bar && hidden && discarded && saved && done;
		}

		// drags an element by this part of its frame and presses a key before the mouse is let go: whether its place and
		// size are now those it was held at.
		bool key_lets_go( editor_rig_t& rig, std::size_t element, float part, std::int32_t key ) {
			hud::HudEditor&  editor = rig.m_editor;
			const hud::box_t box    = rig.box( element );
			const float      x      = box.m_x + box.m_width * part;
			const float      y      = box.m_y + box.m_height * part;
			editor.select( static_cast< std::int32_t >( element ) );
			editor.press( x, y );

			// with Alt: by its middle, that is 5 px short of the screen's centre line, where it would snap.
			editor.move( x + 35.0f, y + 90.0f, true );
			rig.measure( );
			const hud::box_t held = rig.box( element );
			editor.key( key, false );

			return !same_box( held, box ) && same_box( rig.measured( element ), held ) && !rig.dragging( );
		}

		// Tab, Enter and Reset layout in the middle of a drag leave the element where it is held first, by its middle or
		// by its handle, as letting go of the mouse does.
		bool test_editor_keys_let_go( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::size_t chip     = rig.find( "hud_value_chip" );
			const std::string before   = layouts_text( registry );
			bool              all      = true;

			for( const float part : { 0.5f, 1.0f } ) {
				// Tab goes on to another element, and the drag is one step for Undo.
				const bool tab = key_lets_go( rig, chip, part, ui_key::tab ) &&
				                 rig.selected( ) != static_cast< std::int32_t >( chip ) && one_step( rig, before );

				// Enter saves it.
				const bool enter = key_lets_go( rig, chip, part, ui_key::enter ) && !editor.showing( );
				registry.reset( chip );
				all = all && tab && enter && rig.open( );

				if( !( tab && enter ) )
					std::printf( "  part=%.1f tab=%d enter=%d\n", static_cast< double >( part ), tab, enter );
			}

			// Reset layout, once the mouse was let go unheard: Undo gives the place it was held at back.
			const hud::box_t box = rig.box( chip );
			editor.press( box.m_x + 10.0f, box.m_y + 10.0f );
			editor.move( 300.0f, 400.0f, true );
			const hud::box_t held = rig.box( chip );
			editor.reset_all( );
			const bool reset  = layouts_text( registry ) == before;
			const bool undone = editor.undo( ) && same_box( rig.measured( chip ), held ) && one_step( rig, before );
			editor.cancel( );

			if( !( reset && undone ) )
				std::printf( "  reset=%d undone=%d\n", reset, undone );

			return all && reset && undone;
		}

		// a hidden element shows as soon as the editor opens, through an option press and a layout switch, and is hidden
		// again once it closes.
		bool shown_while_open( editor_rig_t& rig, std::size_t element ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const bool        hidden   = !registry.drawn( element );

			if( !rig.open( ) )
				return false;

			const bool opened = registry.drawn( element );

			// its frame grows with it.
			editor.select( static_cast< std::int32_t >( element ) );
			editor.step_option( hud::option_size, 1.0 );
			rig.settle( );
			const bool pressed = registry.drawn( element ) && same_box( rig.box( element ), rig.measured( element ) );

			// to another layout and back.
			editor.pick_layout( hud::layout_id_t::practice );
			rig.settle( );
			editor.pick_layout( hud::layout_id_t::challenge_mode );
			rig.settle( );
			const bool switched = registry.drawn( element ) && !registry.switching( );
			editor.cancel( );
			const bool closed = !registry.drawn( element );

			if( !( hidden && opened && pressed && switched && closed ) )
				std::printf( "  hidden=%d opened=%d pressed=%d switched=%d closed=%d\n", hidden, opened, pressed, switched,
				             closed );

			return hidden && opened && pressed && switched && closed;
		}

		bool pause::PauseScreen::* g_pause_open{ };
		sdk::IEngineVGui* PauseTakeover::* g_pause_vgui{ };

		// the client's pause menu stands over the level while this is there.
		class PauseMenuUp {
		public:
			~PauseMenuUp( ) {
				m_screen.*g_pause_open   = false;
				m_takeover.*g_pause_vgui = nullptr;
			}

			explicit PauseMenuUp( const Client& client )
			    : m_screen{ client.get< pause::PauseScreen >( ) }, m_takeover{ client.get< PauseTakeover >( ) } {
				auto* const vgui                   = reinterpret_cast< sdk::IEngineVGui* >( &m_vgui );
				*( &vgui->IsGameUIVisible ).m_slot = reinterpret_cast< void* >( &game_ui_visible );
				m_screen.*g_pause_open             = true;
				m_takeover.*g_pause_vgui           = vgui;
			}

			PauseMenuUp( const PauseMenuUp& )            = delete;
			PauseMenuUp& operator=( const PauseMenuUp& ) = delete;

		private:
			static bool __fastcall game_ui_visible( void*, __edx ) {
				return true;
			}

			pause::PauseScreen& m_screen;
			PauseTakeover&      m_takeover;
			fake_object_t       m_vgui;
		};

		// only the layout hides an element in the editor, not the game, which has nothing to show there, nor the player,
		// who hid a demo's UI.
		bool test_editor_shows_held( ) {
			editor_rig_t rig;

			if( !rig.start( ) )
				return false;

			hud::HudRegistry& registry = rig.m_hud.registry( );
			const std::size_t chip     = rig.find( "hud_value_chip" );
			registry.hold( "hud_value_chip", true );
			const bool held = shown_while_open( rig, chip );
			registry.hold( "hud_value_chip", false );

			registry.set_away( true );
			const bool away = shown_while_open( rig, chip ) && registry.away( );
			registry.set_away( false );

			bool covered{ };
			{
				PauseMenuUp menu{ rig.m_client };
				rig.frame( );
				covered = shown_while_open( rig, chip ) && !registry.drawn( chip );
			}
			rig.frame( );

			if( !( held && away && covered ) )
				std::printf( "  held=%d away=%d covered=%d\n", held, away, covered );

			return held && away && covered && registry.drawn( chip );
		}

		constexpr test_t tests[]{
		    { "picker_list", test_picker_list },
		    { "editor_picker", test_editor_picker },
		    { "editor_bar_rule", test_editor_bar_rule },
		    { "editor_resize_rule", test_editor_resize_rule },
		    { "editor_undo", test_editor_undo },
		    { "editor_undo_steps", test_editor_undo_steps },
		    { "editor_undo_last", test_editor_undo_last },
		    { "editor_undo_none", test_editor_undo_none },
		    { "editor_undo_ends", test_editor_undo_ends },
		    { "editor_cancel_at_once", test_editor_cancel_at_once },
		    { "editor_cancel_asks", test_editor_cancel_asks },
		    { "editor_keys_let_go", test_editor_keys_let_go },
		    { "editor_shows_held", test_editor_shows_held },
		    { "editor_resize", test_editor_resize },
		    { "editor_bar", test_editor_bar },
		};
	}

	template struct private_member_t< g_pause_open, &pause::PauseScreen::m_open >;
	template struct private_member_t< g_pause_vgui, &PauseTakeover::m_engine_vgui >;

	const add_tests_t add{ tests };
}
