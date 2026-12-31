#include "toast_stack.h"
#include "run/attempts.h"
#include "display_format.h"
#include "hud/hud_attempt.h"
#include "render_hook.h"
#include "store.h"
#include "elements/commit_field.h"
#include "elements/find_field.h"
#include "elements/number_slider.h"
#include "os.h"
#include "screen_fade.h"

#include "ui_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "user_data.h"
#include "ui_backend.h"
#include "ui_bind.h"
#include "elements/ui_list.h"
#include "ui_scale.h"
#include "ui_sounds.h"
#include "window.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <RmlUi/Core.h>

namespace p2sr::tests {
	namespace {
		// toasts: errors stay longest, and the stack rises above what reaches
		// into its column at the bottom of the screen, and nothing else.
		bool test_toast_stack( ) {
			// how long each kind stays.
			const bool times = toast_stack::seconds( toast_t::error ) == 8.0 &&
			                   toast_stack::seconds( toast_t::warning ) > toast_stack::seconds( toast_t::info ) &&
			                   toast_stack::seconds( toast_t::success ) == toast_stack::seconds( toast_t::info );

			// where the stack starts over things at the bottom of a 720p screen.
			const float dp     = 0.8f;  // 720 pixels high
			const float start  = toast_stack::margin_dp * dp;
			const float corner = toast_stack::clear( start, { 1050.0f, 560.0f, 200.0f, 128.0f }, 1280.0f, 720.0f, dp );
			const float bar    = toast_stack::clear( start, { 38.0f, 570.0f, 1204.0f, 124.0f }, 1280.0f, 720.0f, dp );
			const float left   = toast_stack::clear( start, { 20.0f, 560.0f, 200.0f, 128.0f }, 1280.0f, 720.0f, dp );
			const float middle = toast_stack::clear( start, { 1100.0f, 300.0f, 160.0f, 120.0f }, 1280.0f, 720.0f, dp );
			const float hidden = toast_stack::clear( start, { 1050.0f, 560.0f, 0.0f, 0.0f }, 1280.0f, 720.0f, dp );
			const float low    = toast_stack::clear( 300.0f, { 1050.0f, 660.0f, 200.0f, 30.0f }, 1280.0f, 720.0f, dp );

			// the main menu: the stack keeps above both the full-width
			// footer and the backdrop's caption over it.
			const float footer  = toast_stack::clear( start, { 0.0f, 668.8f, 1280.0f, 51.2f }, 1280.0f, 720.0f, dp );
			const float caption = toast_stack::clear( footer, { 1048.0f, 636.8f, 180.0f, 16.0f }, 1280.0f, 720.0f, dp );
			const bool  menu    = footer == 720.0f - 668.8f + toast_stack::clearance_dp * dp &&
			                  caption == 720.0f - 636.8f + toast_stack::clearance_dp * dp;

			// an editor's panel along the right side: the stack stands beside it. a share panel or one at the left is
			// no such panel.
			const toast_stack::box_t panel{ 876.8f, 19.2f, 384.0f, 681.6f };
			const bool               beside = toast_stack::tall( panel, 1280.0f, 720.0f ) &&
			                    !toast_stack::tall( { 19.2f, 19.2f, 384.0f, 681.6f }, 1280.0f, 720.0f ) &&
			                    !toast_stack::tall( { 876.8f, 19.2f, 384.0f, 200.0f }, 1280.0f, 720.0f ) &&
			                    toast_stack::beside( start, panel, 1280.0f, dp ) == 1280.0f - 876.8f + toast_stack::clearance_dp * dp;

			// a slot refits when its toast wrapped to another line or the dp
			// changed, and not for less than half a pixel.
			const bool refits = toast_stack::refit( 47.0f, 66.0f ) && toast_stack::refit( 66.0f, 47.0f ) &&
			                    toast_stack::refit( 0.0f, 47.0f ) && !toast_stack::refit( 47.0f, 47.3f ) &&
			                    !toast_stack::refit( 47.3f, 47.0f );

			return times && corner == 720.0f - 560.0f + toast_stack::clearance_dp * dp &&
			       bar == 720.0f - 570.0f + toast_stack::clearance_dp * dp && left == start && middle == start &&
			       hidden == start && low == 300.0f && menu && beside && refits;
		}

		// a screen fades in over screen_fade_seconds, eased out, and back
		// out the same way; turned round midway it starts where it is and
		// takes only the share of the time that is left to cover.
		bool screen_fades_in_and_out( ) {
			const double  length = screen_fade_seconds;
			screen_fade_t fade;

			if( fade.opacity( 0.0 ) != 0.0f || !fade.done( 0.0 ) )
				return false;

			// in from nothing, fast at first.
			fade.start( 1.0f, 10.0 );
			const float early = fade.opacity( 10.0 + length * 0.25 );

			const float half = fade.opacity( 10.0 + length * 0.5 );
			if( fade.opacity( 10.0 ) != 0.0f || fade.done( 10.0 + length * 0.5 ) || std::fabs( half - 0.75f ) > 1e-4f ||
			    early <= 0.0f || early >= half )
				return false;

			// all the way in after its time, and stays.
			if( !fade.done( 10.0 + length + 1e-9 ) || fade.opacity( 10.0 + length + 1e-9 ) != 1.0f ||
			    fade.opacity( 99.0 ) != 1.0f )
				return false;

			// closing: from 1 down to 0 in the full time.
			fade.start( 0.0f, 20.0 );

			if( fade.opacity( 20.0 ) != 1.0f || std::fabs( fade.opacity( 20.0 + length * 0.5 ) - 0.25f ) > 1e-4f ||
			    !fade.done( 20.0 + length + 1e-9 ) || fade.opacity( 20.0 + length + 1e-9 ) != 0.0f )
				return false;

			// opened again halfway through closing: from 0.25, in 0.75 of the time.
			fade.start( 1.0f, 20.0 + length * 0.5 );
			const double end = 20.0 + length * 0.5 + length * 0.75;

			// (end is a hair later: x87 and SSE round the sum differently.)
			if( std::fabs( fade.opacity( 20.0 + length * 0.5 ) - 0.25f ) > 1e-4f || fade.done( end - 1e-6 ) ||
			    !fade.done( end + 1e-9 ) || fade.opacity( end + 1e-9 ) != 1.0f )
				return false;

			return true;
		}

		// a fade left behind by a page switch, and one shown at once.
		bool screen_fade_switches_pages( ) {
			const double  length = screen_fade_seconds;
			screen_fade_t fade;
			fade.start( 1.0f, 10.0 );

			// a fade to where it already is ends at once.
			fade.start( 1.0f, 30.0 );
			const bool still = fade.done( 30.0 ) && fade.opacity( 30.0 ) == 1.0f;

			// a page left in its screen group is held at what it showed while the next one fades in over it, from when
			// the next is shown (here 50 ms later, as a big page takes), then it is gone; opened again meanwhile, it
			// is whole at once.
			screen_fade_t next;
			const double  shown = 40.0 + 0.05;
			fade.start( 0.0f, 40.0 );
			fade.hold( fade.opacity( 40.0 ), shown );
			next.start( 1.0f, shown );

			for( const double share : { 0.0, 0.3, 0.6, 0.99 } ) {
				if( fade.done( shown + length * share ) || fade.opacity( shown + length * share ) != 1.0f )
					return false;
			}

			// once the next one is in, the old one is gone.
			const double crossed = shown + length + 1e-9;
			const bool   swapped = fade.done( crossed ) && next.done( crossed ) && next.opacity( crossed ) == 1.0f;

			// opened again while held.
			fade.hold( fade.opacity( 50.0 ), 50.0 );
			fade.start( 1.0f, 50.0 + length * 0.5 );

			// shown at once, even halfway through a fade out (p2sr-open="instant").
			next.start( 0.0f, 60.0 );
			next.settle( 1.0f, 60.0 + length * 0.5 );

			return still && swapped && fade.done( 50.0 + length * 0.5 ) && next.done( 60.0 + length * 0.5 ) &&
			       next.opacity( 60.0 + length * 0.5 ) == 1.0f && length >= 0.1 && length <= 0.15;
		}

