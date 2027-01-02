#include "modpacks.h"

#include "client.h"
#include "demos/demo_stamps.h"
#include "find_or_add.h"
#include "modpacks_page.h"
#include "report.h"
#include "run/instant_restart.h"
#include "run/run_mode.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <utility>

// the modpacks' list, order and switches, the scan that reads them and the watch on their folders.
namespace p2sr::modpacks {
	namespace {
		std::string folder_in( const std::string& folder, const std::string& name ) {
			return ( std::filesystem::u8path( folder ) / std::filesystem::u8path( name ) ).generic_u8string( );
		}
	}

	// -- installing --

	Modpacks::Modpacks( )
	    : Feature{ "modpacks",
	               "mount the modpacks in your user data's modpacks folder over the game's files and reload what changed "
	               "without a restart; any in Practice mode, in Run mode only those the speedrun moderators approved" } {
		goes_in( stage_t::menus );
	}

	Modpacks::~Modpacks( ) {
		remove( );
	}

	// they mount through the engine bridge once the engine is up. whether this OS can is known at the first frame.
	void Modpacks::install( ) {
		// the client starts in Run mode, which they are to know before they are switched on.
		m_approved_only = client( ).mode( ) == run_mode_t::run;

		// the order, with each modpack's switch.
		setting_info_t order{ };
		order.m_name         = order_setting;
		order.m_owner        = "client";
		order.m_section      = "Modpacks";
		order.m_label        = "Modpacks";
		order.m_description  = "The modpacks in their order, first wins, and which are on.";
		order.m_type         = setting_type_t::text;
		order.m_default_text = "";
		m_order_setting      = find_or_add( config( ), order );

		// the watch on their folders.
		setting_info_t watch{ };
		watch.m_name        = watch_setting;
		watch.m_owner       = "client";
		watch.m_section     = "Modpacks";
		watch.m_label       = "Apply changes on their own";
		watch.m_description = "Reload a modpack on its own a moment after a file in its folder changes.";
		watch.m_type        = setting_type_t::toggle;
		watch.m_maximum     = 1.0;
		m_watch_setting     = find_or_add( config( ), watch );

		if( m_order_setting == invalid_setting || m_watch_setting == invalid_setting ) {
			fail( "the config refused their settings" );
			return;
		}

		// what the file says now, and every change after it.
		m_order = parse_order( config( ).text( m_order_setting ) );
		config( ).add_listener( member_callback< &Modpacks::on_setting >, this );
	}

	void Modpacks::remove( ) {
		if( !works( ) )
			return;

		m_stop = true;

		if( m_worker.joinable( ) )
			m_worker.join( );

		m_stop     = false;
		m_scanning = false;

		// nothing calls it any more.
		config( ).remove_listener( member_callback< &Modpacks::on_setting >, this );
		events( ).remove_listeners( this );
		m_listening       = false;
		m_watch_listening = false;
		stop_level_end( );

		m_watch.stop( );
		m_watched.clear( );

		// the engine bridge takes the VPKs out itself while the file system is still loaded (remove_hooks);
		// at process exit it may not be.
		m_mounted.clear( );
		m_plan.clear( );
		m_changes = { };
		m_sounds_pending.clear( );
		m_plan_pending = false;
	}

	// -- the switches --

	std::string Modpacks::folder( ) const {
		return folder_in( client( ).user_data( ), "modpacks" );
	}

