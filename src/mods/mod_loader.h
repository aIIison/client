#pragma once

#include "../../sdk/p2sr_mod.h"
#include "callback.h"
#include "component.h"
#include "config.h"
#include "content_files.h"
#include "events.h"
#include "feature_table.h"
#include "first_party_mods.h"
#include "game_state.h"
#include "hud/hud.h"
#include "mod_manifest.h"
#include "store.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// the mod loader (plan section 4): finds mods/*/mod.json in the client's own folder and in <user data>, loads
// native libraries, gives them the p2sr_api_t table, keeps practice-only mods off in Run mode, and honours safe
// mode. a mod that fails to load is listed with the reason and changes nothing else.
namespace p2sr::timer {
	class Timer;
}

namespace p2sr::fullgame {
	class Timer;
}

namespace p2sr::demos {
	class PluginDataHost;
}

namespace p2sr::mods {
	// console commands and cvars live in the engine; the engine bridge provides this (the tests use a
	// fake). names arrive with the mod id prefix already added.
	class ModConsole {
	public:
		using command_fn_t = void ( * )( void* context, std::int32_t count, const char* const* arguments );

		virtual ~ModConsole( ) = default;

		virtual bool add_command( const char* name, const char* help, command_fn_t callback, void* context ) = 0;
		virtual void remove_command( const char* name )                                                      = 0;
		virtual bool add_cvar( const char* name, const char* help, const char* default_value )               = 0;
		virtual void remove_cvar( const char* name )                                                         = 0;

		// the cvar's value as text; null for an unknown cvar.
		virtual const char* cvar_text( const char* name )                        = 0;
		virtual bool        set_cvar_text( const char* name, const char* value ) = 0;
	};

	// what the loader uses; every pointer but m_events may be null, and the API calls that need a
	// missing one fail as the header describes.
	struct mod_services_t {
		Events*             m_events;
		Config*             m_config;
		Store*              m_store;
		Ui*                 m_ui;
		ModConsole*         m_console;
		const game_state_t* m_state;      // the engine's snapshot; null outside the game
		const char*         m_user_data;  // <user data>; mods are in its mods/ folder
		run_mode_t          m_mode;       // the mode at start; mode_changed keeps it current
		bool                m_safe_mode;  // -p2sr_safe: load nothing

		// one finished line for the console and the client log; any thread.
		void ( *m_log )( void* context, const char* line );
		void* m_log_context;

		// the HUD's registry: mod HUD elements get the same visibility and position settings as the
		// client's. null adds them to m_ui directly.
		hud::HudRegistry* m_hud;

		// what timer_ticks reads; null when that timer couldn't start (it reads 0).
		const timer::Timer*    m_cm_timer;
		const fullgame::Timer* m_fullgame_timer;

		// the client's own folder: first-party mods ship in its mods/ folder and load before the user's.
		// null loads only the user's. when its mods/ is the user's too, that folder is read once, as the user's.
		const char* m_client_folder;

		// the native mods that count as first-party, by library hash, ended by a null id. null: the build's
		// own list (build_first_party_mods), which the tests replace.
		const first_party_mod_t* m_first_party_mods;

		// where the mods' demo data goes (1.2); null: register_demo_data and write_demo_data refuse.
		demos::PluginDataHost* m_demo_data{ };

		// the content mods that leave a run verified, ended by a null id. null: the client's own list
		// (approved_content_mods), which the tests replace.
		const approved_content_t* m_approved_content{ };
	};

	// one mod folder as the Mods screen lists it.
	struct mod_status_t {
		std::string m_id;  // the folder name until the manifest is read
		std::string m_name;
		std::string m_version;
		std::string m_author;
		std::string m_error;   // why it couldn't load; empty when loaded or off
		bool        m_loaded;  // loaded and initialised
		bool        m_native;  // runs code of its own
		bool        m_active;  // loaded and allowed in the current mode

		std::string  m_description;
		std::string  m_off;                        // why it wasn't loaded without an error: switched off, or safe mode
		setting_id_t m_switch{ invalid_setting };  // its switch in the config; invalid until the manifest names the mod
		bool         m_practice_only;              // off in Run mode
		bool         m_enabled;                    // the switch now: what the next start does
		bool         m_enabled_at_start;           // the switch when this start read it
		bool         m_first_party;                // native: its library's hash is on the build's list; content: in the client's own mods/, unless that is the user's too
		std::string  m_sha256;                     // a native mod's library hash, as hex; empty for content or an unreadable library

		std::string m_status_text;  // the loaded mod's own line (set_status); empty when none

		bool        m_approved{ };   // content: its files' hash is on the approved list
		std::string m_content_hash;  // a content mod's hash of all its files, as hex; empty for native or an unreadable one
	};

	// nobody vouches for it: a native mod that isn't first-party, or a content mod that isn't approved, whatever its
	// manifest says and wherever it sits. one that failed to load has nothing to vouch for.
	bool unverified( const mod_status_t& status ) noexcept;

	// what the Mods screen and p2sr_status show for a mod.
	enum class mod_state_t : std::uint8_t {
		loaded,
		off_in_run,  // loaded, but practice only and the client is in Run mode
		off,         // switched off, or safe mode
		failed,      // m_error says why
	};

	mod_state_t mod_state( const mod_status_t& status ) noexcept;

	// "loaded", "off in Run mode", "off" or "error".
	const char* mod_state_name( mod_state_t state ) noexcept;