		bool test_screen_fade( ) {
			return screen_fades_in_and_out( ) && screen_fade_switches_pages( );
		}

		bool test_dp_ratio( ) {
			// Auto: the height / 1080, so 1 at 1080p and 1.33 at 1440p, down
			// to 0.8 below, never under 900 dp of height. a chosen
			// percent stands in for Auto within the same limit.
			const auto close = []( float a, float b ) { return a > b - 0.001f && a < b + 0.001f; };
			const bool automatic =
			    close( ui_scale_for( 1080.0f, 0 ), 1.0f ) && close( ui_scale_for( 1440.0f, 0 ), 4.0f / 3.0f ) &&
			    close( ui_scale_for( 2160.0f, 0 ), 2.0f ) && close( ui_scale_for( 720.0f, 0 ), 0.8f ) &&
			    close( ui_scale_for( 768.0f, 0 ), 0.8f ) && close( ui_scale_for( 600.0f, 0 ), 600.0f / 900.0f ) &&
			    close( ui_scale_for( 0.0f, 0 ), 1.0f );
			const bool chosen = close( ui_scale_for( 1440.0f, 125 ), 1.25f ) &&
			                    close( ui_scale_for( 1080.0f, 150 ), 1.2f ) &&
			                    close( ui_scale_for( 1080.0f, 80 ), 0.8f );

			return automatic && chosen && close( ui_dp_ratio( 1080.0f ), 1.0f );
		}

		// the HUD keeps the height / 900 it always had, whatever the
		// Interface scale, so players' HUD layouts and sizes don't change.
		bool test_hud_dp_ratio( ) {
			const auto close  = []( float a, float b ) { return a > b - 0.001f && a < b + 0.001f; };
			bool       passed = true;

			for( const std::int32_t percent : { 0, 80, 150 } ) {
				g_ui_scale_percent.store( percent );
				passed = passed && close( ui_hud_dp_ratio( 900.0f ), 1.0f ) && close( ui_hud_dp_ratio( 1080.0f ), 1.2f ) &&
				         close( ui_hud_dp_ratio( 1440.0f ), 1.6f ) && close( ui_hud_dp_ratio( 720.0f ), 0.8f ) &&
				         close( ui_hud_dp_ratio( 0.0f ), 1.0f );
			}

			g_ui_scale_percent.store( 0 );
			return passed;
		}

		bool deviceless_screens( Ui& ui ) {
			// screens register once each, with a name and a document.
			if( ui.available( ) || !ui.add_screen( "test", "test/test.rml" ) || ui.add_screen( "", "x.rml" ) ||
			    ui.add_screen( "x", nullptr ) )
				return false;

			// opening and closing are remembered.
			if( !ui.open( "test" ) || ui.open( "test" ) || !ui.showing( "test" ) || ui.showing( "other" ) )
				return false;

			ui.close( "test" );

			if( ui.showing( "test" ) )
				return false;

			ui.open( "test" );
			ui.close_all( );

			if( ui.showing( "test" ) )
				return false;

			return true;
		}

		bool deviceless_models( Ui& ui, ui_model_t& model ) {
			bool         flag{ };
			std::int32_t number{ };
			char         text[ 8 ]{ };

			// a model and its values bind; bad names and buffers don't.
			model = ui.create_model( "test_model" );
			if( model == invalid_model || ui.create_model( "" ) != invalid_model )
				return false;

			if( !ui.bind_toggle( model, "flag", &flag ) || !ui.bind_integer( model, "number", &number ) ||
			    !ui.bind_text( model, "text", text, sizeof( text ) ) )
				return false;

			if( ui.bind_toggle( model, "missing", nullptr ) || ui.bind_text( model, "empty", text, 0 ) ||
			    ui.bind_integer( invalid_model, "x", &number ) )
				return false;

			// per-frame calls: no lock, no allocation, safe for unknown names.
			ui.dirty( model, "number" );
			ui.dirty( model, "unknown" );
			ui.dirty_all( model );
			ui.destroy_model( model );

			// a model destroyed before any device built it frees its slot at
			// once, so more come and go than there are slots.
			for( int round = 0; round < 200; ++round ) {
				const ui_model_t again = ui.create_model( "test_again" );
				if( again == invalid_model || !ui.bind_toggle( again, "flag", &flag ) )
					return false;

				ui.destroy_model( again );
			}

			return true;
		}

		bool deviceless_styles( Ui& ui ) {
			ui.set_hud_visible( false );

			if( ui.hud_visible( ) )
				return false;

			ui.set_hud_visible( true );

			// stylesheets and fonts are queued like everything else; removing
			// one that was never added is harmless.
			if( !ui.add_stylesheet( "test_theme", "/mods/test/theme.rcss" ) || ui.add_stylesheet( "", "theme.rcss" ) ||
			    ui.add_stylesheet( "test_theme", nullptr ) || !ui.add_font( "/mods/test/font.ttf" ) ||
			    ui.add_font( "" ) )
				return false;

			ui.remove_stylesheet( "test_theme" );
			ui.remove_stylesheet( "never_added" );
			ui.remove_stylesheet( nullptr );

			return true;
		}

