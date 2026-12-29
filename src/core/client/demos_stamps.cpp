#include "demos_part.h"

#include "config.h"
#include "coop_part.h"
#include "feature_table.h"
#include "folders.h"
#include "fps/frametime_uncap.h"
#include "fullgame/fullgame.h"
#include "game_options/portal_funnel.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "latency/frame_limiter.h"
#include "loading/load_uncap.h"
#include "menus_part.h"
#include "mods_part.h"
#include "os.h"
#include "run_part.h"
#include "settings_part.h"
#include "stability/entity_serials.h"
#include "text.h"
#include "version.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// what the client writes into every demo it records, for verifiers.
namespace p2sr {

	namespace {
		void add_modpack( void* packs, const std::string& name, const std::string& manifest_hash ) {
			demos::stamp::modpack_t pack{ };
			pack.m_name = name;
			parse_hex( manifest_hash.c_str( ), manifest_hash.size( ), pack.m_manifest.data( ),
			           pack.m_manifest.size( ) );

			static_cast< std::vector< demos::stamp::modpack_t >* >( packs )->push_back( std::move( pack ) );
		}

		// "<choice>.png", the extension in any case.
		bool picture_of( const std::string& name, const std::string& choice ) {
			if( name.size( ) != choice.size( ) + 4 || name.compare( 0, choice.size( ), choice ) != 0 )
				return false;

			return equal_without_case( name.c_str( ) + choice.size( ), ".png" );
		}

		// the crosshair's picture. a missing one is listed by its name all the same.
		void add_picture( const std::filesystem::path& folder, const std::string& choice,
		                  std::vector< demos::setting_file_t >& files ) {
			if( choice.empty( ) )
				return;

			// look for it in the folder.
			std::error_code                     error;
			std::filesystem::directory_iterator entry{ folder, error };

			for( std::filesystem::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
				const std::string name = path_text( entry->path( ).filename( ) );

				if( !picture_of( name, choice ) )
					continue;

				files.push_back( { name, entry->path( ).u8string( ) } );
				return;
			}

			// it isn't there.
			const std::string name = choice + ".png";
			files.push_back( { name, ( folder / std::filesystem::u8path( name ) ).u8string( ) } );
		}

		// the portal indicator's picture set: a folder of one picture for each side and state.
		void add_picture_set( const std::filesystem::path& folder, const std::string& choice,
		                      std::vector< demos::setting_file_t >& files ) {
			if( choice.empty( ) )
				return;

			const std::filesystem::path set = folder / std::filesystem::u8path( choice );

			for( const auto& side : crosshair::set_files ) {
				for( const char* file : side )
					files.push_back( { choice + "/" + file, ( set / file ).u8string( ) } );
			}
		}
	}

	void DemosPart::install_stamps( ) {
		// the client's demos stay in the user data folder.
		m_demo_folder = ( std::filesystem::u8path( m_client->user_data( ) ) / "demos" ).u8string( );
		m_demo_recorder.connect( &m_client->game( ).m_engine, m_demo_folder + "/" + demos::recording_folder );

		// the stamps listen before the demos, so a run's end is in the demo before its recording stops.
		const bool installed = m_demo_stamps.install( stamp_sources( ) );

		m_client->require( installed, "demo stamps unavailable: no room for their event listeners" );

		// the texts the game compiles its scripts from.
		ScriptCompiler::listener_t scripts{ };
		scripts.m_made    = member_callback< &demos::DemoStamps::script_machine_made >;
		scripts.m_gone    = member_callback< &demos::DemoStamps::script_machine_gone >;
		scripts.m_input   = member_callback< &demos::DemoStamps::script_input >;
		scripts.m_context = &m_demo_stamps;

		if( !installed )
			return;

		m_client->game( ).m_engine.script_compiler( ).listen( scripts );
		listen_to_gameplay( );
		listen_to_commands( );
	}

	// what happens in the level.
	void DemosPart::listen_to_gameplay( ) {
		GameplayWatch::listener_t listener{ };
		listener.m_listens    = member_callback< &demos::DemoStamps::recording >;
		listener.m_input      = member_callback< &demos::DemoStamps::entity_input >;
		listener.m_portal     = member_callback< &demos::DemoStamps::portal_seen >;
		listener.m_crouch_fly = member_callback< &demos::DemoStamps::crouch_fly_seen >;
		listener.m_finish     = member_callback< &demos::DemoStamps::challenge_finished >;
		listener.m_context    = &m_demo_stamps;

		m_client->game( ).m_engine.gameplay( ).listen( listener );

		EntitySerials& serials = m_client->get< PreventEhm >( ).serials( );
		serials.set_applied_listener( member_callback< &demos::DemoStamps::serial_applied >, &m_demo_stamps );
	}

