#include "tests.h"

#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_picker.h"
#include "screen_input.h"
#include "hud_test_support.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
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

		constexpr test_t tests[]{
		    { "picker_list", test_picker_list },
		    { "editor_picker", test_editor_picker },
		    { "editor_bar_rule", test_editor_bar_rule },
		    { "editor_resize_rule", test_editor_resize_rule },
		    { "editor_undo", test_editor_undo },
		    { "editor_resize", test_editor_resize },
		    { "editor_bar", test_editor_bar },
		};
	}

	test_table_t hud_editor_tools_tests( ) noexcept {
		return make_table( tests );
	}
}