		// model is the destroyed one.
		bool deviceless_hud_elements( Ui& ui, ui_model_t model ) {
			// a HUD element is placed and hidden by its name.
			const bool hud = ui.add_hud_element( "timer", "hud/timer.rml" ) &&
			                 ui.set_hud_element_position( "timer", 0.1f, 0.2f ) &&
			                 !ui.set_hud_element_position( "timer", 1.5f, 0.0f ) &&
			                 ui.set_hud_element_visible( "timer", false ) &&
			                 !ui.bind_list( model, "rows", nullptr, 0, nullptr, 0, nullptr );

			// the HUD's style: only for an element this Ui added, with a
			// scale from 0.25 to 4 and an opacity from 0 to 1; none once removed.
			const float not_a_number = std::nanf( "" );
			const bool  styled       = ui.set_hud_element_style( "timer", 1.5f, 0.5f, false ) &&
			                    ui.set_hud_element_style( "timer", 0.25f, 0.0f, true ) &&
			                    ui.set_hud_element_style( "timer", 4.0f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "unknown", 1.0f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( nullptr, 1.0f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 0.2f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 4.5f, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 1.0f, -0.1f, true ) &&
			                    !ui.set_hud_element_style( "timer", 1.0f, 1.1f, true ) &&
			                    !ui.set_hud_element_style( "timer", not_a_number, 1.0f, true ) &&
			                    !ui.set_hud_element_style( "timer", 1.0f, not_a_number, true );
			ui.remove_hud_element( "timer" );
			const bool removed = !ui.set_hud_element_style( "timer", 1.0f, 1.0f, true );

			return hud && styled && removed;
		}

		// without a device the UI accepts work and answers the game thread's
		// questions from its own bookkeeping; nothing draws.
		bool test_ui_without_device( ) {
			Ui         ui;
			ui_model_t model{ };

			return deviceless_screens( ui ) && deviceless_models( ui, model ) && deviceless_styles( ui ) &&
			       deviceless_hud_elements( ui, model );
		}

		// what a bound event's callback was handed, and on which thread.
		struct event_log_t {
			std::uint32_t              m_threads[ 8 ]{ };
			std::vector< std::string > m_calls;  // "name:first,second"
			std::size_t                m_count{ };
		};

		void log_event( void* context, const char* const* arguments, std::size_t count ) {
			auto&       seen = *static_cast< event_log_t* >( context );
			std::string call = count > 0 ? arguments[ 0 ] : "";

			for( std::size_t index = 1; index < count; ++index )
				call += ( index == 1 ? ":" : "," ) + std::string( arguments[ index ] );

			if( seen.m_count < 8 )
				seen.m_threads[ seen.m_count ] = os::current_thread_id( );

			++seen.m_count;
			seen.m_calls.push_back( call );
		}

		// one entry per screen id: adding it again replaces it (the old document dropped), removing erases it and an
		// unknown id changes nothing. Ui forgets a removed screen as open and queues the removal for the backend.
		bool test_ui_screen_entries( ) {
			struct entry_t {
				std::string m_id;
				std::string m_document;
			};

			// the entry list itself.
			std::vector< entry_t >     screens;
			std::vector< std::string > dropped;
			const auto                 drop = [ & ]( entry_t& entry ) { dropped.push_back( entry.m_document ); };
			put_screen( screens, entry_t{ "mod_panel", "old.rml" }, drop );
			put_screen( screens, entry_t{ "settings", "settings.rml" }, drop );
			put_screen( screens, entry_t{ "mod_panel", "new.rml" }, drop );
			const bool replaced = screens.size( ) == 2 && screens[ 0 ].m_document == "new.rml" &&
			                      dropped == std::vector< std::string >{ "old.rml" };
			const bool removed = erase_screen( screens, "mod_panel", drop ) && screens.size( ) == 1 &&
			                     screens[ 0 ].m_id == "settings" &&
			                     dropped == std::vector< std::string >{ "old.rml", "new.rml" } &&
			                     !erase_screen( screens, "mod_panel", drop ) && dropped.size( ) == 2;

			// then through Ui, up to what the backend is sent.
			Ui                ui;
			const std::size_t mark = UiBackend::instance( ).queued_commands( ).size( );

			const bool opened = ui.add_screen( "test_removed", "screens/none.rml" ) && ui.open( "test_removed" ) &&
			                    ui.showing( "test_removed" );
			const bool gone = ui.remove_screen( "test_removed" ) && !ui.showing( "test_removed" ) &&
			                  !ui.remove_screen( "" ) && !ui.remove_screen( nullptr );
			const auto queued = UiBackend::instance( ).queued_commands( );
			const bool sent   = queued.size( ) > mark && queued.back( ).first == ui_command_t::kind_t::remove_screen &&
			                  queued.back( ).second == "test_removed";

			return replaced && removed && opened && gone && sent;
		}

		// a screen to load ahead is queued for the backend by its id.
		bool test_ui_preload_queued( ) {
			UiBackend& backend = UiBackend::instance( );
			backend.preload( "settings" );
			backend.preload( nullptr );
			const auto queued = backend.queued_commands( );

			return queued.size( ) >= 2 && queued[ queued.size( ) - 2 ].first == ui_command_t::kind_t::preload &&
			       queued[ queued.size( ) - 2 ].second == "settings" &&
			       queued.back( ).first == ui_command_t::kind_t::preload && queued.back( ).second.empty( );
		}

		// what the presenting thread does: a toggle, a move and a close.
		void raise_three( UiBackend& backend, const ui_event_binding_t& binding, bool& raised ) {
			const char* toggle[]{ "toggle", "3.000000" };
			const char* move[]{ "move", "2", "-1" };
			const char* close[]{ "close" };
			raised = backend.raise_event( binding, toggle, 2, false ) &&
			         backend.raise_event( binding, move, 3, false ) && backend.raise_event( binding, close, 1, false );
		}

		// a screen's events are raised where RmlUi takes input (the
		// thread that presents) and run on the thread that drains them (the
		// game thread), oldest first, with their arguments copied.
		bool test_ui_events_cross_thread( ) {
			Ui               ui;
			UiBackend&       backend = UiBackend::instance( );
			const ui_model_t model   = ui.create_model( "test_events" );
			event_log_t      seen;

			// raise three events from another thread.
			if( model == invalid_model || backend.run_events( ) != 0 )
				return false;

			const ui_event_binding_t binding{ &log_event, &seen, model, backend.model_generation( model ) };
			bool                     raised{ };
			std::thread              presenting{ raise_three, std::ref( backend ), std::cref( binding ), std::ref( raised ) };
			presenting.join( );

			// nothing runs until the game thread drains, then all of it, once.
			const bool          waited = seen.m_count == 0;
			const std::uint32_t game   = os::current_thread_id( );
			const bool          ran    = backend.run_events( ) == 3 && backend.run_events( ) == 0;
			ui.destroy_model( model );

			return raised && waited && ran &&
			       seen.m_calls == std::vector< std::string >{ "toggle:3.000000", "move:2,-1", "close" } &&
			       seen.m_threads[ 0 ] == game && seen.m_threads[ 1 ] == game && seen.m_threads[ 2 ] == game;
		}

		// a destroyed model's events still queued never run: its owner may
		// have freed their context. a new model in its slot gets its own.
		bool test_ui_events_destroyed_model( ) {
			Ui               ui;
			UiBackend&       backend = UiBackend::instance( );
			const ui_model_t model   = ui.create_model( "test_events" );
			event_log_t      seen;
			const char*      arguments[]{ "click" };

			// queue an event, then destroy its model.
			if( model == invalid_model ||
			    !backend.raise_event( { &log_event, &seen, model, backend.model_generation( model ) }, arguments, 1,
			                          true ) )
				return false;

			ui.destroy_model( model );
			const bool dropped = backend.run_events( ) == 0 && seen.m_count == 0;

			// a new model in the slot runs its own.
			const ui_model_t again = ui.create_model( "test_events" );
			const bool       fresh = again != invalid_model &&
			                   backend.raise_event( { &log_event, &seen, again, backend.model_generation( again ) },
			                                        arguments, 1, false ) &&
			                   backend.run_events( ) == 1 && seen.m_count == 1;
			ui.destroy_model( again );

			return dropped && fresh;
		}

		// the queue is fixed: past its capacity an event is refused (and
		// counted), never allocated; once drained it takes events again.
		bool test_ui_events_capacity( ) {
			Ui                  ui;
			UiBackend&          backend = UiBackend::instance( );
			const ui_model_t    model   = ui.create_model( "test_events" );
			event_log_t         seen;
			const std::uint32_t warnings = backend.warnings( );

			if( model == invalid_model )
				return false;

			// fill the queue to its capacity.
			const ui_event_binding_t binding{ &log_event, &seen, model, backend.model_generation( model ) };
			bool                     filled = true;

			for( std::size_t index = 0; index < UiBackend::event_capacity; ++index ) {
				const std::string number = std::to_string( index );
				const char*       arguments[]{ number.c_str( ) };
				filled = filled && backend.raise_event( binding, arguments, 1, false );
			}

			// one more is refused, and it takes events again once drained.
			const char* extra[]{ "extra" };
			const bool  refused = !backend.raise_event( binding, extra, 1, false ) &&
			                     backend.warnings( ) == warnings + 1;
			const bool drained = backend.run_events( ) == UiBackend::event_capacity && seen.m_calls.front( ) == "0" &&
			                     seen.m_calls.back( ) == std::to_string( UiBackend::event_capacity - 1 );
			const bool again = backend.raise_event( binding, extra, 1, false ) && backend.run_events( ) == 1 &&
			                   seen.m_calls.back( ) == "extra";
			ui.destroy_model( model );

			return filled && refused && drained && again;
		}

		// arguments are copied in whole up to what an event holds: more are
		// dropped, and text past its room is cut at a whole UTF-8 character.
		bool test_ui_event_arguments( ) {
			// missing arguments read as empty.
			ui_event_t  event{ };
			const char* none[]{ nullptr, "" };
			const char* out[ ui_event_t::max_arguments ]{ };
			event.set_arguments( none, 2 );

			if( event.arguments( out ) != 2 || std::strcmp( out[ 0 ], "" ) != 0 || std::strcmp( out[ 1 ], "" ) != 0 )
				return false;

			// arguments past the most it holds are dropped.
			const char* many[]{ "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
			event.set_arguments( many, 10 );

			if( event.arguments( out ) != ui_event_t::max_arguments || std::strcmp( out[ 7 ], "7" ) != 0 )
				return false;

			// a value that fills the text up to one "é" over its end, then one more argument.
			std::string long_text( ui_event_t::text_capacity - 2, 'a' );
			long_text += "\xC3\xA9";
			const char* full[]{ long_text.c_str( ), "after" };
			event.set_arguments( full, 2 );

			return event.arguments( out ) == 2 && std::strlen( out[ 0 ] ) == ui_event_t::text_capacity - 2 &&
			       std::strcmp( out[ 1 ], "" ) == 0;
		}

		// what RmlUi's file names open: the UI folder, absolute paths and the
		// theme from anywhere, including the form RmlUi passes for a link.
		bool test_ui_file_paths( ) {
			const std::string root = "C:/p2sr/ui/";

			return ui_file_path( root, "test/test.rml" ) == "C:/p2sr/ui/test/test.rml" &&
			       ui_file_path( root, "theme/fonts/Inter-Regular.ttf" ) ==
			           "C:/p2sr/ui/theme/fonts/Inter-Regular.ttf" &&
			       ui_file_path( root, "D:/mods/hud_theme/big_timer.rml" ) == "D:/mods/hud_theme/big_timer.rml" &&
			       ui_file_path( root, "/home/me/mods/hud_theme/big_timer.rml" ) ==
			           "/home/me/mods/hud_theme/big_timer.rml" &&
			       ui_file_path( root, "/p2sr/theme/hud.rml" ) == "C:/p2sr/ui/theme/hud.rml" &&
			       ui_file_path( root, "p2sr/theme/theme.rcss" ) == "C:/p2sr/ui/theme/theme.rcss" &&
			       ui_file_path( root, "/p2sr/theme/icons/check.tga" ) == "C:/p2sr/ui/theme/icons/check.tga" &&
			       ui_file_path( root, "/p2sr/themes/x.rcss" ) == "/p2sr/themes/x.rcss";
		}

		// bind_list checks the row layout before anything reaches RmlUi.
		bool test_ui_lists( ) {
			struct row_t {
				char         m_name[ 24 ];
				std::int32_t m_value;
				bool         m_on;
			};

			// a good layout for these rows.
			const row_t       rows[ 2 ]{ { "first", 1, true }, { "second", 2, false } };
			const std::size_t count = 2;

			const ui_field_t fields[]{
			    { "name", ui_value_t::text, offsetof( row_t, m_name ), sizeof( row_t::m_name ) },
			    { "value", ui_value_t::integer, offsetof( row_t, m_value ), 0 },
			    { "on", ui_value_t::toggle, offsetof( row_t, m_on ), 0 },
			};

			// a text field without a buffer, and one reaching past the row.
			const ui_field_t no_buffer[]{ { "name", ui_value_t::text, 0, 0 } };
			const ui_field_t past_end[]{ { "value", ui_value_t::integer, sizeof( row_t ) - 2, 0 } };

			// only the good one binds.
			Ui               ui;
			const ui_model_t model    = ui.create_model( "list_test" );
			const bool       valid    = ui.bind_list( model, "rows", fields, 3, rows, sizeof( row_t ), &count );
			const bool       rejected = !ui.bind_list( model, "a", no_buffer, 1, rows, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "b", past_end, 1, rows, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "c", fields, 0, rows, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "d", fields, 3, nullptr, sizeof( row_t ), &count ) &&
			                      !ui.bind_list( model, "e", fields, 3, rows, sizeof( row_t ), nullptr ) &&
			                      !ui.bind_list( invalid_model, "f", fields, 3, rows, sizeof( row_t ), &count );
			ui.destroy_model( model );

			return valid && rejected;
		}

		// model_binder_t queues each value, list and event once, and nothing
		// more after the first one the UI refuses.
		bool test_ui_model_binder( ) {
			struct row_t {
				std::int32_t m_value;
			};

			const row_t       rows[ 2 ]{ { 1 }, { 2 } };
			const std::size_t count = 2;
			const ui_field_t  fields[]{ { "value", ui_value_t::integer, offsetof( row_t, m_value ), 0 } };
			bool              toggle{ };
			std::int32_t      integer{ };
			float             decimal{ };
			char              text[ 8 ]{ };

			// bind one of each.
			Ui             ui;
			model_binder_t bind{ ui, ui.create_model( "binder_test" ) };
			bind.value( "binder_toggle", toggle );
			bind.value( "binder_integer", integer );
			bind.value( "binder_decimal", decimal );
			bind.value( "binder_text", text );
			bind.list( "binder_rows", fields, rows, count );
			bind.event( "binder_event", []( void*, const char* const*, std::size_t ) {} );
			bind.also( true );
			const bool bound = bind.m_bound;

			// a refused name stops everything after it.
			bind.value( "", toggle );
			const bool refused = !bind.m_bound;
			bind.value( "binder_late", integer );
			bind.also( true );

			// what reached the backend, in order.
			std::vector< std::string > names;

			for( const auto& [ kind, name ] : UiBackend::instance( ).queued_commands( ) )
				if( name.rfind( "binder_", 0 ) == 0 && kind != ui_command_t::kind_t::create_model )
					names.push_back( name );

			ui.destroy_model( bind.m_model );

			const std::vector< std::string > expected{ "binder_toggle", "binder_integer", "binder_decimal",
			                                           "binder_text", "binder_rows", "binder_event" };

			return bound && refused && !bind.m_bound && names == expected;
		}

		// an event bound to a method calls it, with the first argument when
		// the method takes a number, and not at all without that number.
		bool test_ui_model_binder_method( ) {
			struct screen_t {
				std::int32_t m_key{ };
				int          m_closed{ };
				float        m_place{ };
				double       m_steps{ };

				void key( std::int32_t key ) {
					m_key = key;
				}

				void slide( std::int32_t, float place ) {
					m_place = place;
				}

				void step( std::int32_t, control_steps_t steps ) {
					m_steps = steps.m_count;
				}

				bool close( ) {
					return ++m_closed > 0;
				}
			};

			// a key with its number, one without, and a method that takes none.
			screen_t          screen;
			const char* const key[]{ "27" };
			model_binder_t::run< &screen_t::key >( &screen, key, 1 );
			model_binder_t::run< &screen_t::key >( &screen, nullptr, 0 );
			model_binder_t::run< &screen_t::close >( &screen, nullptr, 0 );

			// a slider's place keeps its fraction, and Shift makes a step a large one.
			const char* const slid[]{ "3", "0.625" };
			const char* const stepped[]{ "3", "-1", "1", "0" };
			model_binder_t::run< &screen_t::slide >( &screen, slid, 2 );
			model_binder_t::run< &screen_t::step >( &screen, stepped, 4 );

			return screen.m_key == 27 && screen.m_closed == 1 && screen.m_place == 0.625f &&
			       screen.m_steps == -large_steps;
		}

		// counts RmlUi's complaints about reads past a list.
		struct list_log_t final : Rml::SystemInterface {
			int m_misses{ };

			double GetElapsedTime( ) override {
				return 0.0;
			}

			bool LogMessage( Rml::Log::Type, const Rml::String& message ) override {
				if( message.find( "out of range" ) != Rml::String::npos ||
				    message.find( "Could not get value" ) != Rml::String::npos )
					++m_misses;

				return true;
			}
		};

		struct shrink_row_t {
			std::int32_t m_index;
			char         m_name[ 8 ];
		};

		// what the list did as it was shown and cut down to one row.
		struct shrink_result_t {
			bool m_shown{ };
			bool m_shrunk{ };
			bool m_quiet{ };
			bool m_guarded{ };
		};

		shrink_result_t shrink_list( Rml::Context& context, UiListDefinition& list, std::size_t& count,
		                             list_log_t& log ) {
			shrink_result_t out{ };

			Rml::DataModelConstructor constructor = context.CreateDataModel( "list" );
			if( !constructor || !constructor.BindCustomDataVariable( "rows", Rml::DataVariable( &list, &list ) ) )
				return out;

			list.take_rows( );

			// one paragraph per row, reading several of its members, and the same rows again deeper in the page:
			// that copy still has its views once the first has dropped its rows.
			Rml::DataModelHandle  handle = constructor.GetModelHandle( );
			Rml::ElementDocument* document =
			    context.LoadDocumentFromMemory( "<rml><body data-model=\"list\"><div id=\"rows\"><p "
			                                    "data-for=\"row : rows\" data-attr-data-index=\"row.index\" "
			                                    "data-class-odd=\"row.index % 2 == 1\" data-if=\"row.index >= "
			                                    "0\">{{ row.name }}</p></div><div><div><p "
			                                    "data-for=\"row : rows\" data-attr-data-index=\"row.index\">"
			                                    "</p></div></div></body></rml>" );

			Rml::Element* parent = document ? document->GetElementById( "rows" ) : nullptr;
			if( parent ) {
				document->Show( );
				context.Update( );

				// data-for keeps its own hidden element among the rows.
				out.m_shown = parent->GetNumChildren( ) == 11 && log.m_misses == 0;

				// cut to one row: the others go, and nothing reads past the end.
				count = 1;
				handle.DirtyRows( "rows", list.take_rows( ) );
				context.Update( );
				context.Update( );
				out.m_shrunk = parent->GetNumChildren( ) == 2;
				out.m_quiet  = log.m_misses == 0;

				// past every row RmlUi was told about is still a mistake.
				out.m_guarded = !list.Child( nullptr, Rml::DataAddressEntry( 10 ) ) && log.m_misses == 1;
			}

			if( document )
				document->Close( );

			return out;
		}

		// a list that gets shorter (a search, a filter) drops rows without RmlUi reading past the producer's: the
		// views on the repeated element update level with data-for, so they can read a dropped row first, as blank.
		bool test_ui_list_shrinks( ) {
			// ten rows in a list.
			shrink_row_t rows[ 10 ]{ };
			std::size_t  count = 10;

			for( std::int32_t index = 0; index < 10; ++index ) {
				rows[ index ].m_index = index;
				std::snprintf( rows[ index ].m_name, sizeof( rows[ index ].m_name ), "row %d",
				               static_cast< int >( index ) );
			}

			// RmlUi with a log that counts reads past the list.
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			// describe a row to RmlUi.
			Rml::Context*    context = Rml::CreateContext( "list_shrinks", { 640, 360 } );
			UiListDefinition list{ rows, sizeof( shrink_row_t ), &count };
			list.m_row.m_members.push_back( { "index", offsetof( shrink_row_t, m_index ),
			                                  std::make_unique< UiFieldDefinition >( ui_value_t::integer, 0 ) } );
			list.m_row.m_members.push_back(
			    { "name", offsetof( shrink_row_t, m_name ),
			      std::make_unique< UiFieldDefinition >( ui_value_t::text, sizeof( shrink_row_t::m_name ) ) } );

			const shrink_result_t result = context ? shrink_list( *context, list, count, log ) : shrink_result_t{ };

			Rml::RemoveContext( "list_shrinks" );
			Rml::Shutdown( );

			const bool all = result.m_shown && result.m_shrunk && result.m_quiet && result.m_guarded;
			if( !all )
				std::printf( "\n  shown=%d shrunk=%d quiet=%d (%d misses) guarded=%d\n", result.m_shown,
				             result.m_shrunk, result.m_quiet, log.m_misses, result.m_guarded );

			return all;
		}

		// the RmlUi patch (third_party/rmlui/P2SR_PATCHES.md): when one row of a list changes, the others' elements are
		// left alone, but for attributes, which an element can change itself.
		bool test_ui_changed_row( ) {
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			// a list of two rows.
			shrink_row_t rows[]{ { 0, "one" }, { 1, "two" } };
			std::size_t  count = 2;

			UiListDefinition list{ rows, sizeof( shrink_row_t ), &count };
			list.m_row.m_members.push_back( { "index", offsetof( shrink_row_t, m_index ),
			                                  std::make_unique< UiFieldDefinition >( ui_value_t::integer, 0 ) } );
			const std::vector< bool > first = list.take_rows( );

			// each shows its number as a class and as an attribute.
			Rml::Context*             context     = Rml::CreateContext( "changed_row", { 640, 360 } );
			Rml::DataModelConstructor constructor = context->CreateDataModel( "list" );
			constructor.BindCustomDataVariable( "rows", Rml::DataVariable( &list, &list ) );

			Rml::ElementDocument* document = context->LoadDocumentFromMemory(
			    "<rml><body data-model=\"list\"><p data-for=\"row : rows\" data-attr-number=\"row.index\" "
			    "data-class-high=\"row.index &gt; 4\"></p></body></rml>" );
			document->Show( );
			context->Update( );

			// both elements lose what they show, and the second row changes.
			Rml::Element* const elements[]{ document->GetChild( 0 ), document->GetChild( 1 ) };
			for( Rml::Element* element : elements ) {
				element->SetClass( "high", true );
				element->SetAttribute( "number", "9" );
			}

			rows[ 1 ].m_index               = 2;
			const std::vector< bool > again = list.take_rows( );
			constructor.GetModelHandle( ).DirtyRows( "rows", again );
			context->Update( );

			// the class came back on the changed row only, the attribute on both.
			const bool told    = first == std::vector< bool >{ true, true } && again == std::vector< bool >{ false, true };
			const bool classes = elements[ 0 ]->IsClassSet( "high" ) && !elements[ 1 ]->IsClassSet( "high" );
			const bool numbers = elements[ 0 ]->GetAttribute< int >( "number", -1 ) == 0 &&
			                     elements[ 1 ]->GetAttribute< int >( "number", -1 ) == 2;

			Rml::Shutdown( );

			if( !told || !classes || !numbers )
				std::printf( "\n  told=%d classes=%d numbers=%d\n", told, classes, numbers );

			return told && classes && numbers;
		}

		// where the page is after the wheel turned over whatever the mouse is on.
		float scrolled_by( Rml::Element& page, float notches ) {
			page.GetContext( )->ProcessMouseWheel( notches, 0 );
			page.GetContext( )->Update( );
			return page.GetScrollTop( );
		}

		// the wheel over the row that was pressed steps its slider and leaves the page where it is. it scrolls the page
		// over any other row, and once it does, over the pressed one too until the mouse moves.
		bool test_ui_slider_wheel( ) {
			struct steps_t final : Rml::EventListener {
				int m_count{ };
				int m_direction{ };

				void ProcessEvent( Rml::Event& event ) override {
					++m_count;
					m_direction = event.GetParameter< int >( "direction", 0 );
				}
			};

			list_log_t    log;
			list_render_t render;
			steps_t       steps;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			register_number_slider_element( );

			// a row with a slider, a little down a page longer than its room.
			Rml::Context* context = Rml::CreateContext( "slider_wheel", { 640, 360 } );
			context->SetDefaultScrollBehavior( Rml::ScrollBehavior::Instant, 1.0f );

			Rml::ElementDocument* document = context->LoadDocumentFromMemory(
			    "<rml><head><style>body, div, number-slider { display: block; } "
			    "body { width: 640px; height: 360px; } #page { height: 100px; overflow-y: scroll; } "
			    "scrollbarvertical { width: 10px; } #first { height: 60px; } #row { height: 400px; } "
			    "number-slider { height: 20px; } #rest { height: 900px; }</style></head>"
			    "<body><div id=\"page\"><div id=\"first\"/>"
			    "<div id=\"row\" number-row=\"\"><number-slider id=\"slider\" place=\"0.5\"/></div>"
			    "<div id=\"rest\"/></div></body></rml>" );

			Rml::Element* const page = document->GetElementById( "page" );
			Rml::Element* const row  = document->GetElementById( "row" );
			document->GetElementById( "slider" )->AddEventListener( "step", &steps );
			watch_slider_wheel( document );
			document->Show( );
			context->Update( );

			// a row that wasn't pressed scrolls by.
			context->ProcessMouseMove( 100, 90, 0 );
			const float first   = scrolled_by( *page, 1.0f );
			const bool  untaken = context->GetHoverElement( ) == row && first > 0.0f && steps.m_count == 0;

			// pressed, but the wheel is scrolling still. with the next press it is the row's, away from the player for more.
			row->SetClass( "taken", true );
			const float at       = scrolled_by( *page, 0.5f );
			const bool  scrolled = at > first && steps.m_count == 0;

			context->ProcessMouseButtonDown( 0, 0 );
			context->ProcessMouseButtonUp( 0, 0 );
			const bool up   = scrolled_by( *page, -1.0f ) == at && steps.m_count == 1 && steps.m_direction == 1;
			const bool down = scrolled_by( *page, 2.0f ) == at && steps.m_count == 2 && steps.m_direction == -2;

			// a fine wheel's halves of a notch.
			const bool half  = scrolled_by( *page, -0.5f ) == at && steps.m_count == 2;
			const bool whole = scrolled_by( *page, -0.5f ) == at && steps.m_count == 3 && steps.m_direction == 1;

			Rml::Shutdown( );

			const bool passed = untaken && scrolled && up && down && half && whole;
			if( !passed ) {
				std::printf( "\n  untaken=%d scrolled=%d up=%d down=%d half=%d whole=%d\n", untaken, scrolled, up, down,
				             half, whole );
			}

			return passed;
		}

		// makes a long list and closes it; false when it wasn't made whole. the two times are in milliseconds.
		bool time_long_list( double& made, double& closed ) {
			constexpr std::size_t       row_count{ 6000 };
			std::vector< shrink_row_t > rows( row_count );
			std::size_t                 count = row_count;

			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			// describe a row to RmlUi.
			UiListDefinition list{ rows.data( ), sizeof( shrink_row_t ), &count };
			list.take_rows( );
			list.m_row.m_members.push_back( { "index", offsetof( shrink_row_t, m_index ),
			                                  std::make_unique< UiFieldDefinition >( ui_value_t::integer, 0 ) } );

			Rml::Context*             context     = Rml::CreateContext( "long_list", { 640, 360 } );
			Rml::DataModelConstructor constructor = context->CreateDataModel( "list" );
			constructor.BindCustomDataVariable( "rows", Rml::DataVariable( &list, &list ) );

			// make it.
			using milliseconds_t           = std::chrono::duration< double, std::milli >;
			const auto            start    = std::chrono::steady_clock::now( );
			Rml::ElementDocument* document = context->LoadDocumentFromMemory(
			    "<rml><body data-model=\"list\"><div id=\"rows\"><p data-for=\"row : rows\" "
			    "data-class-odd=\"row.index == 1\" data-class-even=\"row.index == 2\"></p></div></body></rml>" );

			document->Show( );
			context->Update( );

			const auto made_at  = std::chrono::steady_clock::now( );
			const bool complete = document->GetElementById( "rows" )->GetNumChildren( ) == row_count + 1;

			// and close it.
			Rml::Shutdown( );

			made   = milliseconds_t{ made_at - start }.count( );
			closed = milliseconds_t{ std::chrono::steady_clock::now( ) - made_at }.count( );

			return complete;
		}

		// the RmlUi patch (third_party/rmlui/P2SR_PATCHES.md): an element that leaves finds its data views at once,
		// so a long list closes faster than it was made. walking every view for every element is slower every time; a
		// busy machine only now and then, so one good try of five is enough.
		bool test_ui_long_list_closes( ) {
			double made{ }, closed{ };

			for( int attempt = 0; attempt < 5; ++attempt ) {
				if( !time_long_list( made, closed ) )
					return false;

				if( closed < made )
					return true;
			}

			std::printf( "\n  made in %.0f ms, closed in %.0f ms\n", made, closed );
			return false;
		}

		// a hidden document costs nothing a frame: a change made in it
		// while hidden waits, and is applied on the frame it's shown again.
		bool test_ui_hidden_document_idle( ) {
			// a document whose row turns opaque with a class.
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			bool                  shown = false, idle = false, caught_up = false;
			Rml::Context*         context = Rml::CreateContext( "hidden_idle", { 640, 360 } );
			Rml::ElementDocument* document =
			    context ? context->LoadDocumentFromMemory(
			                  "<rml><head><style>p { opacity: 0.5; } p.on { opacity: 1; }</style></head>"
			                  "<body><p id=\"row\">row</p></body></rml>" )
			            : nullptr;

			Rml::Element* row = document ? document->GetElementById( "row" ) : nullptr;
			if( row ) {
				document->Show( );
				context->Update( );
				shown = row->GetComputedValues( ).opacity( ) == 0.5f;

				// a change while hidden waits.
				document->Hide( );
				context->Update( );
				row->SetClass( "on", true );
				context->Update( );
				idle = row->GetComputedValues( ).opacity( ) == 0.5f;

				// and applies once shown.
				document->Show( );
				context->Update( );
				caught_up = row->GetComputedValues( ).opacity( ) == 1.0f;
			}

			if( document )
				document->Close( );

			Rml::RemoveContext( "hidden_idle" );
			Rml::Shutdown( );

			if( !( shown && idle && caught_up ) )
				std::printf( "\n  shown=%d idle=%d caught_up=%d\n", shown, idle, caught_up );

			return shown && idle && caught_up;
		}

		// Element::IsLayoutDirty is protected; a pointer to it taken through
		// a derived class can be called on any element.
		struct layout_probe_t : Rml::Element {
			static bool dirty( Rml::Element* element ) {
				return ( element->*( &layout_probe_t::IsLayoutDirty ) )( );
			}
		};

		// the RmlUi patch (third_party/rmlui/P2SR_PATCHES.md): a one-line text that changes into one of the same
		// width keeps its layout, as a monospaced timer does on every tick; any other change lays out again.
		bool test_ui_text_keeps_layout( ) {
			list_log_t    log;
			list_render_t render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			bool kept = false, shown = false, wider = false, spaced = false, laid_out = false;

			// a line of monospaced text.
			if( Rml::LoadFontFace( fixture_path( "../src/ui/theme/fonts/JetBrainsMono-Medium.ttf" ) ) ) {
				Rml::Context*         context = Rml::CreateContext( "text_layout", { 640, 360 } );
				Rml::ElementDocument* document =
				    context
				        ? context->LoadDocumentFromMemory( "<rml><head><style>body { font-family: \"JetBrains Mono\"; "
				                                           "font-weight: 500; font-size: 20px; }</style></head>"
				                                           "<body><span id=\"time\">12.34</span></body></rml>" )
				        : nullptr;
				Rml::Element* span = document ? document->GetElementById( "time" ) : nullptr;

				auto* text = span ? rmlui_dynamic_cast< Rml::ElementText* >( span->GetFirstChild( ) ) : nullptr;
				if( text ) {
					document->Show( );
					context->Update( );
					context->Render( );  // the line's width is measured when it is drawn

					// the same width: the layout stays.
					text->SetText( "56.78" );
					kept  = !layout_probe_t::dirty( document );
					shown = text->GetLines( ).size( ) == 1 && text->GetLines( )[ 0 ].text == "56.78";

					// wider: laid out again.
					text->SetText( "123.45" );
					wider = layout_probe_t::dirty( document );
					context->Update( );
					context->Render( );
					laid_out = text->GetLines( ).size( ) == 1 && text->GetLines( )[ 0 ].text == "123.45";

					// so is text with a space in it.
					text->SetText( "12 3.4" );
					spaced = layout_probe_t::dirty( document );
				}

				if( document )
					document->Close( );

				Rml::RemoveContext( "text_layout" );
			}

			Rml::Shutdown( );

			if( !( kept && shown && wider && laid_out && spaced ) )
				std::printf( "\n  kept=%d shown=%d wider=%d laid_out=%d spaced=%d\n", kept, shown, wider, laid_out,
				             spaced );

			return kept && shown && wider && laid_out && spaced;
		}

		// ui_sandbox --record's fixed clock is the one the UI reads (fades,
		// toasts, RmlUi's animations); null goes back to the steady clock.
		double g_fixed_seconds{ };

		bool test_ui_clock( ) {
			set_ui_clock( []( ) noexcept { return g_fixed_seconds; } );
			// the fixed clock is read as it stands, and follows it.
			g_fixed_seconds   = 12.5;
			const bool stands = ui_clock( ) == 12.5;

			g_fixed_seconds    = 12.5 + 1.0 / 60.0;
			const bool follows = ui_clock( ) == 12.5 + 1.0 / 60.0;

			// back on the steady clock, time moves forward.
			set_ui_clock( nullptr );
			const double first = ui_clock( );

			return stands && follows && first != g_fixed_seconds && ui_clock( ) >= first;
		}

		// p2sr_test_pointer's steps: parsed from words, then played on
		// the UI's clock one after another, each from where the last ended.
		bool parse_pointer( std::vector< std::string > words, std::vector< test_pointer_step_t >& steps ) {
			std::string error;
			return parse_test_pointer( words, steps, error );
		}

		// the words become steps; bad words add none.
		bool test_pointer_parses( std::vector< test_pointer_step_t >& steps ) {
			if( !( parse_pointer( { "glide", "100", "200", "500" }, steps ) && parse_pointer( { "click" }, steps ) &&
			       parse_pointer( { "type", "Landing", "zone" }, steps ) &&
			       parse_pointer( { "key", "a", "ctrl" }, steps ) &&
			       parse_pointer( { "glide", "@trigger_editor", "select(rule.index)#2" }, steps ) ) )
				return false;

			if( !( steps.size( ) == 7 && steps[ 0 ].m_seconds == 0.5 &&
			       steps[ 1 ].m_kind == test_pointer_step_t::kind_t::press &&
			       steps[ 3 ].m_kind == test_pointer_step_t::kind_t::release && steps[ 4 ].m_text == "Landing zone" &&
			       steps[ 5 ].m_key == os::key_t::a && steps[ 5 ].m_modifiers == os::modifier_control &&
			       steps[ 6 ].m_screen == "trigger_editor" && steps[ 6 ].m_text == "select(rule.index)" &&
			       steps[ 6 ].m_nth == 1 ) )
				return false;

			std::vector< test_pointer_step_t > refused;
			if( !( !parse_pointer( { "glide", "1" }, refused ) && !parse_pointer( { "press", "thumb" }, refused ) &&
			       !parse_pointer( { "fly" }, refused ) && !parse_pointer( { "wait", "-5" }, refused ) &&
			       refused.empty( ) ) )
				return false;

			return true;
		}

		// the screen an element is on finds it at 7, nth.
		bool find_pointer_target( void*, const std::string& screen, const std::string&, std::size_t nth, float& x,
		                          float& y ) {
			x = 7.0f;
			y = static_cast< float >( nth );

			return screen == "trigger_editor";
		}

		bool test_test_pointer( ) {
			std::vector< test_pointer_step_t > steps;

			if( !test_pointer_parses( steps ) )
				return false;

			// glide 0.5 s to 100,200 from 0,0, then a click and the text.
			TestPointer pointer;

			for( std::size_t index = 0; index < 5; ++index )
				pointer.add( steps[ index ] );

			std::vector< os::input_event_t > events;
			pointer.advance( 10.0, events );
			if( !( events.size( ) == 1 && events[ 0 ].m_kind == os::input_kind_t::mouse_move &&
			       events[ 0 ].m_x == 0 && pointer.shown( ) ) )
				return false;

			events.clear( );
			pointer.advance( 10.25, events );
			if( !( events.size( ) == 1 && events[ 0 ].m_x == 50 && events[ 0 ].m_y == 100 ) )
				return false;

			// the glide ends at 10.5: the move there and the press in the same frame.
			events.clear( );
			pointer.advance( 10.55, events );
			if( !( events.size( ) == 2 && events[ 0 ].m_x == 100 &&
			       events[ 1 ].m_kind == os::input_kind_t::mouse_down && events[ 1 ].m_x == 100 &&
			       events[ 1 ].m_y == 200 && pointer.down( ) ) )
				return false;

			// the release 0.1 s after the press, then the first character at once.
			events.clear( );
			pointer.advance( 10.61, events );
			if( !( events.size( ) == 2 && events[ 0 ].m_kind == os::input_kind_t::mouse_up &&
			       events[ 1 ].m_kind == os::input_kind_t::text && events[ 1 ].m_character == 'L' && !pointer.down( ) ) )
				return false;

			events.clear( );
			pointer.advance( 20.0, events );
			if( !( events.size( ) == 11 && events.back( ).m_character == 'e' && pointer.idle( ) ) )
				return false;

			// an element target the resolver finds, and one it doesn't.
			pointer.add( steps[ 6 ] );
			events.clear( );
			pointer.advance( 30.0, events, find_pointer_target );
			if( !( events.size( ) == 1 && events[ 0 ].m_x == 7 && events[ 0 ].m_y == 1 && pointer.misses( ) == 0 ) )
				return false;

			// without a resolver the target is a miss, and the pointer stays.
			pointer.add( steps[ 6 ] );
			pointer.advance( 31.0, events );

			return pointer.misses( ) == 1 && pointer.x( ) == 7.0f;
		}

		// a glide as a 1000 Hz mouse sends it: every move since the last frame, and the end where it belongs.
		bool test_pointer_rate( ) {
			std::vector< test_pointer_step_t > steps;
			if( !parse_pointer( { "rate", "1000" }, steps ) || !parse_pointer( { "glide", "100", "0", "100" }, steps ) )
				return false;

			TestPointer pointer;

			for( const test_pointer_step_t& step : steps )
				pointer.add( step );

			std::vector< os::input_event_t > events;
			pointer.advance( 10.0, events );
			events.clear( );
			pointer.advance( 10.05, events );
			const bool many = events.size( ) >= 49 && events.size( ) <= 51 && events.back( ).m_x == 50;

			events.clear( );
			pointer.advance( 10.2, events );

			return many && events.size( ) >= 49 && events.back( ).m_x == 100 && pointer.idle( );
		}

		// p2sr_test_record: the 1/fps steps of wall time, and the QOI encoding.
		bool test_frame_recorder( ) {
			// a 3x2 BGRX image, 4 bytes of row padding: (10,20,30) twice, then
			// (11,20,29) (a small step from the last), then a row of it repeated.
			const std::uint8_t          pixels[]{ 30, 20, 10, 0, 30, 20, 10, 0, 29, 20, 11, 0, 9, 9, 9, 9,
			                                      29, 20, 11, 0, 29, 20, 11, 0, 29, 20, 11, 0, 9, 9, 9, 9 };
			std::vector< std::uint8_t > image;
			encode_qoi( pixels, 3, 2, 16, image );
			const std::vector< std::uint8_t > expected{
			    'q', 'o', 'i', 'f', 0, 0, 0, 3, 0,
			    0, 0, 2, 3, 0, 0xfe, 10, 20, 30,  // a whole pixel: too far from black
			    0xc0,                             // the same again: a run of 1
			    0x79,                             // a small step: +1, 0, -1
			    0xc2,                             // three more the same, to the end: a run of 3
			    0, 0, 0, 0, 0, 0, 0, 1 };

			// a recording starts once, and needs a frame rate.
			FrameRecorder recorder;
			const bool    idle = !recorder.busy( ) && recorder.start( "x", 60.0, 0.0 ) && recorder.busy( ) &&
			                  !recorder.start( "y", 60.0, 0.0 ) && !FrameRecorder( ).start( "z", 0.0, 0.0 );

			// one step for each 1/fps of wall time that passed.
			return idle && image == expected && record_step( -1.0, 60.0 ) == 0 && record_step( 0.0, 60.0 ) == 0 &&
			       record_step( 1.0 / 60.0 - 1e-6, 60.0 ) == 0 && record_step( 1.0 / 60.0 + 1e-6, 60.0 ) == 1 &&
			       record_step( 2.5, 60.0 ) == 150;
		}

		// chamber numbers, times and gaps.
		bool display_times( ) {
			char text[ 32 ]{ };
			display::format_chamber_number( 1, text, sizeof( text ) );
			if( !text_is( text, "01" ) )
				return false;

			display::format_chamber_number( 12, text, sizeof( text ) );
			if( !text_is( text, "12" ) )
				return false;

			display::format_time( 565, text, sizeof( text ) );
			if( !text_is( text, "9.41" ) )
				return false;

			display::format_time( 5708, text, sizeof( text ) );
			if( !text_is( text, "1:35.13" ) )
				return false;

			display::format_time( no_time, text, sizeof( text ) );
			if( !( text_is( text, display::missing_text ) && text_is( text, "\xE2\x80\x94" ) ) )
				return false;

			bool behind{ };
			if( !( display::format_gap( 565, 530, text, sizeof( text ), behind ) && text_is( text, "+0.58" ) &&
			       behind ) )
				return false;

			if( !( display::format_gap( 530, 565, text, sizeof( text ), behind ) && text_is( text, "-0.58" ) &&
			       !behind ) )
				return false;

			if( !( display::format_gap( 565, 565, text, sizeof( text ), behind ) && text_is( text, "0.00" ) &&
			       !behind ) )
				return false;

			if( !( !display::format_gap( 565, no_time, text, sizeof( text ), behind ) &&
			       text_is( text, "\xE2\x80\x94" ) && !behind ) )
				return false;

			return true;
		}

		// ranks, counts and dates.
		bool display_ranks_and_dates( ) {
			char text[ 32 ]{ };
			display::format_rank( 12, text, sizeof( text ) );
			if( !text_is( text, "#12" ) )
				return false;

			display::format_rank( 0, text, sizeof( text ) );
			if( !text_is( text, "\xE2\x80\x94" ) )
				return false;

			display::format_count( 7, 12, text, sizeof( text ) );
			if( !text_is( text, "7 / 12" ) )
				return false;

			display::format_count( 7, 1200, text, sizeof( text ) );
			if( !text_is( text, "7 / 1,200" ) )
				return false;

			display::format_date( 1795960800 + 59 * 60 + 59, text, sizeof( text ) );
			if( !text_is( text, "2026-11-29 14:59" ) )
				return false;

			display::format_date( 0, text, sizeof( text ) );
			if( !text_is( text, "1970-01-01 00:00" ) )
				return false;

			// local time: the same format, moved by the zone's offset (at most 14 h).
			const std::int64_t offset = os::local_offset_seconds( 1795960800 );
			char               utc[ 32 ]{ };
			display::format_date( 1795960800 + offset, utc, sizeof( utc ) );
			display::format_local_date( 1795960800, text, sizeof( text ) );
			if( !( text_is( text, utc ) && offset >= -14 * 3600 && offset <= 14 * 3600 ) )
				return false;

			return true;
		}

		// file sizes and the session line.
		bool display_sizes( ) {
			char text[ 32 ]{ };
			display::format_size( 1500, text, sizeof( text ) );
			if( !text_is( text, "2 KB" ) )
				return false;

			display::format_size( 2516582, text, sizeof( text ) );
			if( !text_is( text, "2.4 MB" ) )
				return false;

			display::format_size( 1181116006LL, text, sizeof( text ) );
			if( !text_is( text, "1.1 GB" ) )
				return false;

			display::format_size( -1, text, sizeof( text ) );
			if( !text_is( text, "Missing" ) )
				return false;

			// the HUD's session line counts the same way.
			attempts::attempt_counts_t counts{ };
			counts.m_attempts = 12;
			counts.m_finished = 7;
			hud::format_finished( counts, text, sizeof( text ) );
			if( !text_is( text, "7 of 12" ) )
				return false;

			return true;
		}

		// whether something at a time shows like that at this moment.
		bool shown_when( std::int64_t unix_time, const char* expected ) {
			constexpr std::int64_t now{ 1795960800 };

			char text[ 32 ]{ };
			display::format_when( unix_time, now, text, sizeof( text ) );

			return text_is( text, expected );
		}

		// whole numbers, and when others did something.
		bool display_numbers_and_days( ) {
			return shown( display::format_number, 0, "0" ) && shown( display::format_number, 999, "999" ) &&
			       shown( display::format_number, 1000, "1,000" ) && shown( display::format_number, 1234567, "1,234,567" ) &&
			       shown( display::format_number, -123, "-123" ) && shown( display::format_number, -1234, "-1,234" ) &&
			       shown_when( 1795960800 - 5 * 86400, "5 days ago" ) &&
			       shown_when( 1795960800 - 30 * 86400, "2026-10-30" ) && shown_when( 0, "1970-01-01" );
		}

		// how long ago, and how long.
		bool display_spans( ) {
			return shown( display::format_ago, 30, "just now" ) && shown( display::format_ago, 150, "2 min ago" ) &&
			       shown( display::format_ago, 3 * 3600 + 5, "3 h ago" ) &&
			       shown( display::format_ago, 90000, "yesterday" ) &&
			       shown( display::format_ago, 5 * 86400, "5 days ago" ) &&
			       shown( display::format_duration, 45, "45 s" ) && shown( display::format_duration, 720, "12 min" ) &&
			       shown( display::format_duration, 4320, "1 h 12 min" ) &&
			       shown( display::format_duration, -5, "0 s" );
		}

		// the shared formatters every screen writes its values with (docs/style.md, UI).
		bool test_display_formats( ) {
			return display_times( ) && display_ranks_and_dates( ) && display_sizes( ) && display_spans( ) &&
			       display_numbers_and_days( );
		}

		constexpr test_t tests[]{
		    { "ui toast stack", test_toast_stack },
		    { "ui dp ratio", test_dp_ratio },
		    { "hud dp ratio", test_hud_dp_ratio },
		    { "ui screen fade", test_screen_fade },
		    { "ui without device", test_ui_without_device },
		    { "ui screen entries", test_ui_screen_entries },
		    { "ui preload queued", test_ui_preload_queued },
		    { "ui events cross threads in order", test_ui_events_cross_thread },
		    { "ui events of a destroyed model", test_ui_events_destroyed_model },
		    { "ui events capacity", test_ui_events_capacity },
		    { "ui event arguments", test_ui_event_arguments },
		    { "ui lists", test_ui_lists },
		    { "ui model binder", test_ui_model_binder },
		    { "ui model binder method", test_ui_model_binder_method },
		    { "ui list shrinks", test_ui_list_shrinks },
		    { "ui changed row", test_ui_changed_row },
		    { "ui slider wheel", test_ui_slider_wheel },
		    { "ui long list closes", test_ui_long_list_closes },
		    { "ui hidden document idle", test_ui_hidden_document_idle },
		    { "ui text keeps layout", test_ui_text_keeps_layout },
		    { "ui file paths", test_ui_file_paths },
		    { "ui clock", test_ui_clock },
		    { "test pointer", test_test_pointer },
		    { "test pointer rate", test_pointer_rate },
		    { "frame recorder", test_frame_recorder },
		    { "display formats", test_display_formats },
		};
	}

	const add_tests_t add{ tests };
}
