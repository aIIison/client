// what a change of the modpacks does in the running game: the mounts, what reloads, the level's restart.
#include "modpacks.h"

#include "assets/asset_mounts.h"
#include "game_state.h"
#include "level_reload.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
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
			if( kept != mounted.size( ) || kept != plan.size( ) )
				return false;

			const bool files = !changes.m_materials.empty( ) || !changes.m_sounds.empty( );
			return !files && changes.m_models == 0 && changes.m_later == 0;
		}

		// what a waiting change says; null when it doesn't wait. held: for a run's timer.
		const char* waiting_text( wait_t wait, bool held ) noexcept {
			// a modpack's own VPK, or the one of its loose sounds, may hold a sound the map streams.
			if( wait == wait_t::streaming )
				return "Applies when you leave the map: a modpack's own VPK or its sounds can't come out while a map "
				       "is "
				       "loaded.";
			if( wait == wait_t::models )
				return "Applies when you leave the map: the game's model reload wasn't found, so models can't change "
				       "in "
				       "a running map.";

			return held ? "Applies at the next load: a run's timer is going, so the level doesn't restart." : nullptr;
		}

		// what a change of a model's files waits for; asked: the level was asked to load again.
		const char* level_end_text( level_reload_t reload, bool restart, bool asked ) noexcept {
			if( !restart )
				return "Model files change at the next load: a run's timer is going, so the level doesn't restart.";
			if( asked && reload == level_reload_t::chamber )
				return "Restarting the chamber: model files change as it loads again.";
			if( asked )
				return "Restarting the level: model files change as it loads again.";
			if( reload == level_reload_t::guest )
				return "Model files change once the host restarts the level, or when you leave the map.";

			return "Model files change when the level loads again, or when you leave the map.";
		}

		// one sentence more of the state.
		void append_sentence( std::string& text, const char* sentence ) {
			if( !text.empty( ) )
				text += ' ';

			text += sentence;
		}

		// one sentence with a count: format takes the count, the noun's plural "s" and the verb's singular
		// "s".
		void append_sentence( std::string& text, const char* format, std::size_t count ) {
			char        sentence[ 192 ];
			const char* plural   = count == 1 ? "" : "s";
			const char* singular = count == 1 ? "s" : "";
			std::snprintf( sentence, sizeof( sentence ), format, count, plural, singular );
			append_sentence( text, sentence );
		}

		// what a change did, for the page and p2sr_modpacks: what reloaded in the running map, and when the
		// rest changes.
		std::string change_text( const changes_t& changes, const applied_t& done, bool mounted ) {
			std::string       text;
			const std::size_t materials = changes.m_materials.size( );

			// materials and textures. a texture the game had loaded may stay as it is until a restart.
			if( materials > Modpacks::max_live_files )
				append_sentence( text, "Reloaded every material: %zu file%s changed.", materials );
			else if( materials > done.m_textures_kept )
				append_sentence( text, "Reloaded %zu material and texture file%s.", materials - done.m_textures_kept );

			if( done.m_textures_kept > 0 )
				append_sentence( text, "%zu texture file%s the game had loaded change%s after a restart.",
				                 done.m_textures_kept );

			const char* models = done.m_models_live ? "Reloaded every loaded model: %zu model file%s changed."
			                                        : "%zu model file%s change%s when the game loads the model again.";
			if( changes.m_models > 0 )
				append_sentence( text, models, changes.m_models );

			// the engine keeps a sound it has played; the client drops a changed one once no map is loaded
			// (docs/re/modpacks.md "Sounds"), where the sound reload was found.
			const char* sounds = done.m_sounds_live
			                         ? "%zu sound file%s change%s the first time the game plays the sound; one "
			                           "already played reloads once no map is loaded."
			                         : "%zu sound file%s change%s the first time the game plays the sound; one "
			                           "already played keeps its old version until a restart.";
			if( !changes.m_sounds.empty( ) )
				append_sentence( text, sounds, changes.m_sounds.size( ) );

			if( changes.m_later > 0 )
				append_sentence( text, "%zu other file%s change%s when the game loads it again.", changes.m_later );

			if( text.empty( ) )
				text = mounted ? "Up to date: nothing changed." : "No modpack is mounted.";

			return text;
		}
	}

	// -- applying the plan --

	bool Modpacks::try_apply( const game_state_t& state ) {
		AssetMounts* mounts = m_sources.m_mounts( m_sources.m_context );
		if( !mounts )
			return false;

		const bool hold = must_hold( state );
		m_held          = m_held || hold;

		const bool   in_map = state.m_map[ 0 ] != '\0';
		const wait_t wait   = apply_wait( m_mounted, m_plan, m_changes, state.m_loading, in_map,
		                                  mounts->models_reload( ) );

		// says nothing: the change applies once the load is done.
		if( wait == wait_t::loading )
			return false;

		// says what it waits for itself, once; the level's own next load is the one a held change waits
		// for.
		if( wait == wait_t::level_end ) {
			wait_for_level_end( state, !hold );
			return false;
		}

		// what doesn't stream comes out now, so a modpack taken out leaves the screen at once; a held
		// change waits whole.
		if( wait == wait_t::streaming && !hold )
			take_out_now( *mounts, state );

		const char* waiting = waiting_text( wait, hold && !m_load_seen );
		if( waiting && m_state != waiting ) {
			m_state = waiting;
			changed( );
		}

		if( waiting )
			return false;
		if( apply( *mounts ) && !hold )
			reload_level( state );
		return true;
	}

	// a change the watch found while a run's timer goes never restarts the level: it waits for the next
	// load, then applies without one.
	bool Modpacks::must_hold( const game_state_t& state ) const {
		if( !m_quiet_reload || level_reload( state ) == level_reload_t::none )
			return false;
		if( changes_nothing( m_mounted, m_plan, m_changes ) )
			return false;

		return m_held || ( m_sources.m_run_going && m_sources.m_run_going( m_sources.m_context ) );
	}

	bool Modpacks::apply( AssetMounts& mounts ) {
		applied_t done;
		change_mounts( mounts, done );

		done.m_sounds_live = !m_changes.m_sounds.empty( ) && mounts.sounds_reload( );
		if( done.m_sounds_live )
			queue_sounds( );

		const bool nothing = changes_nothing( m_mounted, m_plan, m_changes );
		m_held             = false;
		m_load_seen        = false;
		m_mounted          = std::move( m_plan );
		m_plan             = { };
		m_plan_pending     = false;

		// once the mounts changed: the sounds' headers come from the files as they are now.
		const bool streams = std::any_of( m_mounted.begin( ), m_mounted.end( ),
		                                  []( const mount_t& mount ) { return mount.m_streams; } );
		mounts.read_sound_files( streams, m_changes.m_sounds );

		if( !nothing || !m_quiet_reload )
			m_state = change_text( m_changes, done, !m_mounted.empty( ) );

		m_changes      = { };
		m_quiet_reload = false;

		return !nothing;
	}

	// a change that only takes mounts out takes just those out; any other takes out everything in front
	// of the ones that stay and mounts the plan's in front of them.
	void Modpacks::change_mounts( AssetMounts& mounts, applied_t& done ) {
		const std::vector< std::size_t > out          = leaving( m_mounted, m_plan );
		const bool                       only_removes = removal_only( m_mounted, m_plan );
		const std::size_t                added = only_removes ? 0 : m_plan.size( ) - kept_tail( m_mounted, m_plan );
		if( out.empty( ) && added == 0 )
			return;

		// as the file system does before it changes a search path.
		mounts.settle( );
		for( const std::size_t index : out )
			mounts.unmount( m_mounted[ index ].m_base.c_str( ) );

		// each goes to the head, so the last first.
		for( std::size_t index = added; index-- > 0; )
			mounts.mount( m_plan[ index ].m_base.c_str( ) );

		done.m_textures_kept = reload_textures( mounts );

		// every loaded model, read again from the mounts as they are now, before anything draws or
		// streams one from the old ones.
		if( m_changes.m_models > 0 )
			done.m_models_live = mounts.reload_models( );
	}

	// the changed materials and textures; returns how many textures stay as they are. a changed texture
	// reloads in place only where the client can make the materials let go of its old handles.
	std::size_t Modpacks::reload_textures( AssetMounts& mounts ) {
		std::vector< std::string >& paths = m_changes.m_materials;
		if( paths.empty( ) )
			return 0;
		if( paths.size( ) <= max_live_files )
			return mounts.reload_files( &changed_file, &paths );

		mounts.reload_all( );
		if( mounts.textures_reload( ) )
			return 0;

		const auto texture = []( const std::string& path ) { return ends_with( path, ".vtf" ); };
		return static_cast< std::size_t >( std::count_if( paths.begin( ), paths.end( ), texture ) );
	}

	// every loaded sound whose file changed is dropped later, once no map is loaded (try_drop_sounds):
	// never inside a running map or in the frame one was left.
	void Modpacks::queue_sounds( ) {
		std::vector< std::string >& pending = m_sounds_pending;
		pending.insert( pending.end( ), m_changes.m_sounds.begin( ), m_changes.m_sounds.end( ) );
		std::sort( pending.begin( ), pending.end( ) );
		pending.erase( std::unique( pending.begin( ), pending.end( ) ), pending.end( ) );

		m_menu_frames = 0;
	}

	// -- the level --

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

		// the state says so too.
		const level_reload_t reload = level_reload( state );
		if( reload == level_reload_t::guest )
			append_sentence( m_state, "Every change shows once the host restarts the level." );
		else if( restart_level( reload ) )
			append_sentence( m_state, reload == level_reload_t::chamber
			                              ? "Restarted the chamber so every change shows."
			                              : "Restarted the level so every change shows." );
	}

	void Modpacks::wait_for_level_end( const game_state_t& state, bool restart ) {
		const auto level_end = member_callback< &Modpacks::on_level_end >;
		if( !m_level_end_listening )
			m_level_end_listening = m_sources.m_events->add_listener< level_end_event_t >( level_end, this );
		if( m_level_end_waiting )
			return;

		m_level_end_waiting         = true;
		const level_reload_t reload = level_reload( state );
		m_restart_asked             = restart && reload != level_reload_t::guest && restart_level( reload );
		m_state                     = level_end_text( reload, restart, m_restart_asked );
		changed( );
	}

	void Modpacks::on_level_end( const level_end_event_t& ) {
		const bool restarted = m_restart_asked;
		stop_level_end( );

		AssetMounts* mounts = m_sources.m_mounts( m_sources.m_context );
		if( !m_plan_pending || m_scanning || !mounts )
			return;

		// the level's entities are still there, but nothing draws or thinks any more until the next map's
		// are made from the models as they are now. a change that has to wait for no map at all (a VPK a
		// sound may stream from) still waits.
		const wait_t wait = apply_wait( m_mounted, m_plan, m_changes, false, true, mounts->models_reload( ) );
		if( wait != wait_t::none && wait != wait_t::level_end )
			return;

		if( apply( *mounts ) && restarted )
			append_sentence( m_state, "Restarted the level so every change shows." );

		changed( );
	}

	void Modpacks::stop_level_end( ) {
		const auto level_end = member_callback< &Modpacks::on_level_end >;
		if( m_level_end_listening )
			m_sources.m_events->remove_listener< level_end_event_t >( level_end, this );

		m_level_end_listening = false;
		m_level_end_waiting   = false;
		m_restart_asked       = false;
	}

	// -- the sounds --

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

	// -- the plan --

	void Modpacks::take_out_now( AssetMounts& mounts, const game_state_t& state ) {
		std::vector< mount_t > now = removal_now( m_mounted, m_plan );
		if( now.size( ) == m_mounted.size( ) )
			return;

		changes_t changes = sort_changes( changed_paths( m_mounted, now ) );
		if( apply_wait( m_mounted, now, changes, state.m_loading, true, mounts.models_reload( ) ) != wait_t::none )
			return;

		// what comes out now, then the rest as the plan again.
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
}