	// the switch changed since this start read it: the change applies at the next start.
	bool switch_pending( const mod_status_t& status ) noexcept;

	// each mod's switch, the toggle "mods.<id>", on by default: the existing one, or a new one labelled
	// with the mod's name. the dotted name keeps it on the Mods page instead of the settings list, and
	// no mod setting can take it.
	setting_id_t add_switch( Config& config, const std::string& id, const std::string& name );

	// a loaded native mod as a demo stamp records it.
	struct native_mod_t {
		std::string m_id;
		std::string m_library;      // its library's path
		std::string m_sha256;       // its library's hash, as hex
		bool        m_first_party;  // the hash is on the build's list
	};

	// a loaded content mod as a demo stamp records it.
	struct content_mod_t {
		std::string m_id;
		std::string m_hash;      // of all its files, as hex; empty when they couldn't be read
		bool        m_approved;  // the hash is on the approved list
	};

	// a content mod's HUD element on the screen, as a demo stamp records it: its anchor point there, as fractions.
	struct content_element_t {
		std::string   m_id;
		hud::anchor_t m_anchor;
		float         m_x;
		float         m_y;
	};

	class ModLoader : public SelfAdding< ModLoader, Component > {
	public:
		ModLoader( );
		~ModLoader( ) override;

		void        install( ) override;
		void        remove( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// what the client gives them.
		mod_services_t client_services( ) const;

		// find and load every mod; false only without an Events table.
		bool start( const mod_services_t& services );

		// call each mod's shutdown, drop what it registered and unload it.
		void stop( );

		// one entry per mod folder, sorted by folder name.
		std::vector< mod_status_t > mods( ) const;

		// any native mod but a first-party one is loaded: the badge says "Unverified mods".
		bool unverified_loaded( ) const noexcept;

		// a content mod that isn't approved is loaded: its HUD elements and styles stay in Run mode, and the run is
		// unverified.
		bool unapproved_content_loaded( ) const noexcept;

		// every loaded native mod with its library's hash, in load order: the hashes taken once at start,
		// so this reads no files.
		std::vector< native_mod_t > native_mods( ) const;

		// every loaded content mod with its hash, in load order, and their HUD elements showing in the layout now.
		std::vector< content_mod_t >     content_mods( ) const;
		std::vector< content_element_t > content_elements( ) const;

		// a value a mod published (add_value), as text; false for an unknown mod or value. for tests and
		// tools, never the frame path.
		bool value_text( const char* mod, const char* name, std::string& text ) const;

		// the table every mod gets.
		const p2sr_api_t& api( ) const noexcept;

	private:
		struct instance_t;

		friend struct api_access_t;

		// why a mod doesn't load: an error, or a reason it stays off.
		struct refusal_t {
			std::string m_reason;
			bool        m_error{ true };
		};

		// one toast, however many failed.
		void tell_failed( ) const;

		// load and its steps; a refused mod is listed too.
		void                       load( const std::string& root, const std::string& folder_name, bool client_folder );
		void                       refuse( mod_status_t status, const refusal_t& refusal );
		std::optional< refusal_t > read_manifest( const std::string& root, const std::string& folder_name,
		                                          bool client_folder, mod_manifest_t& manifest, mod_status_t& status,
		                                          std::string& text ) const;

		// a content mod's files, and whether they are approved. text: its mod.json.
		content_files_t check_content( const std::string& folder, const std::string& text, mod_status_t& status ) const;

		// the switch, the API version, the platform, the library's hash, and the files the manifest names.
		std::optional< refusal_t > check_start( const mod_manifest_t& manifest, const std::string& folder,
		                                        const std::string& library, mod_status_t& status );
		std::optional< refusal_t > check_files( const mod_manifest_t& manifest, const std::string& folder,
		                                        const std::string& library ) const;
		instance_t&                add_instance( const mod_manifest_t& manifest, const std::string& folder,
		                                         const mod_status_t& status );

		// the screens, stylesheets and fonts.
		void add_declared( instance_t& instance );
		void add_hud_elements( instance_t& instance );

		// loads the library and runs its init; why it failed, empty when it didn't.
		std::string start_library( instance_t& instance, const std::string& library_path );

		void unload( instance_t& instance );
		void drop_console( instance_t& instance );
		void drop_ui( instance_t& instance );
		void drop_hud_element( const std::string& id );

		// the client's events, on to the mods.
		template < typename event_payload_t >
		void listen( );
		template < typename event_payload_t >
		void on_event( const event_payload_t& event );
		void on_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );
		void on_demo_data_start( );
		void update_listeners( );
		void deliver( p2sr_event_t event, const void* payload ) const;
		bool allowed( const instance_t& instance ) const noexcept;
		bool any_unverified( bool native ) const noexcept;
		bool content_element( const instance_t& instance, const mod_document_t& element,
		                      content_element_t& shown ) const;

		mod_services_t                               m_services{ };
		std::vector< std::unique_ptr< instance_t > > m_mods;
		std::vector< mod_status_t >                  m_failed;       // folders that never became instances
		std::vector< std::string >                   m_client_mods;  // the folder names in <client>/mods, when it isn't the user's
		run_mode_t                                   m_mode{ run_mode_t::run };
		p2sr_game_state_t                            m_state{ };
		bool                                         m_listening_frame{ };
		bool                                         m_listening_input{ };
		bool                                         m_started{ };
	};
}
