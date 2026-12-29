// the mods found, checked, loaded and unloaded, and the client's events on their way to them.
#include "mod_loader.h"

#include "client_ids.h"
#include "demos/plugin_data_host.h"
#include "files.h"
#include "folders.h"
#include "mod_events.h"
#include "mod_instance.h"
#include "os.h"
#include "sha256.h"

#include <algorithm>
#include <filesystem>
#include <type_traits>
#include <utility>

namespace p2sr::mods {
	namespace {
		namespace fs = std::filesystem;
	}

	ModLoader::ModLoader( ) : SelfAdding{ "mods", stage_t::mods } {
	}

	ModLoader::~ModLoader( ) = default;

	void ModLoader::remove( ) {
		stop( );
	}

	// -- the client's events --

	bool ModLoader::allowed( const instance_t& instance ) const noexcept {
		const bool practice_only = instance.m_manifest.m_run_status == mod_run_status_t::practice_only;
		return instance.m_initialised && ( !practice_only || m_mode == run_mode_t::practice );
	}

	void ModLoader::deliver( p2sr_event_t event, const void* payload ) const {
		const auto index = static_cast< std::size_t >( event );
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			if( !allowed( *instance ) )
				continue;

			for( const instance_t::listener_t& listener : instance->m_listeners[ index ] ) {
				if( listener.m_function )
					listener.m_function( listener.m_context, event, payload );
			}
		}
	}

	template < typename event_payload_t >
	void ModLoader::on_event( const event_payload_t& event ) {
		if constexpr( std::is_same_v< event_payload_t, mode_changed_event_t > )
			m_mode = event.m_mode;

		const auto converted = convert( event );
		deliver( static_cast< p2sr_event_t >( event_payload_t::type ), &converted );
	}

	template < typename event_payload_t >
	void ModLoader::listen( ) {
		const auto on_this = member_callback< &ModLoader::on_event< event_payload_t > >;
		m_services.m_events->add_listener< event_payload_t >( on_this, this );
	}

	// only registered while some loaded mod listens to frames.
	void ModLoader::on_frame( const frame_event_t& event ) {
		mirror_state( *event.m_state, m_state );

		p2sr_frame_event_t converted{ };
		converted.m_size       = sizeof( converted );
		converted.m_frame_time = event.m_frame_time;
		converted.m_frame      = event.m_frame;
		converted.m_state      = &m_state;
		deliver( P2SR_EVENT_FRAME, &converted );
	}

	void ModLoader::on_setting( setting_id_t setting ) {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			const std::vector< setting_id_t >& own = instance->m_settings;
			if( std::find( own.begin( ), own.end( ), setting ) == own.end( ) )
				continue;

			// copied: a listener may remove itself.
			const std::vector< instance_t::setting_listener_t > listeners = instance->m_setting_listeners;
			for( const instance_t::setting_listener_t& listener : listeners )
				listener.m_function( listener.m_context, setting );
		}
	}

	// the frame and entity-input events cost the game something on every frame or entity input, so the
	// loader listens to them only while a loaded mod does.
	void ModLoader::update_listeners( ) {
		bool frame{ };
		bool input{ };

		// what the loaded mods listen for.
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			frame = frame || instance->listens_to( P2SR_EVENT_FRAME );
			input = input || instance->listens_to( P2SR_EVENT_ENTITY_INPUT );
		}

		// the frames.
		Events&    events   = *m_services.m_events;
		const auto on_frame = member_callback< &ModLoader::on_frame >;
		if( frame != m_listening_frame ) {
			if( frame )
				frame = events.add_listener< frame_event_t >( on_frame, this );
			else
				events.remove_listener< frame_event_t >( on_frame, this );

			m_listening_frame = frame;
		}

		// the entity inputs.
		const auto on_input = member_callback< &ModLoader::on_event< entity_input_event_t > >;
		if( input != m_listening_input ) {
			if( input )
				input = events.add_listener< entity_input_event_t >( on_input, this );
			else
				events.remove_listener< entity_input_event_t >( on_input, this );

			m_listening_input = input;
		}
	}

	// a demo file takes data: each mod that asked writes its own start.
	void ModLoader::on_demo_data_start( ) {
		for( const std::unique_ptr< instance_t >& instance : m_mods ) {
			if( instance->m_demo_callback && allowed( *instance ) )
				instance->m_demo_callback( instance->m_demo_context );
		}
	}

	// -- starting --

	namespace {
		// the folders in <root>/mods, in name order.
		std::vector< std::string > mod_folders( const char* root ) {
			std::vector< std::string > names;
			std::error_code            error;
			const fs::path             mods = fs::u8path( std::string( root ? root : "" ) + "/mods" );

			if( root && fs::is_directory( mods, error ) ) {
				for( fs::directory_iterator entry{ mods, error }, end; !error && entry != end; entry.increment( error ) ) {
					const std::string name = path_text( entry->path( ).filename( ) );
					if( !name.empty( ) && entry->is_directory( error ) )
						names.push_back( name );
				}
			}

			std::sort( names.begin( ), names.end( ) );
			return names;
		}

		// whether <client>/mods and <user data>/mods are the same folder, as they are on Linux by default. one that can't
		// be opened counts as another folder.
		bool same_mods( const char* client, const char* user_data ) {
			if( !client || !user_data )
				return false;

			const fs::path  client_mods = fs::u8path( std::string( client ) + "/mods" );
			const fs::path  user_mods   = fs::u8path( std::string( user_data ) + "/mods" );
			std::error_code error;

			return fs::equivalent( client_mods, user_mods, error );
		}

		// what the log adds for a loaded content mod: its hash, by which it is approved.
		std::string content_note( const mod_status_t& status, const content_files_t& content ) {
			if( content.m_hash.empty( ) )
				return ", unverified: " + content.m_problem;

			return ( status.m_approved ? ", approved: " : ", not approved, so a run is unverified: " ) + content.m_hash;
		}
	}

	bool ModLoader::start( const mod_services_t& services ) {
		if( !services.m_events )
			return false;

		stop( );
		m_services     = services;
		m_mode         = services.m_mode;
		m_state        = { };
		m_state.m_size = sizeof( m_state );

		if( services.m_state )
			mirror_state( *services.m_state, m_state );

		// the entity inputs and the frames only while a mod listens (update_listeners).
		listen< map_loaded_event_t >( );
		listen< level_start_event_t >( );
		listen< level_end_event_t >( );
		listen< cm_timer_start_event_t >( );
		listen< cm_timer_stop_event_t >( );
		listen< player_spawn_event_t >( );
		listen< restart_event_t >( );
		listen< demo_start_event_t >( );
		listen< demo_stop_event_t >( );
		listen< mode_changed_event_t >( );
		listen< portal_placed_event_t >( );
		listen< cm_flags_event_t >( );
		listen< timer_start_event_t >( );
		listen< timer_split_event_t >( );
		listen< timer_reset_event_t >( );
		listen< timer_finish_event_t >( );

		if( services.m_config )
			services.m_config->add_listener( member_callback< &ModLoader::on_setting >, this );
		if( services.m_demo_data )
			services.m_demo_data->set_start_listener( member_callback< &ModLoader::on_demo_data_start >, this );

		m_started = true;

		// the mods in <client>/mods, then those in <user data>/mods, each in name order. when both are the same folder it
		// is read once, as the user's: a native mod of ours is still known by its hash.
		if( !same_mods( services.m_client_folder, services.m_user_data ) )
			m_client_mods = mod_folders( services.m_client_folder );

		for( const std::string& folder : m_client_mods )
			load( services.m_client_folder, folder, true );

		for( const std::string& folder : mod_folders( services.m_user_data ) )
			load( services.m_user_data, folder, false );

		return true;
	}

	// -- loading one mod --

	void ModLoader::load( const std::string& root, const std::string& folder_name, bool client_folder ) {
		mod_status_t status{ };
		status.m_id               = folder_name;
		status.m_enabled_at_start = true;
		status.m_first_party      = client_folder;

		const std::string          folder = root + "/mods/" + folder_name;
		std::string                text;
		mod_manifest_t             manifest;
		std::optional< refusal_t > refusal = read_manifest( root, folder_name, client_folder, manifest, status, text );
		const std::string          library = manifest.native( ) ? folder + "/" + native_library( manifest ) : std::string( );

		// before the switch, so a switched-off content mod still says whether it is approved.
		content_files_t content;
		if( !refusal && !manifest.native( ) )
			content = check_content( folder, text, status );

		if( !refusal )
			refusal = check_start( manifest, folder, library, status );
		if( refusal ) {
			refuse( status, *refusal );
			return;
		}

		// the UI shows the files that were hashed, not what the folder holds later.
		const std::string note = manifest.native( ) ? std::string( ) : content_note( status, content );
		if( !content.m_hash.empty( ) )
			hold_ui_files( folder, std::move( content.m_files ) );

		instance_t& instance = add_instance( manifest, folder, status );
		add_declared( instance );

		const std::string reason = manifest.native( ) ? start_library( instance, library ) : std::string( );
		if( !reason.empty( ) ) {
			// drop what it registered; init failing means no shutdown call.
			instance.m_slot.m_mod.m_shutdown = nullptr;
			unload( instance );
			status = instance.m_status;
			m_mods.pop_back( );
			refuse( status, { reason } );
			update_listeners( );

			return;
		}

		add_hud_elements( instance );

		instance.m_initialised     = true;
		instance.m_status.m_loaded = true;
		update_listeners( );

		// a demo recording now lists the library from here on.
		if( manifest.native( ) && m_services.m_demo_data )
			m_services.m_demo_data->libraries_changed( );

		instance.log( "", ( "loaded " + manifest.m_version + note ).c_str( ) );
	}

	ModLoader::instance_t& ModLoader::add_instance( const mod_manifest_t& manifest, const std::string& folder,
	                                                const mod_status_t& status ) {
		m_mods.push_back( std::make_unique< instance_t >( ) );
		instance_t& instance       = *m_mods.back( );
		instance.m_loader          = this;
		instance.m_slot.m_instance = &instance;
		instance.m_manifest        = manifest;
		instance.m_folder          = folder;
		instance.m_data_folder     = std::string( m_services.m_user_data ) + "/mod_data/" + manifest.m_id;
		instance.m_status          = status;

		std::error_code create_error;
		fs::create_directories( fs::u8path( instance.m_data_folder ), create_error );

		// what the mod sees of itself.
		p2sr_mod_t& mod   = instance.m_slot.m_mod;
		mod.m_size        = sizeof( p2sr_mod_t );
		mod.m_id          = instance.m_manifest.m_id.c_str( );
		mod.m_folder      = instance.m_folder.c_str( );
		mod.m_data_folder = instance.m_data_folder.c_str( );

		return instance;
	}

	void ModLoader::refuse( mod_status_t status, const refusal_t& refusal ) {
		std::string& why = refusal.m_error ? status.m_error : status.m_off;
		why              = refusal.m_reason;
		m_failed.push_back( status );
		if( m_services.m_log ) {
			const std::string line = "[p2sr] mod " + status.m_id + " not loaded: " + refusal.m_reason;
			m_services.m_log( m_services.m_log_context, line.c_str( ) );
		}
	}

	std::optional< ModLoader::refusal_t > ModLoader::read_manifest(
	    const std::string& root, const std::string& folder_name, bool client_folder, mod_manifest_t& manifest,
	    mod_status_t& status, std::string& text ) const {
		const std::string folder = root + "/mods/" + folder_name;
		std::string       error;
		if( !read_file( folder + "/mod.json", text ) )
			return refusal_t{ "no mod.json" };

		if( !parse_manifest( text.data( ), text.size( ), manifest, error ) )
			return refusal_t{ error };

		status.m_name          = manifest.m_name;
		status.m_version       = manifest.m_version;
		status.m_author        = manifest.m_author;
		status.m_description   = manifest.m_description;
		status.m_native        = manifest.native( );
		status.m_practice_only = manifest.m_run_status == mod_run_status_t::practice_only;

		if( manifest.m_id != folder_name )
			return refusal_t{ "the folder must be named after the mod id (" + manifest.m_id + ")" };

		if( client_id( manifest.m_id ) )
			return refusal_t{ "the id \"" + manifest.m_id + "\" is reserved for the client's own screens and data" };

		// a first-party mod keeps its id: the user's copy is refused, never loaded twice.
		const bool ours = std::find( m_client_mods.begin( ), m_client_mods.end( ), manifest.m_id ) !=
		                  m_client_mods.end( );
		if( ours && !client_folder )
			return refusal_t{ "a mod with the id \"" + manifest.m_id +
			                  "\" ships with the client; this copy stays off (remove it from " + root + "/mods)" };

		return std::nullopt;
	}

	// neither the manifest's run_status nor the client's own folder approves one: only its hash does.
	content_files_t ModLoader::check_content( const std::string& folder, const std::string& text,
	                                          mod_status_t& status ) const {
		const approved_content_t* given   = m_services.m_approved_content;
		const approved_content_t* list    = given ? given : approved_content_mods( );
		content_files_t           content = read_content( folder, text );

		status.m_content_hash = content.m_hash;
		status.m_approved     = approved_content( list, status.m_id, content.m_hash );

		return content;
	}

	std::optional< ModLoader::refusal_t > ModLoader::check_start(
	    const mod_manifest_t& manifest, const std::string& folder, const std::string& library, mod_status_t& status ) {
		// the Mods screen's switch; read once, so a change waits for the next start.
		if( const Config* config = m_services.m_config ) {
			status.m_switch           = add_switch( *m_services.m_config, manifest.m_id, manifest.m_name );
			status.m_enabled_at_start = status.m_switch == invalid_setting || config->toggle( status.m_switch );
		}

		// the API it was made for, and the OS.
		const std::uint32_t wanted = ( manifest.m_api_major << 16 ) | manifest.m_api_minor;
		if( !P2SR_API_COMPATIBLE( P2SR_API_VERSION, wanted ) )
			return refusal_t{ "made for mod API " + std::to_string( manifest.m_api_major ) + "." +
			                  std::to_string( manifest.m_api_minor ) + "; this client offers " +
			                  std::to_string( P2SR_API_VERSION_MAJOR ) + "." +
			                  std::to_string( P2SR_API_VERSION_MINOR ) };
		if( !supports_platform( manifest ) )
			return refusal_t{ std::string( "not made for " ) + current_platform( ) };

		// a native mod is first-party only when its library hashes to the build's entry for it, wherever it
		// sits: taken before the switch, so a switched-off one still shows as built in.
		if( manifest.native( ) ) {
			const first_party_mod_t* given = m_services.m_first_party_mods;
			const first_party_mod_t* list  = given ? given : build_first_party_mods( );
			file_sha256( library, status.m_sha256 );
			status.m_first_party = !status.m_sha256.empty( ) && first_party( list, manifest.m_id, status.m_sha256 );
		}

		if( m_services.m_safe_mode )
			return refusal_t{ "safe mode (-p2sr_safe) loads no mods", false };

		if( !status.m_enabled_at_start )
			return refusal_t{ "switched off in Settings", false };

		return check_files( manifest, folder, library );
	}

	std::optional< ModLoader::refusal_t > ModLoader::check_files(
	    const mod_manifest_t& manifest, const std::string& folder, const std::string& library ) const {
		std::error_code missing;
		if( manifest.native( ) && !fs::exists( fs::u8path( library ), missing ) )
			return refusal_t{ "the library " + native_library( manifest ) + " is missing" };

		for( const std::vector< std::string >* files : { &manifest.m_stylesheets, &manifest.m_fonts } ) {
			for( const std::string& file : *files ) {
				if( !fs::exists( fs::u8path( folder + "/" + file ), missing ) )
					return refusal_t{ "the file " + file + " is missing" };
			}
		}

		// a first-party mod's writable folder is in the user data too.
		if( !m_services.m_user_data )
			return refusal_t{ "no user data folder for its mod_data folder" };

		return std::nullopt;
	}

	// -- what it adds --

	void ModLoader::add_declared( instance_t& instance ) {
		// what the manifest declares is there for content and native mods alike.
		const mod_manifest_t& manifest = instance.m_manifest;
		for( const mod_document_t& screen : manifest.m_screens ) {
			p2sr_screen_info_t info{ };
			info.m_size     = sizeof( info );
			info.m_id       = screen.m_id.c_str( );
			info.m_document = screen.m_document.c_str( );
			info.m_title    = screen.m_title.c_str( );
			api( ).add_screen( &instance.m_slot.m_mod, &info );
		}

		Ui* ui = m_services.m_ui;
		if( !ui )
			return;

		for( const std::string& stylesheet : manifest.m_stylesheets ) {
			const std::string number = std::to_string( instance.m_stylesheets.size( ) );
			const std::string id     = instance.prefixed( number.c_str( ) );
			const std::string path   = instance.m_folder + "/" + stylesheet;
			if( ui->add_stylesheet( id.c_str( ), path.c_str( ) ) )
				instance.m_stylesheets.push_back( id );
		}

		// RmlUi can't drop a font face, so a font stays until the game closes.
		for( const std::string& font : manifest.m_fonts )
			ui->add_font( ( instance.m_folder + "/" + font ).c_str( ) );
	}

	std::string ModLoader::start_library( instance_t& instance, const std::string& library_path ) {
		instance.m_library_path = library_path;
		instance.m_library      = os::load_library( library_path.c_str( ) );
		if( !instance.m_library ) {
			instance.m_initialised = true;
			return "the library couldn't be loaded";
		}

		// listeners added during init already count as the mod's own.
		void* const symbol     = os::library_symbol( instance.m_library, P2SR_MOD_INIT_NAME );
		instance.m_initialised = true;
		if( !symbol )
			return "the library has no " P2SR_MOD_INIT_NAME;

		p2sr_mod_t& mod  = instance.m_slot.m_mod;
		const auto  init = reinterpret_cast< p2sr_mod_init_fn_t >( symbol );
		if( init( &api( ), &mod ) == P2SR_FALSE )
			return P2SR_MOD_INIT_NAME " refused to load (see the log)";

		if( !P2SR_API_COMPATIBLE( P2SR_API_VERSION, mod.m_api_version ) )
			return "the library was built against another mod API version";

		return { };
	}

	// a HUD element's document loads when it is added, and binds to the mod's data model only if that
	// exists by then. a native mod makes its values in init, so the declared elements come after it.
	void ModLoader::add_hud_elements( instance_t& instance ) {
		for( const mod_document_t& element : instance.m_manifest.m_hud_elements ) {
			p2sr_hud_element_info_t info{ };
			info.m_size     = sizeof( info );
			info.m_id       = element.m_id.c_str( );
			info.m_document = element.m_document.c_str( );
			info.m_label    = element.m_title.c_str( );
			info.m_x        = element.m_x;
			info.m_y        = element.m_y;
			api( ).add_hud_element( &instance.m_slot.m_mod, &info );
		}
	}

	// -- unloading --

	void ModLoader::unload( instance_t& instance ) {
		if( instance.m_initialised && instance.m_slot.m_mod.m_shutdown )
			instance.m_slot.m_mod.m_shutdown( &instance.m_slot.m_mod );

		instance.m_initialised = false;
		instance.m_status.m_status_text.clear( );

		for( auto& table : instance.m_listeners )
			table.fill( { } );

		instance.m_setting_listeners.clear( );
		drop_console( instance );
		drop_ui( instance );
		release_ui_files( instance.m_folder );

		// the Config keeps the settings (it has no removal); they stay saved.
		instance.m_demo_callback = nullptr;
		instance.m_demo_context  = nullptr;
		if( !instance.m_library )
			return;

		// a demo recording no longer lists it.
		os::free_library( instance.m_library );
		instance.m_library = nullptr;
		if( m_services.m_demo_data )
			m_services.m_demo_data->libraries_changed( );
	}

	void ModLoader::drop_console( instance_t& instance ) {
		if( ModConsole* console = m_services.m_console ) {
			for( const instance_t::command_t& command : instance.m_commands )
				console->remove_command( command.m_name.c_str( ) );

			for( const instance_t::cvar_t& cvar : instance.m_cvars )
				console->remove_cvar( cvar.m_name.c_str( ) );
		}

		instance.m_commands.clear( );
		instance.m_cvars.clear( );
	}

	// its elements, screens, stylesheets and model: taken away, not just closed, as a reload adds them
	// again.
	void ModLoader::drop_ui( instance_t& instance ) {
		for( const std::string& element : instance.m_hud )
			drop_hud_element( element );

		if( Ui* ui = m_services.m_ui ) {
			for( const std::string& screen : instance.m_screens )
				ui->remove_screen( screen.c_str( ) );

			for( const std::string& stylesheet : instance.m_stylesheets )
				ui->remove_stylesheet( stylesheet.c_str( ) );

			if( instance.m_model != invalid_model )
				ui->destroy_model( instance.m_model );
		}

		instance.m_screens.clear( );
		instance.m_hud.clear( );
		instance.m_stylesheets.clear( );
		instance.m_model = invalid_model;
		instance.m_ui_events.clear( );
		instance.m_values.clear( );
	}

	// out of the registry if it is there, else out of the UI.
	void ModLoader::drop_hud_element( const std::string& id ) {
		hud::HudRegistry* registry = m_services.m_hud;
		if( registry && registry->remove_element( id.c_str( ) ) )
			return;

		if( Ui* ui = m_services.m_ui )
			ui->remove_hud_element( id.c_str( ) );
	}

	void ModLoader::stop( ) {
		for( auto it = m_mods.rbegin( ); it != m_mods.rend( ); ++it )
			unload( **it );

		m_mods.clear( );
		m_failed.clear( );
		m_client_mods.clear( );

		if( m_started ) {
			m_services.m_events->remove_listeners( this );
			if( m_services.m_config )
				m_services.m_config->remove_listener( member_callback< &ModLoader::on_setting >, this );
			if( m_services.m_demo_data )
				m_services.m_demo_data->set_start_listener( nullptr, nullptr );
		}

		m_listening_frame = false;
		m_listening_input = false;
		m_started         = false;
	}

}
