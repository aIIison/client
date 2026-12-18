#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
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

// modpacks (#230, docs/re/modpacks.md): folders in <user data>/modpacks/ with
// loose files in the game's layout or VPKs, mounted while the game runs in
// the player's order, first wins, over the game's own files and its DLC.
// a modpack's loose materials and models are built into a VPK in the
// client's cache (the engine reads every VPK before any folder), its loose
// sounds into another (#416), and its own VPKs are copied there (#606: the
// engine keeps a mounted VPK open, so the modpack's may change under it);
// nothing is written into the game folder or the modpack. a change reloads
// only the materials and textures whose file changed and every loaded model
// when a model's file changed (#415); a changed sound plays from its new
// file the first time the game plays it (#416).
//
// the folders are read and the VPKs built on a worker; the game thread
// mounts between frames, never while a load runs. a modpack's own VPK and
// the one of its loose sounds may hold sounds the game streams, so taking
// one out waits until no map is loaded. all calls on the game thread; it
// listens to frames only while a scan runs or a change waits, and costs
// nothing otherwise.
//
// with "modpacks.watch" on (#417), the enabled modpacks' folders are watched
// (os/folder_watch.h) while modpacks are active, and a change reloads them
// half a second after the last save, as the Reload button does. while it
// watches, a frame listener compares the watcher's count with the last one
// seen: one atomic load and a comparison per frame, and the clock is read
// only after a change.
//
// a change applied in a map, by any of these, loads the level again once,
// so what the game reads only at a map's load shows too (#503,
// level_reload.h); nothing reloads in the menu, and a change the watch
// finds while a run's timer goes never restarts it (#880): it waits for the
// next load and applies then. a change of a model's
// files in a map asks for that reload first and applies as the level shuts
// down (#606, docs/re/modpacks.md "Models change as the level shuts down"):
// an entity drawn with a model reloaded under it kept the old model's
// sequences and bones, and crashed the next draw.
namespace p2sr::modpacks {
	struct modpacks_sources_t {
		Config*     m_config;  // the order and switches ("modpacks.order")
		Events*     m_events;
		const char* m_user_data;
		// the engine's mounts: null until the engine is up, and on an OS
		// without the slots for them.
		AssetMounts* ( *m_mounts )( void* context );
		void* m_context;
		// the list or the state changed: the page shows it again. may be null.
		void ( *m_changed )( void* context );
		void* m_changed_context;
		// a change applied in a map loads the level again, so every change
		// shows (#503, level_reload.h): a challenge mode chamber through the
		// Restart key (m_restart), the rest through its console line
		// (m_run). both take m_context; null reloads nothing.
		bool ( *m_restart )( void* context );
		run_command_fn_t m_run;
		// a run's timer goes: a change "Apply changes on their own" finds
		// then never restarts the level, and applies at the next load. takes
		// m_context; null for never.
		bool ( *m_run_going )( void* context );
		// the approved modpacks (#1013); null: the client's own list.
		const approved_pack_t* m_approved_list{ };
	};

	class Modpacks {
	public:
		static constexpr const char* order_setting = "modpacks.order";
		static constexpr const char* watch_setting = "modpacks.watch";
		// more changed files than this reload everything at once.
		static constexpr std::size_t max_live_files{ 4096 };

		Modpacks( ) = default;
		~Modpacks( );
		Modpacks( const Modpacks& )            = delete;
		Modpacks& operator=( const Modpacks& ) = delete;

		bool install( const modpacks_sources_t& sources );
		// waits for the worker. the engine bridge takes the VPKs out of the
		// game when it goes (it goes first).
		void remove( );

		// the feature row is active (on and available, in either mode): mounts the
		// enabled modpacks, or takes them all out.
		void set_enabled( bool active );

		bool enabled( ) const noexcept {
			return m_enabled;
		}

		// Run mode (#1013, #1338): a modpack is mounted only when approved or
		// when every file it supplies is an allowed texture (run_allowed). on,
		// every other one comes out at once, what may stream a sound once no
		// map is loaded, and a map is loaded again so nothing of them stays
		// on screen; a switched-on one is listed as refused. while one is
		// still mounted the run isn't legal. off, they are mounted again.
		void set_approved_only( bool on );

		bool approved_only( ) const noexcept {
			return m_approved_only;
		}

		// the first modpack mounted right now that Run mode doesn't allow
		// (run_allowed), or empty: what Run mode's badge checks, whatever the
		// mode (#1013, #1338).
		std::string unapproved_mounted( ) const;

