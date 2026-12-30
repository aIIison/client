#include "demo_stamps.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "config.h"
#include "coop/coop_link.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/key_runs.h"
#include "demos.h"
#include "engine_demo_recorder.h"
#include "feature_table.h"
#include "fps/frametime_uncap.h"
#include "fullgame/fullgame.h"
#include "game_options/cvar_rows.h"
#include "game_options/portal_funnel.h"
#include "hud/hud.h"
#include "latency/frame_limiter.h"
#include "loading/load_uncap.h"
#include "menus/game_menu.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "os.h"
#include "run/run_mode.h"
#include "settings/feature_settings.h"
#include "settings/values_by_place.h"
#include "stability/entity_serials.h"
#include "text.h"
#include "version.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

// what the client writes into every demo it records, for verifiers.
namespace p2sr::demos {
	namespace {
		Client& client_of( void* context ) {
			return *static_cast< Client* >( context );
		}

		// -- the session --

		// the mode, the badge and every row.
		void stamp_state( void* context, stamp_state_t& state ) {
			Client&          client = client_of( context );
			const run_mode_t mode   = client.mode( );

			state.m_mode       = mode;
			state.m_run_status = client.run_status( );
			state.m_badge      = client.get< run_mode::RunMode >( ).badge( );

			// each row: its value, whether it installed and whether it acts now.
			for( std::size_t index = 0; index < feature_count( ); ++index ) {
				const auto       row     = static_cast< feature_t >( index );
				stamp_feature_t& feature = state.m_features[ index ];

				feature = { client.feature( row ), client.feature_available( row ), client.feature_active( row ) };
			}

			// the funnel row also acts in a challenge mode run, as the rules allow.
			const auto       funnel_row = static_cast< std::size_t >( game_options::PortalFunnel::which( ) );
			const bool       challenge  = client.game_state( ).m_challenge_mode;
			stamp_feature_t& funnel     = state.m_features[ funnel_row ];

			funnel.m_run_allowed = mode == run_mode_t::run && game_options::funnel_run_allowed( challenge );

			if( funnel.m_run_allowed && funnel.m_value != 0 )
				funnel.m_active = true;
		}

		void stamp_reports( void* context, Report& report ) {
			client_of( context ).report( report );
		}

		// every loaded native mod's library, for the record of loaded plugins.
		void stamp_native_mods( void* context, std::vector< stamp_mod_t >& loaded ) {
			for( const mods::native_mod_t& mod : client_of( context ).get< mods::ModLoader >( ).native_mods( ) )
				loaded.push_back( { mod.m_id, mod.m_library } );
		}

		void add_modpack( void* packs, const std::string& name, const std::string& manifest_hash ) {
			stamp::modpack_t pack{ };
			pack.m_name = name;
			parse_hex( manifest_hash.c_str( ), manifest_hash.size( ), pack.m_manifest.data( ),
			           pack.m_manifest.size( ) );

			static_cast< std::vector< stamp::modpack_t >* >( packs )->push_back( std::move( pack ) );
		}

		// the mounted modpacks, each with its manifest's hash.
		void stamp_modpacks( void* context, std::vector< stamp::modpack_t >& packs ) {
			client_of( context ).get< modpacks::Modpacks >( ).visit_mounted( &add_modpack, &packs );
		}

		// the loaded content mods, each with its files' hash.
		void stamp_content_mods( void* context, std::vector< stamp::content_mod_t >& content ) {
			for( const mods::content_mod_t& mod : client_of( context ).get< mods::ModLoader >( ).content_mods( ) ) {
				stamp::content_mod_t stamp{ mod.m_id, mod.m_approved };
				parse_hex( mod.m_hash.c_str( ), mod.m_hash.size( ), stamp.m_hash.data( ), stamp.m_hash.size( ) );
				content.push_back( std::move( stamp ) );
			}
		}

		// their HUD elements on the screen; none while the HUD is off.
		void stamp_content_hud( void* context, std::vector< stamp::content_element_t >& elements ) {
			Client& client = client_of( context );

			if( !client.get< hud::Hud >( ).on( ) )
				return;

			for( const mods::content_element_t& element : client.get< mods::ModLoader >( ).content_elements( ) ) {
				char place[ 64 ];
				std::snprintf( place, sizeof( place ), "%s at %.4f %.4f", hud::anchor_name( element.m_anchor ),
				               static_cast< double >( element.m_x ), static_cast< double >( element.m_y ) );
				elements.push_back( { element.m_id, place } );
			}
		}

		// the fullgame timer's run, and whether a partner's client was sent it.
		void stamp_run( void* context, stamp_run_t& run ) {
			Client&                client = client_of( context );
			const fullgame::Timer& timer  = client.get< fullgame::Timer >( );

			run = stamp_of( timer, client.game_state( ), client.get< coop::Link >( ).sent_run( timer.run_id( ) ) );
		}

