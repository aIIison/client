#include "callback.h"
#include "client.h"
#include "components.h"
#include "config.h"
#include "detour.h"
#include "dialogue_mute.h"
#include "feature_table.h"
#include "fixes_test_support.h"
#include "fps/flashlight_buckets.h"
#include "fps/multicore.h"
#include "fps/occlusion_skip.h"
#include "fps/partner_view.h"
#include "fps/projected_shadow_cache.h"
#include "fps/queued_frames.h"
#include "fps/shadow_depth_reuse.h"
#include "fps/vgui_screen_shadow_skip.h"
#include "fps/xinput_throttle.h"
#include "json.h"
#include "latency/frame_limiter.h"
#include "latency/low_latency.h"
#include "latency/mouse_reads.h"
#include "loading/load_screen_delays.h"
#include "loading/load_trace.h"
#include "loading/load_uncap.h"
#include "loading/wake_workers.h"
#include "materialsystem/queued_contexts.h"
#include "pattern.h"
#include "report_test_support.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "signature_patch.h"
#include "tests.h"
#include "visuals/help_text.h"
#include "visuals/hold_fov.h"
#include "visuals/splitscreen_fullscreen.h"
#include "visuals/stock_cm_timer.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

// ported from p2boost: every fix's pure algorithms (run everywhere) and each OS's signatures against bytes recorded
// from the game's builds (docs/re/fixes.md). a null signature is unavailable here, so only filled ones are checked.
namespace p2sr::tests {
	namespace {
		// a signature that only one system has.
		bool holds_only( const Signature& signature, bool here ) {
			return here ? holds( signature ) : !signature.ported( );
		}

		// what a frame flip calls: the functions of both systems, and the ones that one of them has inside others.
		bool flip_signatures_hold( ) {
			using context_t   = sdk::CMatQueuedRenderContext;
			using materials_t = sdk::CMaterialSystem;

			return holds( context_t::BeginQueue.signature( ) ) && holds( context_t::EndQueue.signature( ) ) &&
			       holds( context_t::Shutdown.signature( ) ) && holds( materials_t::ThreadExecute.signature( ) ) &&
			       holds( sdk::g_pShaderAPI.signature( ) ) && holds( materials_t::thread_context ) &&
			       holds_only( context_t::construct.signature( ), !os::linux_build ) &&
			       holds_only( context_t::Init.signature( ), !os::linux_build ) &&
			       holds_only( sdk::CFunctorJob::construct.signature( ), !os::linux_build ) &&
			       holds_only( sdk::CMatCallQueue::QueueCall.signature( ), !os::linux_build ) &&
			       holds_only( materials_t::job_pool.signature( ), os::linux_build );
		}

		// what the queued frames find by signature: all of it, or they stay off.
		bool test_queued_frames_signatures( ) {
			using materials_t = sdk::CMaterialSystem;

			if( !flip_signatures_hold( ) )
				return false;

			if( !holds( sdk::CMemoryStack::Init.signature( ) ) || !holds( sdk::CMemoryStack::Term.signature( ) ) )
				return false;

			// the render data's index and stacks are read out of its code.
			const marked_signature_t render_data = parse_marks( materials_t::render_data.text( ) );
			const bool               marked      = render_data.m_numbered[ 0 ].m_size == sizeof( void* ) &&
			                    render_data.m_numbered[ 1 ].m_size == sizeof( void* );
			if( !holds( materials_t::render_data ) || !marked )
				return false;

			// ForceSingleThreaded's first bytes move for its detour.
			const Signature   force    = materials_t::ForceSingleThreaded.signature( );
			const std::size_t prologue = parse_marks( force.text( ) ).m_prologue;

			return holds( materials_t::EndFrame.signature( ) ) && holds( materials_t::BeginFrame.signature( ) ) &&
			       holds( force ) && prologue >= Detour::min_prologue && prologue <= Detour::max_prologue;
		}

