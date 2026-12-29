#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "folder_watch.h"
#include "level_reload.h"
#include "modpack_scan.h"
#include "modpack_watch.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace p2sr {
	class AssetMounts;
}

// modpacks (docs/re/modpacks.md): folders in <user data>/modpacks/ with loose files or VPKs, mounted while the game
// runs in the player's order, first wins. a worker reads them and builds VPKs in the client's cache; the game
// thread mounts between frames. nothing is written into the game folder or a modpack.
namespace p2sr::modpacks {
	struct modpacks_sources_t {
		Config*     m_config;  // the order and switches ("modpacks.order")
		Events*     m_events;
		const char* m_user_data;

		// the engine's mounts: null until the engine is up, and on an OS without the slots for them.
		AssetMounts* ( *m_mounts )( void* context );
		void* m_context;

		// the list or the state changed: the page shows it again. may be null.
		void ( *m_changed )( void* context );
		void* m_changed_context;

		// a change applied in a map loads the level again, so every change shows (level_reload.h): a
		// challenge mode chamber through the Restart key, the rest through its console line. both take
		// m_context; null reloads nothing.
		bool ( *m_restart )( void* context );
		run_command_fn_t m_run;

		// a run's timer goes: a change "Apply changes on their own" finds then never restarts the level,
		// and applies at the next load. takes m_context; null for never.
		bool ( *m_run_going )( void* context );

		// the approved modpacks; null: the client's own list.
		const approved_pack_t* m_approved_list{ };
	};

	// what a change did in the running map, for the state's text.
	struct applied_t {
		bool m_models_live{ };  // every loaded model was read again
		bool m_sounds_live{ };  // a played sound that changed is dropped once no map is loaded
	};

	class Modpacks : public Feature< Modpacks > {
	public:
		static constexpr const char* order_setting = "modpacks.order";
		static constexpr const char* watch_setting = "modpacks.watch";

		// more changed files than this reload everything at once.
		static constexpr std::size_t max_live_files{ 4096 };

		Modpacks( );
		~Modpacks( ) override;

		void install( ) override;
		void first_frame( ) override;
		void follow( ) override;

		bool install( const modpacks_sources_t& sources );

		// waits for the worker. the engine bridge takes the VPKs out of the game when it goes (it goes
		// first).
		void remove( ) override;

		// on: mounts the enabled modpacks. off: takes them all out.
		void set_enabled( bool active ) override;

		void report( Report& report ) const override;

		bool enabled( ) const noexcept {
			return m_enabled;
		}

		// Run mode: every modpack stays mounted, but one that isn't approved and holds more than allowed
		// textures (run_allowed) makes the run unverified. one with a collision file (physics_file) comes
		// out, approved or not.
		void set_approved_only( bool on );

		// the first modpack mounted right now that Run mode doesn't allow (run_allowed), or empty: what Run
		// mode's badge checks, whatever the mode.
		std::string unapproved_mounted( ) const;

		// each modpack mounted right now, once, first wins, with its
		// manifest's hash (manifest_hash): what the demos record.
		using mounted_fn_t = void ( * )( void* context, const std::string& name, const std::string& manifest_hash );
		void visit_mounted( mounted_fn_t visit, void* context ) const;

		// p2sr_modpacks_manifest: a mounted modpack's manifest as an entry of the approved list. false for
		// a modpack that isn't listed or whose files weren't read (it isn't on).
		bool print_manifest( const std::string& name, print_fn_t print, void* context ) const;

		// at least one modpack is in the game's file system right now, even while switched off and waiting
		// to come out; what the run badge follows.
		bool mounted( ) const noexcept {
			return !m_mounted.empty( );
		}

		// reads the folders again; while on, mounts what changed and reloads
		// it (the Reload button). false while off: the list is read again only.
		bool reload( );

		// switch one modpack, or move it up (places < 0) or down the order;
		// saved, and applied while on. false for a name that isn't listed.
		bool set_pack_enabled( const std::string& name, bool on );
		bool move_pack( const std::string& name, int places );

		const std::vector< pack_info_t >& packs( ) const noexcept {
			return m_packs;
		}

		// the modpacks the last scan left out for their names (valid_pack_name), sorted.
		const std::vector< std::string >& left_out( ) const noexcept {
			return m_left_out;
		}

		// "Apply changes on their own": saved, and the watch follows it.
		bool watch_enabled( ) const noexcept;
		void set_watch_enabled( bool on );

		// what the watch runs once its folders were quiet: a reload that says nothing when nothing changed,
		// and that waits for the next load while a run's timer goes.
		void reload_changed( );

		// the folders are watched right now.
		bool watching( ) const noexcept {
			return m_watch.watching( );
		}

		// frames in a row with no map loaded before a played sound that changed is dropped: never in the
		// frame a map was left, when the level's shutdown may still hold it.
		static constexpr std::uint32_t sound_drop_frames{ 30 };

		// a scan runs, a change waits to be applied, or changed sounds wait
		// to be dropped.
		bool busy( ) const noexcept {
			return m_scanning || m_plan_pending || !m_sounds_pending.empty( );
		}