	// what the console does, from the first command on: a recording has what led to its level's start.
	void DemosPart::listen_to_commands( ) {
		m_client->game( ).m_engine.command_watch( ).listen( demos_callback< &DemosPart::command_seen >, m_client );
	}

	void DemosPart::remove_stamps( ) {
		GamePart& game = m_client->game( );
		game.m_engine.script_compiler( ).listen( { } );
		game.m_engine.gameplay( ).listen( { } );
		game.m_engine.command_watch( ).listen( nullptr, nullptr );
		m_client->get< PreventEhm >( ).serials( ).set_applied_listener( nullptr, nullptr );

		m_demo_stamps.remove( );
	}

	demos::stamps_sources_t DemosPart::stamp_sources( ) {
		demos::stamps_sources_t sources{ };
		sources.m_context = m_client;

		// what they follow, and where they write.
		sources.m_events = &m_client->events( );
		sources.m_sink   = &m_demo_recorder;

		// a signature is added on the worker that then moves the file into its folder.
		sources.m_files = &m_demos.files( );

		// the client and the game.
		const auto library = os::module_containing( reinterpret_cast< const void* >( &version ) );

		sources.m_version        = version( );
		sources.m_client_library = os::module_path( library );
		sources.m_binaries       = { sources.m_client_library, os::executable_path( ) };
		sources.m_game_root      = &Client::game_root;
		sources.m_server_plugin  = &EngineBridge::server_plugin;

		// the game's files and scripts.
		sources.m_client_folder   = m_client->user_data( );
		sources.m_mounted         = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::search_paths, &SearchPaths::mounted >;
		sources.m_scripts_problem = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::script_compiler, &ScriptCompiler::problem >;

		// what runs in this session.
		sources.m_state       = demos_callback< &DemosPart::stamp_state >;
		sources.m_test_mode   = member_callback< &Client::run, &RunPart::m_run_mode, &run_mode::RunMode::test_mode >;
		sources.m_native_mods = demos_callback< &DemosPart::stamp_native_mods >;
		sources.m_modpacks    = demos_callback< &DemosPart::stamp_modpacks >;

		// the content mods, and what they show on the HUD.
		sources.m_content_mods = demos_callback< &DemosPart::stamp_content_mods >;
		sources.m_content_hud  = demos_callback< &DemosPart::stamp_content_hud >;

		// the fullgame run, and the save it starts from.
		sources.m_run      = demos_callback< &DemosPart::stamp_run >;
		sources.m_run_save = demos_callback< &DemosPart::stamp_run_save >;

		// how long each frame is, and what a pause is to the fullgame timer.
		sources.m_frame = demos_callback< &DemosPart::stamp_frame >;

		// what happens in the level.
		sources.m_sight      = demos_callback< &DemosPart::stamp_sight >;
		sources.m_look_again = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::gameplay, &GameplayWatch::look_again >;

		// what the player and the client do.
		sources.m_command_sight = demos_callback< &DemosPart::stamp_command_sight >;

		// the settings.
		sources.m_places   = demos_callback< &DemosPart::stamp_places >;
		sources.m_settings = stamp_settings( );

		sources.m_incomplete = demos_callback< &DemosPart::demo_incomplete >;

		return sources;
	}

	// only a run's demos have to prove anything.
	void DemosPart::demo_incomplete( ) {
		if( m_client->mode( ) == run_mode_t::run )
			m_client->ui( ).toast( "This recording is missing some verification data. Demos says which demo.",
			                       toast_t::warning );
	}

	// -- the session --

	// the mode, the badge and every row.
	void DemosPart::stamp_state( demos::stamp_state_t& state ) const {
		const run_mode_t mode = m_client->mode( );

		state.m_mode       = mode;
		state.m_run_status = m_client->run_status( );
		state.m_badge      = m_client->run( ).m_run_mode.badge( );

		// each row: its value, whether it installed and whether it acts now.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto              row     = static_cast< feature_t >( index );
			demos::stamp_feature_t& feature = state.m_features[ index ];

			feature = { m_client->feature( row ), m_client->feature_available( row ), m_client->feature_active( row ) };
		}

