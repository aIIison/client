#include "sound_reload.h"

#include "engine_signatures.h"
#include "interfaces/filesystem.h"
#include "interfaces/sound.h"
#include "text.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace p2sr {

	namespace {
		constexpr std::size_t max_depth{ 64 };  // a red-black tree of 65535 nodes is at most 32 deep
		constexpr std::size_t max_name{ 260 };
		constexpr const char* sound_folder{ "sound/" };

		// the characters in front of a sound's name that pick how it mixes. the engine skips the same ones
		// (docs/re/modpacks.md "Sounds").
		bool sound_character( char letter ) noexcept {
			return letter != '\0' && std::strchr( "*?!#@(><^)}$", letter ) != nullptr;
		}
	}

	std::string sound_file_path( const char* name ) {
		if( !name )
			return { };

		while( sound_character( *name ) )
			++name;

		if( !*name )
			return { };

		// in lowercase, every run of slashes one '/'.
		std::string path{ sound_folder };

		for( ; *name; ++name ) {
			const char letter = *name == '\\' ? '/' : lowercase( *name );
			if( letter == '/' && path.back( ) == '/' )
				continue;

			path.push_back( letter );
		}

		return path;
	}

	int sound_source_type( const std::string& path ) noexcept {
		if( ends_with( path, ".wav" ) )
			return 1;

		if( ends_with( path, ".mp3" ) )
			return 2;

		return 0;
	}

	bool SoundReload::supported( const game::engine_signatures_t& signatures ) noexcept {
		const bool sounds_known = signatures.sound_purge && signatures.sound_wave_cache_flush;
		const bool cache_known  = signatures.sound_cache_init && signatures.sound_header_cache;
		const bool slots_known  = signatures.file_system_find_or_add_file_name_slot &&
		                         signatures.audio_source_cache_unload_slot;

		if( !sound_mixer_t::known( signatures ) )
			return false;

		return sounds_known && cache_known && slots_known;
	}

	bool SoundReload::install( const Module& engine, const game::engine_signatures_t& signatures ) {
		if( installed( ) )
			return true;

		sound_mixer_t mixer;
		if( !supported( signatures ) || !mixer.find( engine, signatures ) )
			return false;

		const Address purge   = engine.find( signatures.sound_purge );
		const Address init    = engine.find( signatures.sound_cache_init );
		const Address headers = engine.find( signatures.sound_header_cache );
		const Address flush   = engine.find( signatures.sound_wave_cache_flush );

		if( !purge || !flush )
			return false;

		if( !init || !headers )
			return false;

		// the globals are operands in those functions, and all of them are in the engine's own image.
		const Address sounds = purge.operand( signatures.xref_sound_purge_sfx_table );
		const Address cache  = init.operand( signatures.xref_sound_cache_init_cache );
		const Address waves  = flush.operand( signatures.xref_sound_wave_cache_flush_cache );
		if( !engine.contains( sounds, sizeof( sdk::sfx_table_map_t ) ) || !engine.contains( cache, sizeof( void* ) ) ||
		    !engine.contains( waves, sizeof( void* ) ) )
			return false;

		m_mixer      = mixer;
		m_cache      = cache.as< sdk::CAudioSourceCache* const* >( );
		m_master     = headers.operand< std::uint8_t >( signatures.xref_sound_header_cache_master );
		m_wave_cache = waves.as< sdk::CAsyncWavDataCache* const* >( );
		m_sounds     = sounds.as< const sdk::sfx_table_map_t* >( );
		m_owner      = ModuleWatch{ m_sounds };

		return true;
	}

	void SoundReload::remove( ) noexcept {
		// what this changed in the header cache isn't for the engine to save.
		if( sdk::sound_header_cache_t* cache = m_changed_headers ? headers( ) : nullptr ) {
			set_reads_files( *cache, false );
			cache->m_flags &= static_cast< std::uint8_t >( ~sdk::sound_header_cache_t::changed );
		}

		m_reads_files     = false;
		m_changed_headers = false;
		m_sounds          = nullptr;
		m_owner           = { };
	}

	sdk::sound_header_cache_t* SoundReload::headers( ) const noexcept {
		if( !installed( ) || !m_owner.mapped( ) || !*m_cache )
			return nullptr;

		using cache_t  = sdk::sound_header_cache_t;
		cache_t* cache = ( *m_cache )->master( m_master );
		if( !cache || cache->m_version != cache_t::expected_version || cache->m_check != cache_t::checks_size )
			return nullptr;

		return cache;
	}

	void SoundReload::set_reads_files( sdk::sound_header_cache_t& cache, bool on ) noexcept {
		if( on == m_reads_files )
			return;

		// the flag comes off, and goes back as it was. a cache the game had to build itself looks at the files already
		// and never had it.
		constexpr std::uint8_t never_checks{ sdk::sound_header_cache_t::never_checks_files };

		if( on )
			m_never_checked = cache.m_flags & never_checks;

		const int others = cache.m_flags & ~never_checks;
		cache.m_flags    = static_cast< std::uint8_t >( others | ( on ? 0 : m_never_checked ) );
		m_reads_files    = on;
	}

	void SoundReload::read_files( bool on, sdk::IFileSystem& file_system, const std::vector< std::string >& changed ) {
		sdk::sound_header_cache_t* cache = on || m_reads_files ? headers( ) : nullptr;
		if( !cache )
			return;

		set_reads_files( *cache, on );
		m_changed_headers = true;

		// off, reload( ) reads the game's own files again.
		if( !on )
			return;

		// the changed files as the cache knows them: by the file system's handles.
		std::vector< void* > files;
		files.reserve( changed.size( ) );

		for( const std::string& path : changed )
			files.push_back( file_system.FindOrAddFileName( path.c_str( ) ) );

		std::sort( files.begin( ), files.end( ), std::less< void* >{ } );

		// their entries get a size no file has and count as not compared yet, so the engine's next lookup reads the
		// header, also of a file as long as the one before. the engine never takes an entry out, so every node up to
		// the count is one.
		auto& entries = cache->m_entries;

		for( std::size_t index = 0; entries.m_pMemory && index < entries.m_NumElements; ++index ) {
			auto& node = entries.m_pMemory[ index ];
			if( !std::binary_search( files.begin( ), files.end( ), node.key, std::less< void* >{ } ) )
				continue;

			node.elem.m_header_size = 0;
			node.elem.m_file_size   = sdk::sound_header_entry_t::unchecked;
		}
	}

	bool SoundReload::find_changed( contains_fn_t contains, void* context, std::vector< target_t >& targets ) const {
		// the table is a red-black tree. it is walked in order, with the nodes still to visit on a stack.
		const auto*   nodes = m_sounds->m_pMemory;
		std::uint16_t at    = m_sounds->m_Root;
		std::uint16_t stack[ max_depth ];
		std::size_t   depth{ };
		char          name[ max_name ];

		while( nodes && ( at != invalid_list_index || depth > 0 ) ) {
			// down to the leftmost node; one deeper than a tree can be is not a tree.
			if( at != invalid_list_index ) {
				if( depth == max_depth )
					return false;

				stack[ depth++ ] = at;
				at               = nodes[ at ].m_Left;
				continue;
			}

			// then that node, and what is right of it next.
			const std::uint16_t node = stack[ --depth ];
			at                       = nodes[ node ].m_Right;

			sdk::CSfxTable* sfx = nodes[ node ].elem;
			if( !sfx )
				continue;

			// did its file change?
			name[ 0 ]         = '\0';
			const char* found = sfx->getname( name, static_cast< int >( sizeof( name ) ) );

			const std::string path = sound_file_path( found );
			if( !path.empty( ) && contains( context, path.c_str( ) ) )
				targets.push_back( { sfx, sound_source_type( path ), false, false } );
		}

		return true;
	}

	void SoundReload::drop_sources( std::vector< target_t >& targets ) {
		// the mixer reads the channels on its own thread, under this lock.
		m_mixer.lock( );

		// which of the changed sounds does a channel play?
		const int max_channels = static_cast< int >( m_mixer.m_max_channels );
		const int count        = std::clamp( *m_mixer.m_active_count, 0, max_channels );

		for( int index = 0; index < count; ++index ) {
			const int channel = m_mixer.m_active_list[ index ];
			if( channel < 0 || channel >= max_channels )
				continue;

			const sdk::CSfxTable* playing = m_mixer.m_channels[ channel ].sfx;

			for( target_t& target : targets )
				target.m_playing = target.m_playing || target.m_sfx == playing;
		}

		// the others lose their source, as the purge does it.
		for( target_t& target : targets ) {
			if( target.m_playing )
				continue;

			sdk::CAudioSource*& source = target.m_sfx->pSource( );
			target.m_loaded            = source != nullptr;

			if( source ) {
				source->CacheUnload( );
				source->destroy( );
				source = nullptr;
			}
		}

		m_mixer.unlock( );
	}

	SoundReload::result_t SoundReload::reload( contains_fn_t contains, void* context ) {
		result_t result;
		if( !contains || !headers( ) || !*m_wave_cache )
			return result;

		std::vector< target_t > targets;
		if( !find_changed( contains, context, targets ) || targets.empty( ) )
			return result;

		drop_sources( targets );

		// as the purge ends: the wave data cache lets go of every unlocked entry, among them the data of the sources
		// just deleted.
		bool dropped{ };

		for( const target_t& target : targets )
			dropped = dropped || ( target.m_loaded && !target.m_playing );

		if( dropped )
			( *m_wave_cache )->Flush( );

		// the header cache reads each one's header again from the file the file system finds now. that goes for a sound
		// without a source too: the cache's own check runs only the first time it is asked for a sound.
		m_changed_headers = true;

		for( const target_t& target : targets ) {
			if( target.m_playing ) {
				++result.m_playing;
				continue;
			}

			if( target.m_type != 0 )
				( *m_cache )->RebuildCacheEntry( target.m_type, false, target.m_sfx );

			if( target.m_loaded )
				++result.m_reloaded;
		}

		return result;
	}

}
