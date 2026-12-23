#include "modpacks.h"

#include "assets/asset_mounts.h"
#include "game_state.h"
#include "level_reload.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace p2sr::modpacks {
	namespace {
		// the material system asks for "materials/<name>.vmt" and .vtf.
		bool changed_file( void* context, const char* name ) {
			const auto& paths = *static_cast< const std::vector< std::string >* >( context );
			return std::binary_search( paths.begin( ), paths.end( ), normalize_path( name ) );
		}

		// applying the plan changes nothing the game sees.
		bool changes_nothing( const std::vector< mount_t >& mounted, const std::vector< mount_t >& plan,
		                      const changes_t& changes ) {
			const std::size_t kept = kept_tail( mounted, plan );
			return kept == mounted.size( ) && kept == plan.size( ) && changes.m_materials.empty( ) &&
			       changes.m_models == 0 && changes.m_sounds.empty( ) && changes.m_later == 0;
		}

		std::string user_folder( const char* user_data, const char* name ) {
			return ( std::filesystem::u8path( user_data ? user_data : "" ) / name ).generic_u8string( );
		}

		// one sentence more of the state.
		void append_sentence( std::string& text, const char* sentence ) {
			if( !text.empty( ) )
				text += ' ';

			text += sentence;
		}

		// one sentence with a count: format takes the count, the noun's
		// plural "s" and the verb's singular "s".
		void append_sentence( std::string& text, const char* format, std::size_t count ) {
			char sentence[ 192 ];
			std::snprintf( sentence, sizeof( sentence ), format, count, count == 1 ? "" : "s", count == 1 ? "s" : "" );
			append_sentence( text, sentence );
		}

		// what a change did, for the page and p2sr_modpacks: what reloaded in
		// the running map, and when the rest changes.
		// textures_kept: loaded textures that changed but stay as they are,
		// where textures can't reload in place (AssetMounts::textures_reload).
		std::string change_text( const changes_t& changes, std::size_t textures_kept, bool models_live,
		                         bool sounds_live, bool mounted ) {
			std::string       text;
			const std::size_t materials = changes.m_materials.size( );
			if( materials > Modpacks::max_live_files )
				append_sentence( text, "Reloaded every material: %zu file%s changed.", materials );
			else if( materials > textures_kept )
				append_sentence( text, "Reloaded %zu material and texture file%s.", materials - textures_kept );
			if( textures_kept > 0 )
				append_sentence( text, "%zu texture file%s the game had loaded change%s after a restart.",
				                 textures_kept );
			if( changes.m_models > 0 )
				append_sentence( text,
				                 models_live ? "Reloaded every loaded model: %zu model file%s changed."
				                             : "%zu model file%s change%s when the game loads the model again.",
				                 changes.m_models );

			// the engine keeps a sound it has played, header and data; the
			// client drops a changed one once no map is loaded
			// (docs/re/modpacks.md "Sounds"), where the sound reload was found.
			const std::size_t sound_files = changes.m_sounds.size( );
			if( sound_files > 0 )
				append_sentence( text,
				                 sounds_live ? "%zu sound file%s change%s the first time the game plays the sound; one "
				                               "already played reloads once no map is loaded."
				                             : "%zu sound file%s change%s the first time the game plays the sound; one "
				                               "already played keeps its old version until a restart.",
				                 sound_files );
			if( changes.m_later > 0 )
				append_sentence( text, "%zu other file%s change%s when the game loads it again.", changes.m_later );
			if( text.empty( ) )
				text = mounted ? "Up to date: nothing changed." : "No modpack is mounted.";

			return text;
		}
	}

	Modpacks::~Modpacks( ) {
		remove( );
	}

	bool Modpacks::install( const modpacks_sources_t& sources ) {
		if( m_installed )
			return true;
		if( !sources.m_config || !sources.m_events || !sources.m_mounts )
			return false;

		m_sources       = sources;
		Config& config  = *sources.m_config;
		m_order_setting = config.find( order_setting );

		if( m_order_setting == invalid_setting )
			m_order_setting = config.add( { order_setting, "client", "Modpacks", "Modpacks",
			                                "The modpacks in their order, first wins, and which are on.",
			                                setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		if( m_order_setting == invalid_setting )
			return false;

		m_watch_setting = config.find( watch_setting );
		if( m_watch_setting == invalid_setting )
			m_watch_setting = config.add( { watch_setting, "client", "Modpacks", "Apply changes on their own",
			                                "Reload a modpack on its own a moment after a file in its folder changes.",
			                                setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		if( m_watch_setting == invalid_setting )
			return false;

		m_order            = parse_order( config.text( m_order_setting ) );
		m_config_listening = config.add_listener( &on_setting, this );
		m_installed        = true;

		return true;
	}

	void Modpacks::remove( ) {
		if( !m_installed )
			return;

		if( m_worker.joinable( ) )
			m_worker.join( );

		m_scanning = false;
		if( m_listening )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );

		m_listening = false;
		if( m_watch_listening )
			m_sources.m_events->remove_listener< frame_event_t >( &on_watch_frame, this );

		m_watch_listening = false;
		m_watch.stop( );
		m_watched.clear( );

		if( m_config_listening )
			m_sources.m_config->remove_listener( &on_setting, this );

		m_config_listening = false;
		stop_level_end( );

		// the engine bridge takes the VPKs out itself while the file system
		// is still loaded (remove_hooks); at process exit it may not be.
		m_mounted.clear( );
		m_plan.clear( );
		m_changes = { };
		m_sounds_pending.clear( );
		m_plan_pending = false;
		m_installed    = false;
	}

	std::string Modpacks::folder( ) const {
		return user_folder( m_sources.m_user_data, "modpacks" );
	}

	void Modpacks::set_enabled( bool active ) {
		if( !m_installed || active == m_enabled )
			return;

		m_enabled = active;
		update_watch( );
		if( active ) {
			reload( );
			return;
		}

		// everything comes out; a scan still running is only listed.
		m_rescan = false;
		set_plan( { } );
		m_plan_pending = !m_mounted.empty( );
		m_state        = "Off: no modpack is mounted.";
		changed( );
	}

	void Modpacks::set_approved_only( bool on ) {
		if( on == m_approved_only )
			return;

		m_approved_only = on;
		if( !m_installed )
			return;

		mark_run_refusals( );
		if( m_enabled ) {
			// the player's own switch: it applies at once and loads the map
			// again, never held for a run's timer.
			m_quiet_reload = false;
			m_held         = false;
			m_load_seen    = false;

			if( !on ) {
				reload( );
				return;
			}

			std::vector< mount_t > kept = run_mounts( m_plan_pending ? m_plan : m_mounted );
			if( kept.size( ) != ( m_plan_pending ? m_plan : m_mounted ).size( ) )
				set_plan( std::move( kept ) );
		}

		changed( );
	}

	std::string Modpacks::unapproved_mounted( ) const {
		for( const mount_t& mount : m_mounted )
			if( !mount.m_run_allowed )
				return mount.m_pack;

		return { };
	}

	void Modpacks::visit_mounted( mounted_fn_t visit, void* context ) const {
		for( auto mount = m_mounted.begin( ); mount != m_mounted.end( ); ++mount ) {
			const bool seen = std::any_of( m_mounted.begin( ), mount,
			                               [ & ]( const mount_t& before ) { return before.m_pack == mount->m_pack; } );
			if( !seen )
				visit( context, mount->m_pack, mount->m_manifest_hash );
		}
	}

	bool Modpacks::print_manifest( const std::string& name, print_fn_t print, void* context ) const {
		for( const pack_info_t& pack : m_packs ) {
			if( pack.m_name != name || pack.m_manifest.empty( ) )
				continue;

			for( const std::string& line : approved_entry( pack.m_name, pack.m_manifest ) )
				print( context, line.c_str( ) );

			return true;
		}

		return false;
	}

	void Modpacks::mark_run_refusals( ) {
		for( pack_info_t& pack : m_packs ) {
			pack.m_run_refusal.clear( );
			if( m_approved_only && pack.m_enabled && !pack.m_physics_file.empty( ) )
				pack.m_run_refusal = "Not loaded in Run mode: changes physics (" + pack.m_physics_file +
				                     "). It loads in Practice mode.";
		}
	}

	bool Modpacks::reload( ) {
		if( !m_installed )
			return false;

		// the player's own reload applies at once, as it always did.
		m_quiet_reload = false;
		m_held         = false;
		m_load_seen    = false;

		if( m_scanning )
			m_rescan = true;
		else
			start_scan( );

		return m_enabled;
	}

	void Modpacks::reload_changed( ) {
		if( !m_installed )
			return;

		// a scan already running reads the folders again when it ends, and
		// says what it found as any reload does.
		if( m_scanning ) {
			m_rescan = true;
			return;
		}

		m_quiet_reload = true;
		start_scan( );
	}

	bool Modpacks::set_pack_enabled( const std::string& name, bool on ) {
		const auto pack = std::find_if( m_order.begin( ), m_order.end( ),
		                                [ &name ]( const pack_order_t& entry ) { return entry.m_name == name; } );
		if( pack == m_order.end( ) )
			return false;

		pack->m_enabled = on;
		for( pack_info_t& info : m_packs )
			info.m_enabled = info.m_name == name ? on : info.m_enabled;

		save_order( );
		update_watch( );
		reload( );

		return true;
	}

	bool Modpacks::move_pack( const std::string& name, int places ) {
		const auto pack = std::find_if( m_order.begin( ), m_order.end( ),
		                                [ &name ]( const pack_order_t& entry ) { return entry.m_name == name; } );
		if( pack == m_order.end( ) )
			return false;

		const auto from = pack - m_order.begin( );
		const auto to   = std::clamp< std::ptrdiff_t >( from + places, 0,
		                                                static_cast< std::ptrdiff_t >( m_order.size( ) ) - 1 );
		if( from == to )
			return true;

		const pack_order_t moved = *pack;
		m_order.erase( pack );
		m_order.insert( m_order.begin( ) + to, moved );

		// the page shows the new order before the scan comes back.
		std::stable_sort( m_packs.begin( ), m_packs.end( ),
		                  [ this ]( const pack_info_t& left, const pack_info_t& right ) {
			                  return place_of( left.m_name ) < place_of( right.m_name );
		                  } );

		save_order( );
		reload( );

		return true;
	}

	std::ptrdiff_t Modpacks::place_of( const std::string& name ) const {
		return std::find_if( m_order.begin( ), m_order.end( ),
		                     [ &name ]( const pack_order_t& entry ) { return entry.m_name == name; } ) -
		       m_order.begin( );
	}

	void Modpacks::print( print_fn_t print, void* context ) const {
		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "modpacks: %s, %zu mounted, %s, folder %s", m_enabled ? "on" : "off",
		               m_mounted.size( ), m_watch.watching( ) ? "watching their folders" : "not watching",
		               folder( ).c_str( ) );
		print( context, line );

		if( !m_state.empty( ) )
			print( context, m_state.c_str( ) );

		for( const pack_info_t& pack : m_packs ) {
			std::snprintf(
			    line, sizeof( line ), "  %s: %s, %zu materials, %zu models, %zu sounds, %zu VPKs, %zu other files%s%s",
			    pack.m_name.c_str( ), pack.m_enabled ? "on" : "off", pack.m_materials, pack.m_models, pack.m_sounds,
			    pack.m_vpks, pack.m_unused, pack.m_error.empty( ) ? "" : ", ", pack.m_error.c_str( ) );
			print( context, line );

			// the first file it supplies that isn't an allowed texture, and
			// Run mode's refusal of it.
			if( !pack.m_unlisted.empty( ) ) {
				std::snprintf( line, sizeof( line ), "    not only allowed textures: %s", pack.m_unlisted.c_str( ) );
				print( context, line );
			}

			if( !pack.m_run_refusal.empty( ) ) {
				std::snprintf( line, sizeof( line ), "    %s", pack.m_run_refusal.c_str( ) );
				print( context, line );
			}

			if( run_warned( pack ) && pack.m_run_refusal.empty( ) ) {
				std::snprintf( line, sizeof( line ), "    %s", run_warning );
				print( context, line );
			}

			// its content, once it was read for a mount.
			if( !pack.m_manifest_hash.empty( ) ) {
				std::snprintf( line, sizeof( line ), "    manifest %s, %zu files, %s%s", pack.m_manifest_hash.c_str( ),
				               pack.m_manifest.size( ), pack.m_approved ? "approved" : "not approved: ",
				               pack.m_approved ? "" : pack.m_approval.c_str( ) );
				print( context, line );
			}
		}

		for( const mount_t& mount : m_mounted ) {
			std::snprintf( line, sizeof( line ), "  mounted %s (%zu files)", mount.m_base.c_str( ),
			               mount.m_files.size( ) );
			print( context, line );
		}

		if( m_approved_only )
			print( context, "  Run mode: a modpack with a collision file isn't loaded; one that isn't approved and "
			                "holds more than allowed textures makes the run unverified" );
	}

	void Modpacks::on_frame( void* context, const frame_event_t& event ) {
		auto& modpacks = *static_cast< Modpacks* >( context );
		if( modpacks.m_scanning && modpacks.m_scan_done.load( std::memory_order_acquire ) )
			modpacks.finish_scan( );

		// a held change waits for a load, or the menu.
		if( modpacks.m_held && ( event.m_state->m_loading || !event.m_state->m_map[ 0 ] ) )
			modpacks.m_load_seen = true;
		if( modpacks.m_plan_pending && !modpacks.m_scanning && modpacks.try_apply( *event.m_state ) )
			modpacks.changed( );
		if( !modpacks.m_sounds_pending.empty( ) && modpacks.try_drop_sounds( *event.m_state ) )
			modpacks.changed( );

		if( !modpacks.busy( ) ) {
			modpacks.m_sources.m_events->remove_listener< frame_event_t >( &on_frame, context );
			modpacks.m_listening = false;
		}
	}

	void Modpacks::start_scan( ) {
		m_job                 = { };
		m_job.m_packs_folder  = folder( );
		m_job.m_cache_folder  = user_folder( m_sources.m_user_data, "cache/modpacks" );
		m_job.m_order         = m_order;
		m_job.m_generation    = m_generation;
		m_job.m_list_only     = !m_enabled;
		m_job.m_hashes        = m_hashes;
		m_job.m_approved_list = m_sources.m_approved_list;

		// what is mounted, and what waits to be: the cache keeps their VPKs.
		m_job.m_mounted = m_mounted;
		m_job.m_mounted.insert( m_job.m_mounted.end( ), m_plan.begin( ), m_plan.end( ) );

		m_scan_done.store( false, std::memory_order_relaxed );
		m_scanning = true;
		m_worker   = std::thread{ &Modpacks::run_scan, this };

		// a list-only read changes nothing the player waits for, nor does the
		// watch's until it finds something.
		if( m_enabled && !m_quiet_reload )
			m_state = "Reading the modpacks...";

		listen( );
		changed( );
	}

	// on the worker.
	void Modpacks::run_scan( ) {
		m_result = scan( m_job );
		m_scan_done.store( true, std::memory_order_release );
	}

	void Modpacks::finish_scan( ) {
		m_worker.join( );
		m_scanning           = false;
		scan_result_t result = std::move( m_result );

		// a list-only scan knows nothing new about what failed to mount, nor
		// about the content it didn't read.
		if( m_job.m_list_only ) {
			for( pack_info_t& pack : result.m_packs ) {
				for( const pack_info_t& before : m_packs ) {
					if( before.m_name != pack.m_name )
						continue;
					if( pack.m_error.empty( ) )
						pack.m_error = before.m_error;

					pack.m_manifest      = before.m_manifest;
					pack.m_manifest_hash = before.m_manifest_hash;
					pack.m_approved      = before.m_approved;
					pack.m_approval      = before.m_approval;
				}
			}
		} else {
			m_hashes = std::move( result.m_hashes );
		}

		// switches and moves made while it ran win over the order it read.
		std::vector< std::string > names;
		for( const pack_order_t& pack : result.m_order )
			names.push_back( pack.m_name );

		std::vector< pack_order_t > order = merge_order( m_order, names );
		for( pack_info_t& pack : result.m_packs )
			for( const pack_order_t& entry : order )
				if( entry.m_name == pack.m_name )
					pack.m_enabled = entry.m_enabled;

		m_order      = std::move( order );
		m_packs      = std::move( result.m_packs );
		m_generation = std::max( m_generation, result.m_generation );
		mark_run_refusals( );
		save_order( );
		update_watch( );

		if( m_rescan || ( m_enabled && m_job.m_list_only ) ) {
			// asked again while it ran, or switched on: read them again.
			m_rescan = false;
			start_scan( );

			return;
		}

		if( !result.m_error.empty( ) ) {
			m_state = "The modpacks couldn't be read: " + result.m_error;
		} else if( m_enabled && !m_job.m_list_only ) {
			set_plan( m_approved_only ? run_mounts( result.m_mounts ) : std::move( result.m_mounts ) );
		}

		changed( );
	}

	bool Modpacks::try_apply( const game_state_t& state ) {
		AssetMounts* mounts = m_sources.m_mounts( m_sources.m_context );
		if( !mounts )
			return false;

		// a change the watch found while a run's timer goes never restarts
		// the level: it waits for the next load, then applies without one.
		const bool hold = m_quiet_reload && level_reload( state ) != level_reload_t::none &&
		                  !changes_nothing( m_mounted, m_plan, m_changes ) &&
		                  ( m_held || ( m_sources.m_run_going && m_sources.m_run_going( m_sources.m_context ) ) );
		m_held = m_held || hold;

		// a modpack's own VPK, or the one of its loose sounds, may hold a
		// sound the map streams: it comes out only when no map is loaded.
		// the client's VPK of a modpack's materials, read whole, comes out
		// any time. a model's files change in a map only as the level shuts
		// down, with the model reload in the same call (on_level_end): the
		// model cache reads them when it needs them, and the level's
		// entities keep what they took from the old model.
		const char* waiting{ };
		switch( apply_wait( m_mounted, m_plan, m_changes, state.m_loading, state.m_map[ 0 ] != '\0',
		                    mounts->models_reload( ) ) ) {
		case wait_t::none:
			break;

		case wait_t::loading:
			// says nothing: the change applies once the load is done.
			return false;

		case wait_t::streaming:
			// what doesn't stream comes out now, so a modpack taken out
			// leaves the screen at once; a held change waits whole.
			if( !hold )
				take_out_now( *mounts, state );

			waiting = "Applies when you leave the map: a modpack's own VPK or its sounds can't come out while a map is "
			          "loaded.";
			break;

		case wait_t::models:
			waiting = "Applies when you leave the map: the game's model reload wasn't found, so models can't change in "
			          "a running map.";
			break;

		case wait_t::level_end:
			// says what it waits for itself, once; the level's own next
			// load is the one a held change waits for.
			wait_for_level_end( state, !hold );
			return false;
		}

		if( !waiting && hold && !m_load_seen )
			waiting = "Applies at the next load: a run's timer is going, so the level doesn't restart.";
		if( waiting ) {
			if( m_state != waiting ) {
				m_state = waiting;
				changed( );
			}

			return false;
		}

		if( apply( *mounts ) && !hold )
			reload_level( state );

		return true;
	}

	bool Modpacks::apply( AssetMounts& mounts ) {
		// a change that only takes mounts out takes just those out;
		// any other takes out everything in front of the ones that stay and
		// mounts the plan's in front of them.
		const std::vector< std::size_t > out = leaving( m_mounted, m_plan );

		const bool                  only_removes = removal_only( m_mounted, m_plan );
		const std::size_t           added        = only_removes ? 0 : m_plan.size( ) - kept_tail( m_mounted, m_plan );
		std::vector< std::string >& reload_paths = m_changes.m_materials;
		std::size_t                 textures_kept{ };
		bool                        models_live{ };

		if( !out.empty( ) || added > 0 ) {
			// as the file system does before it changes a search path.
			mounts.settle( );
			for( const std::size_t index : out )
				mounts.unmount( m_mounted[ index ].m_base.c_str( ) );

			// each goes to the head, so the last first.
			for( std::size_t index = added; index-- > 0; )
				mounts.mount( m_plan[ index ].m_base.c_str( ) );

			// a changed texture reloads in place only where the client can
			// make the materials let go of its old handles; else it
			// stays as it is: never a crash.
			if( reload_paths.size( ) > max_live_files ) {
				mounts.reload_all( );
				if( !mounts.textures_reload( ) )
					textures_kept = static_cast< std::size_t >(
					    std::count_if( reload_paths.begin( ), reload_paths.end( ),
					                   []( const std::string& path ) { return ends_with( path, ".vtf" ); } ) );
			} else if( !reload_paths.empty( ) ) {
				textures_kept = mounts.reload_files( &changed_file, &reload_paths );
			}

			// every loaded model, read again from the mounts as they are now,
			// before anything draws or streams one from the old ones.
			if( m_changes.m_models > 0 )
				models_live = mounts.reload_models( );
		}

		// every loaded sound whose file changed is dropped later, once no map
		// is loaded (try_drop_sounds): never inside a running map or in the
		// frame one was left.
		const bool sounds_live = !m_changes.m_sounds.empty( ) && mounts.sounds_reload( );
		if( sounds_live ) {
			m_sounds_pending.insert( m_sounds_pending.end( ), m_changes.m_sounds.begin( ), m_changes.m_sounds.end( ) );
			std::sort( m_sounds_pending.begin( ), m_sounds_pending.end( ) );
			m_sounds_pending.erase( std::unique( m_sounds_pending.begin( ), m_sounds_pending.end( ) ),
			                        m_sounds_pending.end( ) );
			m_menu_frames = 0;
		}

		const bool nothing = changes_nothing( m_mounted, m_plan, m_changes );
		m_held             = false;
		m_load_seen        = false;
		m_mounted          = std::move( m_plan );
		m_plan             = { };
		m_plan_pending     = false;
		mounts.read_sound_files(
		    std::any_of( m_mounted.begin( ), m_mounted.end( ), []( const mount_t& mount ) { return mount.m_streams; } ),
		    m_changes.m_sounds );

		if( !( nothing && m_quiet_reload ) )
			m_state = change_text( m_changes, textures_kept, models_live, sounds_live, !m_mounted.empty( ) );

		m_changes      = { };
		m_quiet_reload = false;

		return !nothing;
	}

	bool Modpacks::restart_level( level_reload_t reload ) {
		switch( reload ) {
		case level_reload_t::chamber:
			return m_sources.m_restart && m_sources.m_restart( m_sources.m_context );

		case level_reload_t::level:
		case level_reload_t::coop:
			return m_sources.m_run && m_sources.m_run( m_sources.m_context, level_reload_command( reload ) );

		default:
			return false;
		}
	}

	void Modpacks::reload_level( const game_state_t& state ) {
		// a model change already asked for it: the level is on its way.
		if( m_restart_asked )
			return;

		const level_reload_t reload = level_reload( state );
		if( reload == level_reload_t::guest )
			append_sentence( m_state, "Every change shows once the host restarts the level." );
		else if( restart_level( reload ) )
			append_sentence( m_state, reload == level_reload_t::chamber
			                              ? "Restarted the chamber so every change shows."
			                              : "Restarted the level so every change shows." );
	}

	void Modpacks::wait_for_level_end( const game_state_t& state, bool restart ) {
		if( !m_level_end_listening )
			m_level_end_listening = m_sources.m_events->add_listener< level_end_event_t >( &on_level_end, this );
		if( m_level_end_waiting )
			return;

		m_level_end_waiting         = true;
		const level_reload_t reload = level_reload( state );
		m_restart_asked             = restart && reload != level_reload_t::guest && restart_level( reload );

		if( !restart )
			m_state = "Model files change at the next load: a run's timer is going, so the level doesn't restart.";
		else if( m_restart_asked )
			m_state = reload == level_reload_t::chamber
			              ? "Restarting the chamber: model files change as it loads again."
			              : "Restarting the level: model files change as it loads again.";
		else if( reload == level_reload_t::guest )
			m_state = "Model files change once the host restarts the level, or when you leave the map.";
		else
			m_state = "Model files change when the level loads again, or when you leave the map.";

		changed( );
	}

	void Modpacks::on_level_end( void* context, const level_end_event_t& ) {
		auto&      modpacks  = *static_cast< Modpacks* >( context );
		const bool restarted = modpacks.m_restart_asked;
		modpacks.stop_level_end( );
		AssetMounts* mounts = modpacks.m_sources.m_mounts( modpacks.m_sources.m_context );

		if( !modpacks.m_plan_pending || modpacks.m_scanning || !mounts )
			return;

		// the level's entities are still there, but nothing draws or thinks
		// any more until they are gone and the next map's are made from the
		// models as they are now. a change that has to wait for no map at
		// all (a VPK a sound may stream from) still waits.
		const wait_t wait = apply_wait( modpacks.m_mounted, modpacks.m_plan, modpacks.m_changes, false, true,
		                                mounts->models_reload( ) );
		if( wait != wait_t::none && wait != wait_t::level_end )
			return;

		if( modpacks.apply( *mounts ) && restarted )
			append_sentence( modpacks.m_state, "Restarted the level so every change shows." );

		modpacks.changed( );
	}

	void Modpacks::stop_level_end( ) {
		if( m_level_end_listening )
			m_sources.m_events->remove_listener< level_end_event_t >( &on_level_end, this );

		m_level_end_listening = false;
		m_level_end_waiting   = false;
		m_restart_asked       = false;
	}

	bool Modpacks::try_drop_sounds( const game_state_t& state ) {
		if( state.m_map[ 0 ] || state.m_loading ) {
			m_menu_frames = 0;
			return false;
		}

		if( ++m_menu_frames < sound_drop_frames )
			return false;

		AssetMounts* mounts = m_sources.m_mounts( m_sources.m_context );
		if( !mounts )
			return false;

		const SoundReload::result_t done = mounts->reload_sounds( &changed_file, &m_sounds_pending );
		m_sounds_pending.clear( );
		if( done.m_reloaded > 0 )
			append_sentence( m_state, "Reloaded %zu played sound file%s: the next play reads the new one.",
			                 done.m_reloaded );
		if( done.m_playing > 0 )
			append_sentence( m_state, "%zu sound%s playing right now keep%s the old one until a restart.",
			                 done.m_playing );

		return true;
	}

	void Modpacks::take_out_now( AssetMounts& mounts, const game_state_t& state ) {
		std::vector< mount_t > now = removal_now( m_mounted, m_plan );
		if( now.size( ) == m_mounted.size( ) )
			return;

		changes_t changes = sort_changes( changed_paths( m_mounted, now ) );
		if( apply_wait( m_mounted, now, changes, state.m_loading, true, mounts.models_reload( ) ) != wait_t::none )
			return;

		std::vector< mount_t > rest = std::move( m_plan );
		m_plan                      = std::move( now );
		m_changes                   = std::move( changes );
		const bool changed_any      = apply( mounts );
		set_plan( std::move( rest ) );

		if( changed_any )
			reload_level( state );
	}

	void Modpacks::set_plan( std::vector< mount_t > plan ) {
		m_plan         = std::move( plan );
		m_changes      = sort_changes( changed_paths( m_mounted, m_plan ) );
		m_plan_pending = true;
		listen( );
	}

	void Modpacks::save_order( ) {
		m_sources.m_config->set_text( m_order_setting, format_order( m_order ).c_str( ) );
	}

	void Modpacks::listen( ) {
		if( !m_listening )
			m_listening = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void Modpacks::changed( ) {
		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_changed_context );
	}

	bool Modpacks::watch_enabled( ) const noexcept {
		return m_installed && m_sources.m_config->toggle( m_watch_setting );
	}

	void Modpacks::set_watch_enabled( bool on ) {
		if( m_installed )
			m_sources.m_config->set_toggle( m_watch_setting, on );
	}

	void Modpacks::on_setting( void* context, setting_id_t setting ) {
		auto& modpacks = *static_cast< Modpacks* >( context );
		if( setting == modpacks.m_watch_setting ) {
			modpacks.update_watch( );
			modpacks.changed( );
		}
	}

	void Modpacks::update_watch( ) {
		std::vector< std::string > folders;
		if( m_installed && m_enabled && watch_enabled( ) ) {
			const std::string root = folder( );
			for( const pack_info_t& pack : m_packs )
				if( pack.m_enabled )
					folders.push_back( user_folder( root.c_str( ), pack.m_name.c_str( ) ) );
		}

		if( folders == m_watched && m_watch.watching( ) == !folders.empty( ) )
			return;

		m_watched           = folders;
		const bool watching = !folders.empty( ) && m_watch.start( folders );
		if( !watching )
			m_watch.stop( );

		m_debounce.reset( m_watch.changes( ) );

		if( watching && !m_watch_listening )
			m_watch_listening = m_sources.m_events->add_listener< frame_event_t >( &on_watch_frame, this );
		else if( !watching && m_watch_listening ) {
			m_sources.m_events->remove_listener< frame_event_t >( &on_watch_frame, this );
			m_watch_listening = false;
		}
	}

	void Modpacks::on_watch_frame( void* context, const frame_event_t& ) {
		auto&               modpacks = *static_cast< Modpacks* >( context );
		const std::uint64_t changes  = modpacks.m_watch.changes( );
		if( !modpacks.m_debounce.active( changes ) )
			return;

		if( !modpacks.m_debounce.update( changes, watch_clock_t::now( ) ) )
			return;

		modpacks.reload_changed( );
	}
}