		// what happened last, for the page: "Reloaded 3 files." and so on.
		const std::string& state_text( ) const noexcept {
			return m_state;
		}

		std::string folder( ) const;

		// why none is mounted, for the page; null while they are on.
		const char* off_reason( ) const;

		// p2sr_modpacks: the state, every modpack, the ones left out and what is mounted.
		void print( print_fn_t print, void* context ) const;

	private:
		// modpacks_client.cpp: the page, the run badge and the demos hear of a change.
		void tell_others( );

		// modpacks_apply.cpp: putting the picked modpacks into the running game and taking them out.

		std::ptrdiff_t place_of( const std::string& name ) const;  // in the player's order
		void           save_order( );
		void           changed( );

		// each switched-on modpack's m_run_refusal, from the mode and its files.
		void mark_run_refusals( );

		// the player's own change: applied at once, never held for a run's timer.
		void act_now( );

		// the scan: run_scan is the worker's, the rest the game thread's.
		void start_scan( );
		void run_scan( );
		void finish_scan( );
		void keep_known( std::vector< pack_info_t >& packs ) const;
		void take_list( scan_result_t& result );

		// while a scan runs or a change waits.
		void listen( );
		void on_frame( const frame_event_t& event );

		// what the engine should have next, and what that changes.
		void set_plan( std::vector< mount_t > plan );

		// false while it has to wait: a load runs, the engine isn't up, or apply_wait says so.
		bool try_apply( const game_state_t& state );
		bool must_hold( const game_state_t& state ) const;

		// true when it changed anything.
		bool apply( AssetMounts& mounts );
		void change_mounts( AssetMounts& mounts, applied_t& done );
		void reload_materials( AssetMounts& mounts );
		void queue_sounds( );

		// in a loaded map, takes out now what of a removal can come out (removal_now) and leaves the rest
		// planned.
		void take_out_now( AssetMounts& mounts, const game_state_t& state );

		// once per apply that changed something, in a map only.
		void reload_level( const game_state_t& state );

		// asks the game to load the level again; true when it was asked.
		bool restart_level( level_reload_t reload );

		// a change of a model's files waits for the level to shut down (wait_t::level_end): the level is
		// asked to load again, once, unless restart is false (a run's timer goes).
		void wait_for_level_end( const game_state_t& state, bool restart );
		void on_level_end( const level_end_event_t& event );
		void stop_level_end( );

		// drops the pending changed sounds once no map has been loaded for sound_drop_frames frames
		// (docs/re/modpacks.md "Sounds"). true when it ran.
		bool try_drop_sounds( const game_state_t& state );

		// watches the enabled modpacks' folders while the setting is on and modpacks are active.
		void update_watch( );
		void on_watch_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );

		modpacks_sources_t           m_sources{ };
		setting_id_t                 m_order_setting{ invalid_setting };
		std::vector< pack_order_t >  m_order;
		std::vector< pack_info_t >   m_packs;
		std::vector< std::string >   m_left_out;
		std::vector< mount_t >       m_mounted;         // what the engine has, first wins
		std::vector< mount_t >       m_plan;            // what it should have
		changes_t                    m_changes;         // what the plan changes
		std::vector< std::string >   m_sounds_pending;  // changed sounds to drop, sorted
		std::uint32_t                m_menu_frames{ };  // frames in a row with no map loaded
		std::uint32_t                m_generation{ };
		std::string                  m_state;
		bool                         m_installed{ };
		bool                         m_enabled{ };
		bool                         m_listening{ };
		bool                         m_plan_pending{ };
		bool                         m_rescan{ };  // asked again while a scan ran
		bool                         m_approved_only{ };
		std::vector< hashed_file_t > m_hashes;  // the last mounting scan's, for the next

		// a change waits for the level's shutdown: its listener is on, and the level was asked to load
		// again (or that couldn't be asked).
		bool m_level_end_listening{ };
		bool m_level_end_waiting{ };
		bool m_restart_asked{ };

		// the folder watch.
		setting_id_t               m_watch_setting{ invalid_setting };
		os::FolderWatch            m_watch;
		std::vector< std::string > m_watched;  // the folders it watches
		WatchDebounce              m_debounce;
		bool                       m_watch_listening{ };

		// the reload running was the watch's: it says nothing when nothing changed, as Windows reports a
		// write again once the file's metadata is flushed.
		bool m_quiet_reload{ };

		// that reload found a change while a run's timer went: it waits for the next load (m_load_seen once
		// a load or the menu came), then applies without restarting the level.
		bool m_held{ };
		bool m_load_seen{ };

		bool m_config_listening{ };

		// the worker: one scan at a time, its result taken on the game thread.
		std::thread      m_worker;
		std::atomic_bool m_scan_done{ };
		std::atomic_bool m_stop{ };  // the game quits: the scan gives up
		bool             m_scanning{ };
		scan_job_t       m_job;
		scan_result_t    m_result;
	};
}
