#include "tests.h"

#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "hud/hud_layout.h"
#include "hud/hud_share.h"
#include "screen_input.h"
#include "hud/share_code.h"
#include "hud/share_panel.h"
#include "hud_test_support.h"
#include "test_support.h"
#include "text.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// ---- sharing ------------------------------------------------------------

		// base64 both ways, and the lengths and characters it refuses.
		bool base64_works( ) {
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
			const bool base64 = base64_works( );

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
			const std::vector< share::file_t > hud      = share::list_files( root.path( ), share::kind_t::hud_layout, 6 );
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

		// what the one file in the shared folder holds.
		std::string shared_code( const editor_rig_t& rig ) {
			const std::vector< share::file_t > files = share::list_files( rig.m_client.user_data( ).c_str( ),
			                                                              share::kind_t::hud_layout, 2 );

			return files.size( ) == 1 ? read_text( files[ 0 ].m_path ) : "";
		}

		// export gives the edited layout's code under a name it needs. (it is saved, not copied: the clipboard is the
		// player's.)
		bool share_export_works( editor_rig_t& rig ) {
			using hud::layout_id_t;
			share::SharePanel& panel = rig.m_editor.share_panel( );

			// export: the name starts from the layout's, the code goes into the shared folder.
			rig.m_editor.open_picker( );
			const bool exported = panel.act( "toggle" ) && panel.mode( ) == share::panel_mode_t::exporting &&
			                      !rig.editor_shows( "picker_shown" ) &&
			                      std::strcmp( panel.name( ), "Challenge mode layout" ) == 0 && panel.act( "save" ) &&
			                      !panel.failed( ) && shared_code( rig ).rfind( "p2sr.hud.1.", 0 ) == 0;
			panel.set_name( " " );
			const bool unnamed = !panel.act( "save" ) && panel.failed( ) &&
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
			const bool newer = !panel.load( "p2sr.hud.9.whatever" ) && panel.failed( ) &&
			                   std::strstr( panel.note( ), "newer version" ) && !panel.ready( );
			const std::string nonsense = share::encode( share::kind_t::hud_layout, hud::share_version,
			                                            "Name\ntimer nonsense\n" );
			const bool        broken   = !panel.load( nonsense ) && panel.failed( ) &&
			                    std::strstr( panel.note( ), "can't be read" ) && !panel.ready( ) &&
			                    hud::same_placement( registry.placement( timer, layout_id_t::challenge_mode ), before );
			const bool keep_none = !panel.act( "keep" );

			if( !( newer && broken && keep_none ) )
				std::printf( "  newer=%d broken=%d keep_none=%d\n", newer, broken, keep_none );

			return newer && broken && keep_none;
		}

		// the Share panel gives the layout's code and previews somebody's at once; Close puts it back,
		// Import keeps it and Cancel undoes that too. a bad code changes nothing.
		bool test_editor_share( ) {
			using hud::layout_id_t;
			TempFolder   folder{ "editor_share" };
			editor_rig_t rig;

			if( !rig.start( folder.path( ) ) || !rig.open( ) )
				return false;

			hud::HudRegistry&      registry = rig.m_hud.registry( );
			share::SharePanel&     panel    = rig.m_editor.share_panel( );
			const std::size_t      timer    = rig.find( "timer" );
			const hud::placement_t before   = registry.placement( timer, layout_id_t::challenge_mode );

			const bool exports = share_export_works( rig );

			// someone else's layout: the timer at the bottom right.
			hud::shared_layout_t theirs = hud::share_layout( registry, layout_id_t::challenge_mode, "Bottom timer" );
			for( hud::shared_element_t& element : theirs.m_elements ) {
				if( element.m_id == "timer" )
					element.m_setting = "1 bottom_right -0.02 -0.05";
			}

			const std::string code = share::encode( share::kind_t::hud_layout, hud::share_version,
			                                        hud::write_shared( theirs ) );

			// import: previewed at once, Close puts the timer back.
			panel.act( "import" );
			const bool previewed = panel.load( code ) && panel.ready( ) &&
			                       std::strcmp( panel.name( ), "Bottom timer" ) == 0 &&
			                       registry.placement( timer, layout_id_t::challenge_mode ).m_layout.m_anchor ==
			                           hud::anchor_t::bottom_right &&
			                       std::strstr( panel.summary( ), "Challenge mode layout" );
			rig.m_editor.key( ui_key::escape, false );
			const bool dropped = !panel.showing( ) && rig.m_editor.showing( ) &&
			                     hud::same_placement( registry.placement( timer, layout_id_t::challenge_mode ),
			                                          before );

			const bool strict = share_refuses_bad_codes( rig, timer, before );

			// a layout has a name: Import refuses an empty one.
			panel.load( code );
			panel.set_name( " " );
			const bool named = !panel.act( "keep" ) && panel.ready( ) &&
			                   std::strcmp( panel.note( ), "Give it a name first." ) == 0;

			// Import keeps it under the name given; the editor's Cancel puts back both.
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
			if( !( exports && previewed && dropped && strict && named && kept && cancelled ) )
				std::printf( "  exports=%d previewed=%d dropped=%d strict=%d named=%d kept=%d cancelled=%d note=%s\n", exports,
				             previewed, dropped, strict, named, kept, cancelled, panel.note( ) );

			return exports && previewed && dropped && strict && named && kept && cancelled;
		}

		// gives the Share panel someone else's layout, the timer at the bottom right: previewed.
		bool preview_theirs( editor_rig_t& rig, const char* name ) {
			hud::shared_layout_t theirs = hud::share_layout( rig.m_hud.registry( ), rig.m_editor.layout( ), name );
			for( hud::shared_element_t& element : theirs.m_elements ) {
				if( element.m_id == "timer" )
					element.m_setting = "1 bottom_right -0.02 -0.05";
			}

			share::SharePanel& panel = rig.m_editor.share_panel( );

			return panel.act( "import" ) &&
			       panel.load( share::encode( share::kind_t::hud_layout, hud::share_version, hud::write_shared( theirs ) ) ) &&
			       panel.ready( );
		}

		// an import kept is one step for Undo, which gives back the layout and its name, and what was edited over the
		// preview too. one that is closed is none.
		bool import_is_one_step( editor_rig_t& rig ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::string before   = layouts_text( registry );

			// looked at, with a change on top, and closed.
			if( !preview_theirs( rig, "Theirs" ) )
				return false;

			editor.copy_to_all( );
			if( !( layouts_text( registry ) != before && editor.share_panel( ).act( "close" ) ) )
				return false;

			if( !( layouts_text( registry ) == before && !editor.can_undo( ) ) )
				return false;

			// kept, with an option changed on top.
			if( !preview_theirs( rig, "Theirs" ) )
				return false;

			editor.select( static_cast< std::int32_t >( rig.find( "timer" ) ) );
			editor.step_option( hud::option_opacity, -1.0 );
			if( !( editor.share_panel( ).act( "keep" ) && editor.can_undo( ) ) )
				return false;

			if( !( registry.name( editor.layout( ) ) == "Theirs" && editor.undo( ) ) )
				return false;

			return layouts_text( registry ) == before && !editor.can_undo( );
		}

		// while the Share panel shows, Undo waits: the preview and what Close puts back stay as they are.
		bool undo_waits_for_share( editor_rig_t& rig ) {
			hud::HudRegistry& registry = rig.m_hud.registry( );
			hud::HudEditor&   editor   = rig.m_editor;
			const std::string before   = layouts_text( registry );
			editor.select( static_cast< std::int32_t >( rig.find( "timer" ) ) );
			editor.key( ui_key::down, true );
			const std::string nudged = layouts_text( registry );

			if( !preview_theirs( rig, "Theirs" ) )
				return false;

			const std::string previewed = layouts_text( registry );
			editor.key( ui_key::z, false, true );
			if( !( !editor.undo( ) && layouts_text( registry ) == previewed ) )
				return false;

			// closed: the nudge is still there, and its step.
			editor.key( ui_key::escape, false );
			if( !( layouts_text( registry ) == nudged && editor.undo( ) ) )
				return false;

			return layouts_text( registry ) == before && !editor.can_undo( );
		}

		// an import steps back with Undo as one change; a preview alone is none, so Cancel doesn't ask about it.
		bool test_editor_share_undo( ) {
			editor_rig_t rig;

			if( !rig.start( ) || !rig.open( ) )
				return false;

			hud::HudEditor&   editor = rig.m_editor;
			const std::string before = layouts_text( rig.m_hud.registry( ) );

			const bool one_step = import_is_one_step( rig );
			const bool waits    = undo_waits_for_share( rig );

			// Cancel over a preview closes at once; over an import kept it asks.
			const bool previewed = preview_theirs( rig, "Theirs" );
			editor.request_cancel( );
			const bool at_once = previewed && !editor.showing( ) && layouts_text( rig.m_hud.registry( ) ) == before;

			const bool kept = rig.open( ) && preview_theirs( rig, "Theirs" ) && editor.share_panel( ).act( "keep" );
			editor.request_cancel( );
			const bool asks = kept && editor.asking( ) && editor.showing( );
			editor.cancel( );
			const bool discarded = layouts_text( rig.m_hud.registry( ) ) == before;

			if( !( one_step && waits && at_once && asks && discarded ) )
				std::printf( "  one_step=%d waits=%d at_once=%d asks=%d discarded=%d\n", one_step, waits, at_once, asks,
				             discarded );

			return one_step && waits && at_once && asks && discarded;
		}

		// what does nothing under the Share panel is greyed out in both editors: Undo while it shows, and the trigger
		// editor's Save and test while it previews an import.
		bool test_share_greys_buttons( ) {
			const std::string layouts  = read_text( fixture_path( "../src/ui/screens/hud_editor/hud_editor.rml" ) );
			const std::string triggers = read_text( fixture_path( "../src/ui/screens/triggers/editor.rml" ) );
			const std::string undo     = "data-class-disabled=\"!can_undo || share_mode != 0\" data-event-click=\"undo()\"";
			const std::string save     = "data-class-disabled=\"share_ready\" data-event-click=\"save()\"";

			return layouts.find( undo ) != std::string::npos && triggers.find( undo ) != std::string::npos &&
			       triggers.find( save ) != std::string::npos;
		}

		constexpr test_t tests[]{
		    { "share_code", test_share_code },
		    { "share_files", test_share_files },
		    { "hud_share_round_trip", test_hud_share_round_trip },
		    { "hud_share_refused", test_hud_share_refused },
		    { "editor_share", test_editor_share },
		    { "editor_share_undo", test_editor_share_undo },
		    { "share_greys_buttons", test_share_greys_buttons },
		};
	}

	const add_tests_t add{ tests };
}