		// each modpack mounted right now, once, first wins, with its
		// manifest's hash (manifest_hash): what the demos record (#1013).
		using mounted_fn_t = void ( * )( void* context, const std::string& name, const std::string& manifest_hash );
		void visit_mounted( mounted_fn_t visit, void* context ) const;

		// p2sr_modpacks_manifest: a mounted modpack's manifest as an entry of
		// the approved list (approved_modpacks.cpp). false for a modpack that
		// isn't listed or whose files weren't read (it isn't on).
		bool print_manifest( const std::string& name, print_fn_t print, void* context ) const;

		// at least one modpack is in the game's file system right now, even
		// while switched off and waiting to take it out; what the run badge
		// follows (#464).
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

		// "Apply changes on their own": saved, and the watch follows it.
		bool watch_enabled( ) const noexcept;
		void set_watch_enabled( bool on );

		// what the watch runs once its folders were quiet: a reload that
		// says nothing when nothing changed, and that, while a run's timer
		// goes, waits for the next load instead of restarting the level.
		void reload_changed( );

		// the folders are watched right now.
		bool watching( ) const noexcept {
			return m_watch.watching( );
		}

		// frames in a row with no map loaded before a played sound that
		// changed is dropped (#459): never in the frame a map was left, when
		// the level's shutdown may still hold it.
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

		// p2sr_modpacks: the state, every modpack and what is mounted.
		void print( print_fn_t print, void* context ) const;

	private:
		static void on_frame( void* context, const frame_event_t& event );

		void start_scan( );
		void finish_scan( );
		// false while it has to wait: a load runs, the engine isn't up, or
		// apply_wait says so.
		bool try_apply( const game_state_t& state );
		// true when it changed anything.
		bool apply( AssetMounts& mounts );
		// once per apply that changed something, in a map only (#503).
		void reload_level( const game_state_t& state );
		// asks the game to load the level again; true when it was asked.
		bool restart_level( level_reload_t reload );
		// a change of a model's files waits for the level to shut down
		// (wait_t::level_end): the level is asked to load again, once,
		// unless restart is false (a run's timer goes).
		void        wait_for_level_end( const game_state_t& state, bool restart );
		static void on_level_end( void* context, const level_end_event_t& event );
		void        stop_level_end( );
		// drops the pending changed sounds once no map has been loaded for
		// sound_drop_frames frames (docs/re/modpacks.md "Sounds"). true when
		// it ran.
		bool try_drop_sounds( const game_state_t& state );
		// what the engine should have next, and what that changes.
		void set_plan( std::vector< mount_t > plan );
		// in a loaded map, takes out now what of a removal can come out
		// (removal_now) and leaves the rest planned (#1013).
		void take_out_now( AssetMounts& mounts, const game_state_t& state );
		// each switched-on modpack's m_run_refusal, from the mode and its
		// approval.
		void mark_run_refusals( );
		void save_order( );
		void listen( );
		void changed( );

		static void on_setting( void* context, setting_id_t setting );
		static void on_watch_frame( void* context, const frame_event_t& event );
		// watch the enabled modpacks' folders while the setting is on and
		// modpacks are active, and nothing otherwise.
		void update_watch( );

		modpacks_sources_t           m_sources{ };
		setting_id_t                 m_order_setting{ invalid_setting };
		std::vector< pack_order_t >  m_order;
		std::vector< pack_info_t >   m_packs;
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
		// a change waits for the level's shutdown: its listener is on, and
		// the level was asked to load again (or that couldn't be asked).
		bool m_level_end_listening{ };
		bool m_level_end_waiting{ };
		bool m_restart_asked{ };

		// the folder watch (#417).
		setting_id_t               m_watch_setting{ invalid_setting };
		os::FolderWatch            m_watch;
		std::vector< std::string > m_watched;  // the folders it watches
		WatchDebounce              m_debounce;
		bool                       m_watch_listening{ };
		// the reload running was the watch's: it says nothing when nothing
		// changed (Windows reports a write again once the file's metadata
		// is flushed, which reloads once more with nothing new).
		bool m_quiet_reload{ };
		// that reload found a change while a run's timer went: it waits
		// for the next load (m_load_seen once a load or the menu came),
		// then applies without restarting the level.
		bool m_held{ };
		bool m_load_seen{ };
		bool m_config_listening{ };

		// the worker: one scan at a time, its result taken on the game thread.
		std::thread      m_worker;
		std::atomic_bool m_scan_done{ };
		bool             m_scanning{ };
		scan_job_t       m_job;
		scan_result_t    m_result;
	};
}