		// the save a fullgame run starts from; false when it starts from none.
		bool stamp_run_save( void* context, stamp_run_save_t& save ) {
			Client&                         client = client_of( context );
			const fullgame::Timer&          timer  = client.get< fullgame::Timer >( );
			const fullgame::start_choice_t& choice = timer.start_choice( );

			if( !timer.category( ).m_start_choice || !choice.m_save )
				return false;

			save.m_start = choice.m_id;
			save.m_ticks = fullgame::start_ticks( timer.category( ), choice );
			save.m_file  = std::string{ choice.m_save } + ".sav";
			save.m_hash  = SaveRedirect::loaded_save( ).hash_of( Client::run_saves_folder( ) + "/" + save.m_file );

			return true;
		}

		// -- the timing --

		void stamp_frame( void* context, stamp_frame_t& frame ) {
			Client&                client      = client_of( context );
			EngineBridge&          engine      = client.game( );
			const FrametimeUncap&  frame_times = client.get< FrametimeUncap >( );
			const LoadUncap&       load_uncap  = client.get< LoadUncap >( );
			const fullgame::Timer& timer       = client.get< fullgame::Timer >( );

			// this frame, as the engine has it.
			frame.m_times_known = frame_times.frame_times( frame.m_passed, frame.m_counted );

			// what the next ones are counted under.
			stamp::frame_setup_t& setup = frame.m_setup;

			setup.m_cap_known    = load_uncap.cap( setup.m_cap );
			setup.m_cap_lifted   = load_uncap.lifted( );
			setup.m_limits_known = frame.m_times_known;
			setup.m_floor        = !frame_times.uncapped( );
			setup.m_step         = engine.rush( ).fixed_step( );
			setup.m_pacing       = static_cast< float >( client.get< FrameLimiter >( ).forced_pace_interval( ) );

			// a pause: what it adds up to, by the server and by the timer.
			frame.m_pause_counts = { engine.idle_ticks( ), timer.wakeup_paused_ticks( ) };
			frame.m_pauses_count = timer.counts_pauses( );
			frame.m_pause_cause  = client.game_state( ).m_paused ? client.get< menu::GameMenu >( ).pause_cause( ) : nullptr;
		}

		// -- the level and the commands --

		// what the server says, a guest's client doesn't hear.
		void stamp_sight( void* context, gameplay_sight_t& sight ) {
			constexpr const char* guest_reason{ "a guest doesn't see the server" };
			constexpr const char* hook_reason{ "the client didn't find it in this version of the game" };

			Client&       client = client_of( context );
			const Events& events = client.events( );
			sight.m_role         = client.game_state( ).m_coop_role;

			if( sight.m_role == coop_role_t::guest ) {
				sight.m_inputs     = guest_reason;
				sight.m_portals    = guest_reason;
				sight.m_crouch_fly = guest_reason;
				return;
			}

			sight.m_inputs     = events.available( event_t::entity_input ) ? nullptr : hook_reason;
			sight.m_crouch_fly = events.available( event_t::crouch_fly ) ? nullptr : hook_reason;
			sight.m_portals    = events.available( event_t::portal_placed )
			                         ? client.game( ).gameplay( ).portals_problem( )
			                         : hook_reason;
		}

		void stamp_command_sight( void* context, const char*& problem, const char*& refusals_problem ) {
			const CommandWatch& watch = client_of( context ).game( ).command_watch( );

			problem          = watch.problem( );
			refusals_problem = watch.refusals_problem( );
		}

		// -- the settings --

		// the rows whose value comes from the place the player is in.
		void stamp_places( void* context, std::vector< stamp::place_t >& places ) {
			Client&                    client = client_of( context );
			Config&                    config = client.config( );
			settings::FeatureSettings& rows   = client.get< settings::FeatureSettings >( );

			for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
				const settings::exception_t* place = rows.holding_here( setting );

				if( place )
					places.push_back( settings::ValuesByPlace::stamp( config, rows, setting, place, { } ) );
			}
		}

		void stamp_ready_actions( void* context, std::vector< stamp::MessageWriter >& actions ) {
			const custom_actions::CustomActions& list = client_of( context ).get< custom_actions::CustomActions >( );

			for( const custom_actions::ready_action_t& action : list.ready( ) )
				actions.push_back( stamp::custom_action( action.m_id, action.m_text ) );
		}