		// outside the game nothing of it is found: no fix that patches it goes in, each says why, and what the client
		// does with all of them, switching and taking them out, is safe.
		bool test_fixes_off_outside_the_game( ) {
			Client      client;
			Components& components = client.components( );
			components.install( stage_t::first_frame );
			components.install( stage_t::display );

			client.apply_enabled_state( );
			client.get< ProjectedShadowCache >( ).invalidate_all( );
			client.get< ShadowDepthReuse >( ).invalidate( );
			client.get< PartnerView >( ).invalidate( );
			client.get< SplitscreenFullscreen >( ).lay_out( );

			bool passed = true;

			for( std::size_t index = 0; index < feature_count( ); ++index ) {
				const FeatureBase* const fix = components.feature( static_cast< feature_t >( index ) );

				if( !fix || fix->stage( ) == stage_t::run || !fix->works( ) )
					continue;

				std::printf( "  %s goes in outside the game\n", fix->name( ) );
				passed = false;
			}

			components.remove( stage_t::display );
			components.remove( stage_t::first_frame );
			return passed && !client.errors( ).empty( );
		}

		// the performance rows, which p2sr_performance switches: all allowed in runs, and no other row is in the group.
		bool test_performance_rows( ) {
			const feature_t rows[]{
			    FrameLimiter::which( ), ProjectedShadowCache::which( ), Multicore::which( ),
			    FlashlightBuckets::which( ), XInputThrottle::which( ), OcclusionSkip::which( ),
			    VguiScreenShadowSkip::which( ), ShadowDepthReuse::which( ), PartnerView::which( ),
			    ShadowDepthRate::which( ), QueuedFrames::which( ), LoadScreenDelays::which( ),
			    LoadUncap::which( ), LowLatency::which( ), RawMouseThread::which( ),
			    WakeWorkers::which( ) };

			std::size_t count = 0;

			for( std::size_t index = 0; index < feature_count( ); ++index ) {
				if( performance_row( static_cast< feature_t >( index ) ) )
					++count;
			}

			for( const feature_t row : rows ) {
				if( !performance_row( row ) || feature_info( row ).m_run_status != run_status_t::allowed )
					return false;
			}

			return count == std::size( rows );
		}

		// what the stock timer's row told the client.
		struct timer_client_t {
			int m_value{ -1 };
			int m_applied{ };
		};

		// keeps the stock timer row's value and counts the switches.
		void apply_stock_timer( void* context, feature_t which, int value, bool ) {
			if( which != StockCmTimer::which( ) )
				return;

			auto& self   = *static_cast< timer_client_t* >( context );
			self.m_value = value;
			++self.m_applied;
		}

		// off at first, and each switch reaches the client.
		bool stock_timer_switches( Config& config, settings::FeatureSettings& rows, const timer_client_t& client ) {
			// the row as it appears.
			const setting_id_t    setting = config.find( "feature_stock_cm_timer" );
			const setting_info_t* info    = config.info( setting );
			if( !( info && info->m_type == setting_type_t::toggle && std::strcmp( info->m_section, "HUD" ) == 0 &&
			       std::strcmp( info->m_label, "Game's own timer" ) == 0 && !config.toggle( setting ) &&
			       client.m_value == 0 && client.m_applied == 1 ) )
				return false;

			// on and off again.
			settings::SettingsModel model( config );
			model.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &rows );

			return model.toggle( setting ) && config.toggle( setting ) && client.m_value == 1 &&
			       model.toggle( setting ) && !config.toggle( setting ) && client.m_value == 0 && client.m_applied == 3;
		}

		// the settings row, against a client of its own.
		bool stock_timer_row_switches( ) {
			timer_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_stock_timer );
			sources.m_mode                               = &in_a_run;

			Config                    config;
			settings::FeatureSettings rows;

			const bool held = rows.install( config, sources ) && stock_timer_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the signature against both clients (docs/re/cm_hud.md). the row is off by default, under HUD; switching it
		// reaches the client, and the hooked test keeps the game's yes only while it is on.
		bool test_stock_cm_timer( ) {
			// CHUDChallengeStats::ShouldDraw, 0x103b1b40, whole.
			static constexpr std::uint8_t should_draw[]{ 0x56, 0x8b, 0xf1, 0xe8, 0x68, 0xfe, 0xff, 0xff,
			                                             0x84, 0xc0, 0x74, 0x08, 0x8b, 0xce, 0x5e, 0xe9,
			                                             0x5c, 0xea, 0xd7, 0xff, 0x32, 0xc0, 0x5e, 0xc3 };

			// client.so: CHUDChallengeStats::ShouldDraw at 0xd26100 and the 4
			// bytes after it.
			static constexpr std::uint8_t linux_should_draw[]{
			    0x53, 0x83, 0xec, 0x14, 0x8b, 0x5c, 0x24, 0x1c, 0x53, 0xe8, 0x12, 0xfa, 0xff, 0xff, 0x83, 0xc4, 0x10,
			    0x84, 0xc0, 0x75, 0x0b, 0x83, 0xc4, 0x08, 0x31, 0xc0, 0x5b, 0xc3, 0x8d, 0x74, 0x26, 0x00, 0x89, 0x5c,
			    0x24, 0x10, 0x83, 0xc4, 0x08, 0x5b, 0xe9, 0xd3, 0x3e, 0xdf, 0xff, 0x66, 0x90, 0x90, 0xb8 };

			const Signature& signature = sdk::CHUDChallengeStats::ShouldDraw.signature( );
			if( !( os::linux_build ? fits_recorded( signature, linux_should_draw )
			                       : fits_recorded( signature, should_draw ) ) )
				return false;

			// the row: off by default, a fix.
			const auto  index = static_cast< std::size_t >( StockCmTimer::which( ) );
			const auto& row   = feature_info( StockCmTimer::which( ) );
			if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::client || default_features( )[ index ] != 0 )
				return false;