	void Modpacks::set_enabled( bool active ) {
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

	const char* Modpacks::off_reason( ) const {
		if( on( ) )
			return nullptr;

		return works( ) ? "Modpacks are switched off for this client."
		                : "Modpacks aren't available: the client's status lists why.";
	}

	void Modpacks::follow( ) {
		const bool in_run = client( ).mode( ) == run_mode_t::run;
		if( in_run == m_approved_only )
			return;

		m_approved_only = in_run;
		mark_run_refusals( );

		// Practice: the mounts return.
		if( on( ) && !in_run ) {
			reload( );
			return;
		}

		// what Run mode doesn't load comes out.
		if( on( ) ) {
			act_now( );
			const std::vector< mount_t >& now  = m_plan_pending ? m_plan : m_mounted;
			std::vector< mount_t >        kept = run_mounts( now );
			if( kept.size( ) != now.size( ) )
				set_plan( std::move( kept ) );
		}

		changed( );
	}

	// -- what is mounted, for the badge, the demos and the console --

	// which ones are mounted is a record of its own (docs/verification.md, 0x29).
	void Modpacks::report( Report& report ) const {
		report.state( "modpacks", state_word( ) );
		report.value( "mounts", static_cast< int >( m_mounted.size( ) ) );

		// what isn't as the player asked yet.
		report.value( "change_waits", m_plan_pending );
		report.value( "waits_for_level_end", m_level_end_waiting );
		report.value( "waits_for_run", m_held );
		report.value( "old_sounds", static_cast< int >( m_sounds_pending.size( ) ) );
	}

	std::string Modpacks::unapproved_mounted( ) const {
		for( const mount_t& mount : m_mounted ) {
			if( !mount.m_run_allowed )
				return mount.m_pack;
		}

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

	// -- reading them again --

	void Modpacks::act_now( ) {
		m_quiet_reload = false;
		m_held         = false;
		m_load_seen    = false;
	}

	bool Modpacks::reload( ) {
		if( !works( ) )
			return false;

		act_now( );

		if( m_scanning )
			m_rescan = true;
		else
			start_scan( );

		return on( );
	}

	void Modpacks::reload_changed( ) {
		// a scan already running reads the folders again when it ends, and says what it found as any reload
		// does.
		if( m_scanning ) {
			m_rescan = true;
			return;
		}

		m_quiet_reload = true;
		start_scan( );
	}

	// -- the order --

	bool Modpacks::set_pack_enabled( const std::string& name, bool on ) {
		const std::ptrdiff_t place = place_of( name );
		if( place == static_cast< std::ptrdiff_t >( m_order.size( ) ) )
			return false;

		m_order[ static_cast< std::size_t >( place ) ].m_enabled = on;
		for( pack_info_t& info : m_packs ) {
			if( info.m_name == name )
				info.m_enabled = on;
		}

		save_order( );
		update_watch( );
		reload( );

		return true;
	}

	bool Modpacks::move_pack( const std::string& name, int places ) {
		const auto           count = static_cast< std::ptrdiff_t >( m_order.size( ) );
		const std::ptrdiff_t from  = place_of( name );
		if( from == count )
			return false;

		const std::ptrdiff_t to = std::clamp< std::ptrdiff_t >( from + places, 0, count - 1 );
		if( from == to )
			return true;

		const pack_order_t moved = m_order[ static_cast< std::size_t >( from ) ];
		m_order.erase( m_order.begin( ) + from );
		m_order.insert( m_order.begin( ) + to, moved );

		// the page shows the new order before the scan comes back.
		const auto by_place = [ this ]( const pack_info_t& left, const pack_info_t& right ) {
			return place_of( left.m_name ) < place_of( right.m_name );
		};
		std::stable_sort( m_packs.begin( ), m_packs.end( ), by_place );

		save_order( );
		reload( );

		return true;
	}

	std::ptrdiff_t Modpacks::place_of( const std::string& name ) const {
		const auto named = [ &name ]( const pack_order_t& entry ) { return entry.m_name == name; };
		return std::find_if( m_order.begin( ), m_order.end( ), named ) - m_order.begin( );
	}

	void Modpacks::save_order( ) {
		config( ).set_text( m_order_setting, format_order( m_order ).c_str( ) );
	}

	// -- p2sr_modpacks --

	namespace {
		// one modpack: what it holds, what Run mode makes of it and its content's hash.
		void print_pack( const pack_info_t& pack, print_fn_t print, void* context ) {
			char line[ 512 ];
			std::snprintf(
			    line, sizeof( line ), "  %s: %s, %zu materials, %zu models, %zu sounds, %zu VPKs, %zu other files%s%s",
			    pack.m_name.c_str( ), pack.m_enabled ? "on" : "off", pack.m_materials, pack.m_models, pack.m_sounds,
			    pack.m_vpks, pack.m_unused, pack.m_error.empty( ) ? "" : ", ", pack.m_error.c_str( ) );
			print( context, line );

			// the first file it supplies that isn't an allowed texture, and Run mode's refusal of it.
			if( !pack.m_unlisted.empty( ) ) {
				std::snprintf( line, sizeof( line ), "    not only allowed textures: %s", pack.m_unlisted.c_str( ) );
				print( context, line );
			}

			const char* refusal = run_warned( pack ) ? run_warning : "";
			if( !pack.m_run_refusal.empty( ) )
				refusal = pack.m_run_refusal.c_str( );
			if( refusal[ 0 ] ) {
				std::snprintf( line, sizeof( line ), "    %s", refusal );
				print( context, line );
			}

			// its content, once it was read for a mount.
			if( pack.m_manifest_hash.empty( ) )
				return;

			std::snprintf( line, sizeof( line ), "    manifest %s, %zu files, %s%s", pack.m_manifest_hash.c_str( ),
			               pack.m_manifest.size( ), pack.m_approved ? "approved" : "not approved: ",
			               pack.m_approved ? "" : pack.m_approval.c_str( ) );
			print( context, line );
		}
	}

	void Modpacks::print( print_fn_t print, void* context ) const {
		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "modpacks: %s, %zu mounted, %s, folder %s", on( ) ? "on" : "off",
		               m_mounted.size( ), m_watch.watching( ) ? "watching their folders" : "not watching",
		               folder( ).c_str( ) );
		print( context, line );

		if( !m_state.empty( ) )
			print( context, m_state.c_str( ) );

		for( const pack_info_t& pack : m_packs )
			print_pack( pack, print, context );

		for( const std::string& name : m_left_out ) {
			const std::string left_out = "  not listed because of its name: " + name;
			print( context, left_out.c_str( ) );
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

	// -- the frames while something waits --

	void Modpacks::listen( ) {
		if( !m_listening )
			m_listening = events( ).add_listener< frame_event_t >( member_callback< &Modpacks::on_frame >, this );
	}

	void Modpacks::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		if( m_scanning && m_scan_done.load( std::memory_order_acquire ) )
			finish_scan( );

		// a held change waits for a load, or the menu.
		if( m_held && ( state.m_loading || !state.m_map[ 0 ] ) )
			m_load_seen = true;
		if( m_plan_pending && !m_scanning && try_apply( state ) )
			changed( );
		if( !m_sounds_pending.empty( ) && try_drop_sounds( state ) )
			changed( );

		// nothing waits any more.
		if( !busy( ) ) {
			events( ).remove_listener< frame_event_t >( member_callback< &Modpacks::on_frame >, this );
			m_listening = false;
		}
	}

	// -- the scan --

	void Modpacks::start_scan( ) {
		m_job.m_packs_folder = folder( );
		m_job.m_cache_folder = folder_in( client( ).user_data( ), "cache/modpacks" );
		m_job.m_order        = m_order;
		m_job.m_generation   = m_generation;
		m_job.m_list_only    = !on( );
		m_job.m_hashes       = m_hashes;
		m_job.m_stop         = &m_stop;

		// what is mounted, and what waits to be: the cache keeps their VPKs.
		m_job.m_mounted = m_mounted;
		m_job.m_mounted.insert( m_job.m_mounted.end( ), m_plan.begin( ), m_plan.end( ) );

		m_scan_done.store( false, std::memory_order_relaxed );
		m_scanning = true;
		m_worker   = std::thread{ &Modpacks::run_scan, this };

		// a list-only read changes nothing the player waits for, nor does the watch's until it finds
		// something.
		if( on( ) && !m_quiet_reload )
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
		if( m_job.m_list_only )
			keep_known( result.m_packs );
		else
			m_hashes = std::move( result.m_hashes );

		take_list( result );
		mark_run_refusals( );
		save_order( );
		update_watch( );

		// asked again while it ran, or switched on: read them again.
		if( m_rescan || ( on( ) && m_job.m_list_only ) ) {
			m_rescan = false;
			start_scan( );

			return;
		}

		if( !result.m_error.empty( ) )
			m_state = "The modpacks couldn't be read: " + result.m_error;
		else if( on( ) && !m_job.m_list_only )
			set_plan( m_approved_only ? run_mounts( result.m_mounts ) : std::move( result.m_mounts ) );

		changed( );
	}

	// a list-only scan knows nothing new about what failed to mount, nor about the content it didn't
	// read.
	void Modpacks::keep_known( std::vector< pack_info_t >& packs ) const {
		for( pack_info_t& pack : packs ) {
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
	}

	// the scan's list; switches and moves made while it ran win over the order it read.
	void Modpacks::take_list( scan_result_t& result ) {
		std::vector< std::string > names;
		for( const pack_order_t& pack : result.m_order )
			names.push_back( pack.m_name );

		std::vector< pack_order_t > order = merge_order( m_order, names );
		for( pack_info_t& pack : result.m_packs ) {
			for( const pack_order_t& entry : order ) {
				if( entry.m_name == pack.m_name )
					pack.m_enabled = entry.m_enabled;
			}
		}

		m_order      = std::move( order );
		m_packs      = std::move( result.m_packs );
		m_left_out   = std::move( result.m_left_out );
		m_generation = std::max( m_generation, result.m_generation );
	}

	void Modpacks::changed( ) {
		get< ModpacksPage >( ).refresh( );

		// the run badge marks a mounted modpack Run mode doesn't allow, whatever mounted it.
		get< run_mode::RunMode >( ).set_unapproved_modpack( unapproved_mounted( ) );

		// a kept level start has the files from before the change, also one that waits for the level's end.
		get< instant_restart::InstantRestart >( ).forget( );

		// a recording writes what is mounted now.
		get< demos::DemoStamps >( ).modpacks_changed( );
	}

	// -- the watch on their folders --

	bool Modpacks::watch_enabled( ) const {
		return config( ).toggle( m_watch_setting );
	}

	void Modpacks::set_watch_enabled( bool on ) {
		config( ).set_toggle( m_watch_setting, on );
	}

	void Modpacks::on_setting( setting_id_t setting ) {
		if( setting == m_watch_setting ) {
			update_watch( );
			changed( );
		}
	}

	void Modpacks::update_watch( ) {
		// the folders to watch now.
		std::vector< std::string > folders;
		if( on( ) && watch_enabled( ) ) {
			const std::string root = folder( );
			for( const pack_info_t& pack : m_packs ) {
				if( pack.m_enabled )
					folders.push_back( folder_in( root, pack.m_name ) );
			}
		}

		if( folders == m_watched && m_watch.watching( ) == !folders.empty( ) )
			return;

		m_watched           = folders;
		const bool watching = !folders.empty( ) && m_watch.start( folders );
		if( !watching )
			m_watch.stop( );

		m_debounce.reset( m_watch.changes( ) );

		// the frames that compare its count.
		const auto on_watch = member_callback< &Modpacks::on_watch_frame >;
		if( watching && !m_watch_listening )
			m_watch_listening = events( ).add_listener< frame_event_t >( on_watch, this );
		else if( !watching && m_watch_listening ) {
			events( ).remove_listener< frame_event_t >( on_watch, this );
			m_watch_listening = false;
		}
	}

	// one atomic load and a comparison per frame; the clock is read only after a change.
	void Modpacks::on_watch_frame( const frame_event_t& ) {
		const std::uint64_t changes = m_watch.changes( );
		if( m_debounce.active( changes ) && m_debounce.update( changes, watch_clock_t::now( ) ) )
			reload_changed( );
	}
}