		// only a run's demos have to prove anything.
		void demo_incomplete( void* context ) {
			Client& client = client_of( context );

			if( client.mode( ) == run_mode_t::run )
				client.ui( ).toast( "This recording is missing some verification data. Demos says which demo.",
				                    toast_t::warning );
		}
	}

	// -- in and out --

	void DemoStamps::install( ) {
		if( !install( client_sources( ) ) ) {
			fail( "there is no room for its event listeners" );
			return;
		}

		m_hears_game = true;
		listen_to_scripts( );
		listen_to_gameplay( );

		// what the console does, from the first command on: a recording has what led to its level's start.
		game( ).command_watch( ).listen( member_callback< &DemoStamps::command_ran >, this );
	}

	// the texts the game compiles its scripts from.
	void DemoStamps::listen_to_scripts( ) {
		ScriptCompiler::listener_t listener{ };
		listener.m_made    = member_callback< &DemoStamps::script_machine_made >;
		listener.m_gone    = member_callback< &DemoStamps::script_machine_gone >;
		listener.m_input   = member_callback< &DemoStamps::script_input >;
		listener.m_context = this;

		game( ).script_compiler( ).listen( listener );
	}

	// what happens in the level.
	void DemoStamps::listen_to_gameplay( ) {
		GameplayWatch::listener_t listener{ };
		listener.m_listens    = member_callback< &DemoStamps::recording >;
		listener.m_input      = member_callback< &DemoStamps::entity_input >;
		listener.m_portal     = member_callback< &DemoStamps::portal_seen >;
		listener.m_crouch_fly = member_callback< &DemoStamps::crouch_fly_seen >;
		listener.m_finish     = member_callback< &DemoStamps::challenge_finished >;
		listener.m_context    = this;

		game( ).gameplay( ).listen( listener );

		EntitySerials& serials = get< PreventEhm >( ).serials( );
		serials.set_applied_listener( member_callback< &DemoStamps::serial_applied >, this );
	}

	void DemoStamps::leave_game( ) {
		if( !m_hears_game )
			return;

		game( ).script_compiler( ).listen( { } );
		game( ).gameplay( ).listen( { } );
		game( ).command_watch( ).listen( nullptr, nullptr );
		get< PreventEhm >( ).serials( ).set_applied_listener( nullptr, nullptr );

		m_hears_game = false;
	}

	// a feature's value, the HUD's or the mode.
	void DemoStamps::follow( ) {
		content_hud_changed( );
		state_changed( );
	}

	// -- what it asks of the client --

	stamps_sources_t DemoStamps::client_sources( ) const {
		stamps_sources_t sources{ };
		sources.m_context = &client( );

		// what they follow, and where they write.
		sources.m_events = &events( );
		sources.m_sink   = &get< EngineDemoRecorder >( );

		// a signature is added on the worker that then moves the file into its folder.
		sources.m_files = &get< Demos >( ).files( );

		// the client and the game.
		const auto library = os::module_containing( reinterpret_cast< const void* >( &version ) );

		sources.m_version        = version( );
		sources.m_client_library = os::module_path( library );
		sources.m_binaries       = { sources.m_client_library, os::executable_path( ) };
		sources.m_game_root      = &Client::game_root;
		sources.m_server_plugin  = &EngineBridge::server_plugin;

		// the game's files and scripts.
		sources.m_client_folder   = client( ).user_data( );
		sources.m_mounted         = engine_callback< &EngineBridge::search_paths, &SearchPaths::mounted >;
		sources.m_scripts_problem = engine_callback< &EngineBridge::script_compiler, &ScriptCompiler::problem >;

		// what runs in this session.
		sources.m_state       = &stamp_state;
		sources.m_report      = &stamp_reports;
		sources.m_test_mode   = component_callback< &run_mode::RunMode::test_mode >;
		sources.m_native_mods = &stamp_native_mods;
		sources.m_modpacks    = &stamp_modpacks;

		// the content mods, and what they show on the HUD.
		sources.m_content_mods = &stamp_content_mods;
		sources.m_content_hud  = &stamp_content_hud;

		// the fullgame run, and the save it starts from.
		sources.m_run      = &stamp_run;
		sources.m_run_save = &stamp_run_save;

		// how long each frame is, and what a pause is to the fullgame timer.
		sources.m_frame = &stamp_frame;

		// what happens in the level.
		sources.m_sight      = &stamp_sight;
		sources.m_look_again = engine_callback< &EngineBridge::gameplay, &GameplayWatch::look_again >;

		// what the player and the client do.
		sources.m_command_sight = &stamp_command_sight;

		// the settings.
		sources.m_places        = &stamp_places;
		sources.m_ready_actions = &stamp_ready_actions;
		sources.m_settings      = crosshair_settings( client( ) );

		sources.m_incomplete = &demo_incomplete;

		return sources;
	}

	// -- a command --

	void DemoStamps::command_ran( const seen_command_t& command ) {
		seen_command_t seen = command;

		// a key's bind looks like any other command.
		if( seen.m_source.m_origin == command_origin_t::unknown )
			seen.m_source = get< custom_actions::KeyRuns >( ).key_source( seen.m_text );

		if( seen.m_ran ) {
			command_seen( seen, nullptr );
			return;
		}

		// why didn't it run?
		const bool  guest = client( ).game_state( ).m_coop_role == coop_role_t::guest;
		float       cheats{ };
		const bool  known   = client( ).variable_value( "sv_cheats", cheats );
		const char* refusal = stamp::refusal_text( seen.m_flags, guest, !known || cheats != 0.0f );

		command_seen( seen, refusal );
	}
}