			// drawn only when the game says yes and the row is on.
			if( StockCmTimer::draws( false, true ) || !StockCmTimer::draws( true, true ) ||
			    StockCmTimer::draws( true, false ) || StockCmTimer::draws( false, false ) )
				return false;

			return stock_timer_row_switches( );
		}

		// the help format's patch, on a copy of the game's text: a long description prints whole, a short one as
		// before, and the bytes come back.
		bool test_help_text( ) {
			static constexpr char stock[]{ "%-80s - %.80s\n" };
			char                  format[ sizeof( stock ) ];
			std::memcpy( format, stock, sizeof( stock ) );

			const std::vector< std::uint8_t > full( std::begin( help_format_full ), std::end( help_format_full ) );
			std::vector< std::uint8_t >       original;

			// both modules have the same text.
			const char* const        signature = sdk::help_formats[ 0 ].text( );
			const marked_signature_t marked    = parse_marks( signature );
			const std::size_t        text      = marked.m_numbered[ 0 ].m_offset;

			if( std::strcmp( signature, sdk::help_formats[ 1 ].text( ) ) != 0 ||
			    !matches_recorded( marked.m_bytes.c_str( ), reinterpret_cast< const std::uint8_t* >( format ), sizeof( format ) ) ||
			    !signature_patch( signature, text, full, original ) )
				return false;

			// patched: a short line prints as before, a long one whole.
			const std::string long_help( 200, 'x' );
			char              before[ 400 ], after[ 400 ];
			std::snprintf( before, sizeof( before ), format, "\"sv_cheats\" = \"0\"", "Allow cheats on server" );
			BytePatch patch;

			if( !patch.install( format + text, original, full ) )
				return false;

			std::snprintf( after, sizeof( after ), format, "\"sv_cheats\" = \"0\"", "Allow cheats on server" );

			if( std::strcmp( before, after ) != 0 )
				return false;

			std::snprintf( after, sizeof( after ), format, "name", long_help.c_str( ) );

			if( std::string{ after } != "name" + std::string( 76, ' ' ) + " - " + long_help + "\n" )
				return false;

			// the bytes come back.
			return patch.remove( ) && std::memcmp( format, stock, sizeof( stock ) ) == 0;
		}

		bool test_dialogue_mute_row( ) {
			// off by default, allowed in runs, a fix, listed; its groups are srconfigs' six.
			const auto& row = feature_info( DialogueMute::which( ) );
			return row.m_default == 0 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       settings::FeatureSettings::listed( DialogueMute::which( ) ) &&
			       DialogueMute::mixgroup_count == 6 && std::strcmp( DialogueMute::mixgroups[ 1 ], "gladosVO" ) == 0;
		}

		// a marked load with the CM timer landing after level_start.
		bool marked_load_traced( LoadTrace& trace ) {
			// the old level runs on to 402 in the frames before the load
			// begins; the load itself adds none.
			trace.mark( 1000.0, 400 );
			trace.frame( 402, false );
			trace.frame( 402, true );
			trace.level_end( 1010.0, 402 );
			trace.frame( 0, true );

			// the map loads, the level starts, the CM timer lands once.
			trace.map_loaded( 1500.0, "sp_a1_intro3", 3 );
			trace.frame( 3, false );
			trace.level_start( 1800.0, 12 );
			trace.frame( 12, false );
			trace.cm_timer_start( 14 );
			trace.cm_timer_start( 99 );

			// one record: its times, ticks, map and printed line.
			if( trace.count( ) != 1 || trace.finished( ) != 1 )
				return false;

			const load_record_t& first = trace.record( 0 );
			if( !first.m_marked || first.m_level_end_ms != 10.0 || first.m_map_loaded_ms != 500.0 ||
			    first.m_level_start_ms != 800.0 )
				return false;

			if( first.m_frames != 4 || first.m_map_loaded_tick != 3 || first.m_level_start_tick != 12 ||
			    first.m_cm_start_tick != 14 || first.m_load_tick != 402 )
				return false;

			if( std::strcmp( first.m_map, "sp_a1_intro3" ) != 0 )
				return false;

			char line[ 256 ];
			format_load_record( first, 1, line, sizeof( line ) );

			if( std::strcmp( line, "load 1 sp_a1_intro3: total 800.0 ms, level_end 10.0, map_loaded 500.0, frames 4, "
			                       "ticks 3 12, cm_start 14, old level ticks 400 402, load began at 402" ) != 0 )
				return false;

			return true;
		}

		// without a mark the level shutting down starts the clock.
		bool unmarked_load_traced( LoadTrace& trace ) {
			char line[ 256 ];

			// a level_start without a load in progress is not a load.
			trace.level_start( 1900.0, 20 );

			if( trace.finished( ) != 1 )
				return false;

			// unmarked: the level shutting down starts the clock.
			trace.level_end( 2000.0, 77 );
			trace.map_loaded( 2250.0, "sp_a1_intro4", 0 );
			trace.level_start( 2400.0, 5 );

			const load_record_t& second = trace.record( 1 );
			if( second.m_marked || second.m_level_end_ms != 0.0 || second.m_level_start_ms != 400.0 ||
			    second.m_cm_start_tick != -1 || second.m_start_tick != -1 || second.m_level_end_tick != 77 ||
			    second.m_load_tick != -1 )
				return false;

			format_load_record( second, 2, line, sizeof( line ) );

			if( !std::strstr( line, ", unmarked" ) )
				return false;

			return true;
		}

		// a level that shuts down before any frame loads begins the load there.
		bool early_shutdown_traced( LoadTrace& trace ) {
			trace.mark( 2500.0, 90 );
			trace.frame( 92, false );
			trace.level_end( 2510.0, 92 );
			trace.frame( 0, true );
			trace.map_loaded( 2600.0, "sp_a1_intro4", 0 );
			trace.level_start( 2700.0, 94 );

			if( trace.record( 2 ).m_load_tick != 92 )
				return false;

			return true;
		}

		// the ring keeps only the newest records.
		bool load_ring_keeps_newest( LoadTrace& trace ) {
			for( int load = 0; load < 40; ++load ) {
				trace.mark( 3000.0 + load, 0 );
				trace.map_loaded( 3000.5 + load, "x", 0 );
				trace.level_start( 3001.0 + load, load );
			}

			if( trace.count( ) != LoadTrace::max_records || trace.finished( ) != 43 ||
			    trace.record( LoadTrace::max_records - 1 ).m_level_start_tick != 39 )
				return false;

			trace.clear( );
			return trace.count( ) == 0 && trace.finished( ) == 0;
		}

		// what the load trace records, over several loads.
		bool test_load_trace( ) {
			LoadTrace trace;

			// one trace through a marked load, unmarked ones, and more loads than it keeps.
			return marked_load_traced( trace ) && unmarked_load_traced( trace ) && early_shutdown_traced( trace ) &&
			       load_ring_keeps_newest( trace );
		}

		// the loading screen cvars come as complete console lines.
		bool test_load_screen_delays( ) {
			char line[ 48 ];

			if( !format_cvar_command( "ui_loadingscreen_fadein_time", "0", line, sizeof( line ) ) ||
			    std::strcmp( line, "ui_loadingscreen_fadein_time 0" ) != 0 )
				return false;

			return !format_cvar_command( "ui_loadingscreen_mintransition_time", "1.000000", line, 20 ) &&
			       load_screen_delay_count == 3;
		}

		// load_uncap: lifted while a load runs, the player's exact value
		// back when it ends, the row goes off or something else set fps_max.
		bool test_load_uncap( ) {
			using action_t = load_uncap_action_t;
			if( load_uncap_step( false, true, true, false ) != action_t::lift ||
			    load_uncap_step( false, true, false, false ) != action_t::none ||
			    load_uncap_step( false, false, true, false ) != action_t::none ||
			    load_uncap_step( false, true, true, true ) != action_t::none )
				return false;

			// lifted: kept through the load, back at its end or with the row off.
			if( load_uncap_step( true, true, true, false ) != action_t::none ||
			    load_uncap_step( true, true, false, false ) != action_t::restore ||
			    load_uncap_step( true, false, true, false ) != action_t::restore ||
			    load_uncap_step( true, true, true, true ) != action_t::none )
				return false;

			// the exact text comes back, once.
			LoadUncapValue value;

			if( value.restore( 0.0f ) || !value.lift( "300.5", 300.5f ) || !value.lifted( ) || value.lift( "1", 1.0f ) )
				return false;

			const char* back = value.restore( 0.0f );
			if( !back || std::strcmp( back, "300.5" ) != 0 || value.lifted( ) || value.restore( 0.0f ) )
				return false;

			// already uncapped: nothing to lift. set by someone else meanwhile:
			// theirs stays. a value that doesn't fit is never lifted.
			if( value.lift( "0", 0.0f ) || value.lifted( ) || !value.lift( "60", 60.0f ) || value.restore( 144.0f ) ||
			    value.lifted( ) )
				return false;

			return !value.lift( "this text is far too long to be an fps_max value", 1.0f ) && !value.lifted( );
		}

		// libvstdlib.so of build 27196539 at 0x1d730, 0x21d48 and 0x217d0 (docs/re/loads.md). Windows has none of them.
		bool worker_pause_signatures( ) {
			using pool_t = sdk::CThreadPool;

			static constexpr std::uint8_t suspend[]{
			    0x55, 0x89, 0xe5, 0x57, 0x56, 0x53, 0x83, 0xec, 0x28, 0x8b, 0x5d, 0x08, 0x8d, 0x83, 0x28, 0x01, 0x00, 0x00, 0x50,
			    0x89, 0x45, 0xe4, 0xe8, 0xfc, 0xff, 0xff, 0xff, 0x8b, 0xbb, 0x4c, 0x01, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x85, 0xff,
			    0x0f, 0x85, 0xc0, 0x00, 0x00, 0x00, 0x8b, 0x83, 0x20, 0x01, 0x00, 0x00, 0x31, 0xf6, 0x85, 0xc0, 0x0f, 0x8e, 0xb0,
			    0x00, 0x00, 0x00, 0x8d, 0x74, 0x26, 0x00, 0x6a, 0x01, 0x6a, 0x00, 0x6a, 0x01, 0x8b, 0x83, 0x14, 0x01, 0x00, 0x00,
			    0xff, 0x34, 0xb0, 0xe8 };
			static constexpr std::uint8_t sleep[]{
			    0x83, 0xec, 0x08, 0x6a, 0x64, 0x8b, 0x87, 0xc0, 0x02, 0x00, 0x00, 0x05, 0xac, 0x00, 0x00, 0x00, 0x50, 0xe8,
			    0xfc, 0xff, 0xff, 0xff, 0x83, 0xc4, 0x10, 0x84, 0xc0, 0x74, 0x4b, 0x83, 0xec, 0x08, 0x6a, 0x00, 0x57, 0xe8 };
			static constexpr std::uint8_t take[]{
			    0x55, 0x57, 0x56, 0x53, 0x83, 0xec, 0x58, 0x8b, 0x44, 0x24, 0x6c, 0x05, 0x88, 0x00, 0x00, 0x00, 0x89, 0x44, 0x24,
			    0x30, 0x50, 0xe8, 0xfc, 0xff, 0xff, 0xff, 0x8b, 0x44, 0x24, 0x70, 0x83, 0xc4, 0x10, 0x8b, 0x80, 0x80, 0x00, 0x00,
			    0x00, 0x85, 0xc0, 0x0f, 0x84, 0xbe, 0x01, 0x00, 0x00, 0x8b, 0x7c, 0x24, 0x60, 0x83, 0xe8, 0x01, 0x89, 0x87, 0x80,
			    0x00, 0x00, 0x00, 0x0f, 0x84 };

			const Signature pause = pool_t::SuspendExecution.signature( );
			if( !os::linux_build )
				return !pause.ported( ) && !pool_t::thread_sleep.ported( ) && !pool_t::take_job.ported( );

			return fits_recorded( pause, suspend, 6 ) && fits_recorded( pool_t::thread_sleep, sleep ) &&
			       fits_recorded( pool_t::take_job, take );
		}

		// a queue, and what the fix asked of its event and its lock: s(et), r(eset), l(ock) and u(nlock).
		sdk::job_queue_t g_queue{ };
		std::string      g_queue_calls;

		template < char letter >
		bool __fastcall note_event( sdk::CThreadEvent* event ) {
			g_queue_calls += event == &g_queue.m_filled ? letter : '?';
			return true;
		}

		template < char letter >
		void __fastcall note_mutex( sdk::CThreadMutex* mutex ) {
			g_queue_calls += mutex == &g_queue.m_mutex ? letter : '?';
		}

		// the queue with this many jobs, once its threads may sleep again.
		std::string calls_to_sleep( int jobs, const worker_event_functions_t& functions ) {
			g_queue.m_count = jobs;
			g_queue_calls.clear( );
			let_threads_sleep( g_queue, functions );

			return g_queue_calls;
		}

		// wake_workers: one Set wakes one thread. afterwards the event is reset under the queue's lock, but stays set for
		// a job that came during the pause.
		bool test_wake_workers( ) {
			using event_fn_t = decltype( worker_event_functions_t::m_set );
			using mutex_fn_t = decltype( worker_event_functions_t::m_lock );

			worker_event_functions_t functions;
			functions.m_set   = reinterpret_cast< event_fn_t >( &note_event< 's' > );
			functions.m_reset = reinterpret_cast< event_fn_t >( &note_event< 'r' > );
			functions.m_lock  = reinterpret_cast< mutex_fn_t >( &note_mutex< 'l' > );
			if( functions.found( ) )
				return false;

			functions.m_unlock = reinterpret_cast< mutex_fn_t >( &note_mutex< 'u' > );
			g_queue_calls.clear( );
			wake_threads( g_queue, 3, functions );

			return functions.found( ) && g_queue_calls == "sss" && calls_to_sleep( 0, functions ) == "lru" &&
			       calls_to_sleep( 1, functions ) == "lu" && worker_pause_signatures( );
		}

		// -- what a demo says of the frame queue --

		// a player who asked for two frames in flight, and the last frame's way to the render thread.
		struct frame_queue_t {
			bool         m_works{ true };
			frame_flip_t m_flip{ frame_flip_t::unseen };

			void report( Report& report ) const {
				report_flip( report, m_works, m_flip, 2 );
			}

			// after a frame that ended in this thread mode, with or without the ring.
			std::string after( int thread_mode, bool ring ) {
				m_flip = flip_of( thread_mode, ring );

				return states_of( *this )[ "frame_queue_depth" ];
			}
		};

		// the row stays at two while the frames go another way, and back, without a change of the settings.
		bool test_frame_queue_state( ) {
			frame_queue_t queue;
			const bool    unseen = states_of( queue )[ "frame_queue_depth" ] == "unknown frames=unknown asked=2";

			// the ring runs, the profiler or a third context that couldn't be made keeps a frame off it, and it runs again.
			const bool ring   = queue.after( 2, true ) == "queued frames=2 asked=2";
			const bool engine = queue.after( 2, false ) == "queued frames=1 asked=2";
			const bool again  = queue.after( 2, true ) == "queued frames=2 asked=2";

			// a load renders on the game's own thread.
			const bool synchronous = queue.after( 0, false ) == "synchronous frames=0 asked=2";

			queue.m_works      = false;
			const bool missing = states_of( queue )[ "frame_queue_depth" ] == "unavailable frames=unknown asked=2";

			return unseen && ring && engine && again && synchronous && missing;
		}

		constexpr test_t tests[]{
		    { "fixes_load_trace", test_load_trace },
		    { "fixes_load_uncap", test_load_uncap },
		    { "fixes_wake_workers", test_wake_workers },
		    { "fixes_load_screen_delays", test_load_screen_delays },
		    { "queued_frames_signatures", test_queued_frames_signatures },
		    { "queued_frames_state", test_frame_queue_state },
		    { "fixes_off_outside_the_game", test_fixes_off_outside_the_game },
		    { "fixes_performance_rows", test_performance_rows },
		    { "fixes_stock_cm_timer", test_stock_cm_timer },
		    { "fixes_help_text", test_help_text },
		    { "fixes_dialogue_mute_row", test_dialogue_mute_row },
		};
	}

	const add_tests_t add{ tests };
}