		// the funnel row also acts in a challenge mode run, as the rules allow.
		const auto              funnel_row = static_cast< std::size_t >( game_options::PortalFunnel::which( ) );
		const bool              challenge  = m_client->game_state( ).m_challenge_mode;
		demos::stamp_feature_t& funnel     = state.m_features[ funnel_row ];

		funnel.m_run_allowed = mode == run_mode_t::run && game_options::funnel_run_allowed( challenge );

		if( funnel.m_run_allowed && funnel.m_value != 0 )
			funnel.m_active = true;
	}

	// every loaded native mod's library, for the record of loaded plugins.
	void DemosPart::stamp_native_mods( std::vector< demos::stamp_mod_t >& loaded ) const {
		for( const mods::native_mod_t& mod : m_client->mods( ).m_mods.native_mods( ) )
			loaded.push_back( { mod.m_id, mod.m_library } );
	}

	// the mounted modpacks, each with its manifest's hash.
	void DemosPart::stamp_modpacks( std::vector< demos::stamp::modpack_t >& packs ) const {
		m_client->mods( ).m_modpacks.visit_mounted( &add_modpack, &packs );
	}

	// the loaded content mods, each with its files' hash.
	void DemosPart::stamp_content_mods( std::vector< demos::stamp::content_mod_t >& content ) const {
		for( const mods::content_mod_t& mod : m_client->mods( ).m_mods.content_mods( ) ) {
			demos::stamp::content_mod_t stamp{ mod.m_id, mod.m_approved };
			parse_hex( mod.m_hash.c_str( ), mod.m_hash.size( ), stamp.m_hash.data( ), stamp.m_hash.size( ) );
			content.push_back( std::move( stamp ) );
		}
	}

	// their HUD elements on the screen; none while the HUD is off.
	void DemosPart::stamp_content_hud( std::vector< demos::stamp::content_element_t >& elements ) const {
		if( !m_client->feature_active( feature_t::hud ) )
			return;

		for( const mods::content_element_t& element : m_client->mods( ).m_mods.content_elements( ) ) {
			char place[ 64 ];
			std::snprintf( place, sizeof( place ), "%s at %.4f %.4f", hud::anchor_name( element.m_anchor ),
			               static_cast< double >( element.m_x ), static_cast< double >( element.m_y ) );
			elements.push_back( { element.m_id, place } );
		}
	}

	// the fullgame timer's run, and whether a partner's client was sent it.
	void DemosPart::stamp_run( demos::stamp_run_t& run ) const {
		const fullgame::Timer& timer = m_client->get< fullgame::Timer >( );

		run = demos::stamp_of( timer, m_client->game_state( ), m_client->coop( ).m_coop_link.sent_run( timer.run_id( ) ) );
	}

	// the save a fullgame run starts from; false when it starts from none.
	bool DemosPart::stamp_run_save( demos::stamp_run_save_t& save ) const {
		const fullgame::Timer&          timer  = m_client->get< fullgame::Timer >( );
		const fullgame::start_choice_t& choice = timer.start_choice( );

		if( !timer.category( ).m_start_choice || !choice.m_save )
			return false;

		save.m_start = choice.m_id;
		save.m_ticks = fullgame::start_ticks( timer.category( ), choice );
		save.m_path  = Client::run_saves_folder( ) + "/" + choice.m_save + ".sav";

		return true;
	}

	// -- the timing --

	void DemosPart::stamp_frame( demos::stamp_frame_t& frame ) {
		EngineBridge&          engine      = m_client->game( ).m_engine;
		const FrametimeUncap&  frame_times = m_client->get< FrametimeUncap >( );
		const LoadUncap&       load_uncap  = m_client->get< LoadUncap >( );
		const fullgame::Timer& timer       = m_client->get< fullgame::Timer >( );

		// this frame, as the engine has it.
		frame.m_times_known = frame_times.frame_times( frame.m_passed, frame.m_counted );

		// what the next ones are counted under.
		demos::stamp::frame_setup_t& setup = frame.m_setup;

		setup.m_cap_known    = load_uncap.cap( setup.m_cap );
		setup.m_cap_lifted   = load_uncap.lifted( );
		setup.m_limits_known = frame.m_times_known;
		setup.m_floor        = !frame_times.uncapped( );
		setup.m_step         = engine.rush( ).fixed_step( );
		setup.m_pacing       = static_cast< float >( m_client->get< FrameLimiter >( ).forced_pace_interval( ) );

		// a pause: what it adds up to, by the server and by the timer.
		frame.m_pause_counts = { engine.idle_ticks( ), timer.wakeup_paused_ticks( ) };
		frame.m_pauses_count = timer.counts_pauses( );
		frame.m_pause_cause  = m_client->game_state( ).m_paused ? m_client->menus( ).pause_cause( ) : nullptr;
	}

	// -- the level --

	// what the server says, a guest's client doesn't hear.
	void DemosPart::stamp_sight( gameplay_sight_t& sight ) {
		constexpr const char* guest_reason{ "a guest doesn't see the server" };
		constexpr const char* hook_reason{ "the client didn't find it in this version of the game" };

		const Events& events = m_client->events( );
		sight.m_role         = m_client->game_state( ).m_coop_role;

		if( sight.m_role == coop_role_t::guest ) {
			sight.m_inputs     = guest_reason;
			sight.m_portals    = guest_reason;
			sight.m_crouch_fly = guest_reason;
			return;
		}

		sight.m_inputs     = events.available( event_t::entity_input ) ? nullptr : hook_reason;
		sight.m_crouch_fly = events.available( event_t::crouch_fly ) ? nullptr : hook_reason;
		sight.m_portals    = events.available( event_t::portal_placed )
		                         ? m_client->game( ).m_engine.gameplay( ).portals_problem( )
		                         : hook_reason;
	}

	// -- the commands --

	void DemosPart::stamp_command_sight( const char*& problem, const char*& refusals_problem ) {
		const CommandWatch& watch = m_client->game( ).m_engine.command_watch( );

		problem          = watch.problem( );
		refusals_problem = watch.refusals_problem( );
	}

	void DemosPart::command_seen( const seen_command_t& command ) {
		seen_command_t seen = command;

		// a key's bind looks like any other command.
		if( seen.m_source.m_origin == command_origin_t::unknown )
			seen.m_source = m_client->settings( ).key_source( seen.m_text );

		if( seen.m_ran ) {
			m_demo_stamps.command_seen( seen, nullptr );
			return;
		}

		// why didn't it run?
		const bool  guest = m_client->game_state( ).m_coop_role == coop_role_t::guest;
		float       cheats{ };
		const bool  known   = m_client->game( ).variable_value( "sv_cheats", cheats );
		const char* refusal = demos::stamp::refusal_text( seen.m_flags, guest, !known || cheats != 0.0f );

		m_demo_stamps.command_seen( seen, refusal );
	}

	// -- the settings --

	// the rows whose value comes from the place the player is in.
	void DemosPart::stamp_places( std::vector< demos::stamp::place_t >& places ) {
		Config&                    config = m_client->config( );
		settings::FeatureSettings& rows   = m_client->settings( ).m_feature_settings;

		for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
			const settings::exception_t* place = rows.holding_here( setting );

			if( place )
				places.push_back( Client::place_stamp( config, rows, setting, place, { } ) );
		}
	}

	// the crosshair's and the portal indicator's options, which the console doesn't have, and their pictures.
	demos::recorded_settings_t DemosPart::stamp_settings( ) {
		// where the values and the pictures come from.
		demos::recorded_settings_t settings{ };
		settings.m_context = m_client;
		settings.m_config  = &m_client->config( );
		settings.m_files   = demos_callback< &DemosPart::setting_files >;

		// in the order a demo records them.
		settings.m_names = {
		    // the crosshair.
		    crosshair::style_setting,
		    crosshair::size_setting,
		    crosshair::gap_setting,
		    crosshair::thickness_setting,
		    crosshair::outline_setting,
		    crosshair::resolution_setting,
		    crosshair::scaling_setting,
		    crosshair::colour_setting,
		    // the portal indicator.
		    crosshair::quickhud_style_setting,
		    crosshair::blue_setting,
		    crosshair::orange_setting,
		};

		return settings;
	}

	// the pictures a style setting chooses; any other setting has none.
	void DemosPart::setting_files( const char* setting, std::vector< demos::setting_file_t >& files ) {
		Config&                     config    = m_client->config( );
		const std::filesystem::path user_data = std::filesystem::u8path( m_client->user_data( ) );
		const std::filesystem::path folder    = user_data / crosshair::pictures_folder;

		if( std::strcmp( setting, crosshair::style_setting ) == 0 )
			add_picture( folder, crosshair::chosen_picture( config ), files );

		if( std::strcmp( setting, crosshair::quickhud_style_setting ) == 0 )
			add_picture_set( folder, crosshair::chosen_set( config ), files );
	}
}
