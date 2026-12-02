#include "sound_reload.h"

#include "engine_signatures.h"
#include "text.h"
#include "vmt.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace p2sr {

	namespace {
		// the engine's sound table is a CUtlMap< FileNameHandle_t, CSfxTable* >
		// (public SDK, utlrbtree.h): its nodes at +4, the root's index at
		// +0x10, 0xffff for none. a node: left, right, parent, tag (16 bits
		// each), the key, the value.
		constexpr std::ptrdiff_t   map_nodes{ 0x4 };
		constexpr std::ptrdiff_t   map_root{ 0x10 };
		constexpr std::size_t      node_size{ 0x10 };
		constexpr std::ptrdiff_t   node_right{ 0x2 };
		constexpr std::ptrdiff_t   node_value{ 0xc };
		constexpr std::uint16_t    no_node{ 0xffff };
		constexpr std::size_t      max_depth{ 64 };  // a red-black tree of 65535 nodes is at most 32 deep
		constexpr std::size_t      max_name{ 260 };
		constexpr std::string_view sound_folder{ "sound/" };

		// the characters in front of a sound's name that pick how it mixes
		// (the engine's own skip of them, docs/re/modpacks.md "Sounds").
		bool sound_character( char letter ) noexcept {
			return letter != '\0' && std::strchr( "*?!#@(><^)}$", letter ) != nullptr;
		}

		std::uint16_t node_at( const std::uint8_t* nodes, std::uint16_t index, std::ptrdiff_t offset ) noexcept {
			std::uint16_t value{ };
			std::memcpy( &value, nodes + index * node_size + offset, sizeof( value ) );
			return value;
		}

		struct target_t {
			std::uint8_t* m_sfx;
			int           m_type;
			bool          m_playing;
			bool          m_loaded;  // it had a source: the engine played or precached it
		};
	}

	std::string sound_file_path( const char* name ) {
		if( !name )
			return { };
		while( sound_character( *name ) )
			++name;
		if( !*name )
			return { };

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
		return signatures.sound_stop_all && signatures.sound_purge && signatures.sound_cache_init && signatures.sound_wave_cache_flush && signatures.wave_cache_flush_slot &&
		       signatures.sound_mutex_module && signatures.thread_mutex_lock_export &&
		       signatures.thread_mutex_unlock_export && signatures.sound_channel_size && signatures.sound_max_channels && signatures.audio_source_cache_unload_slot &&
		       signatures.audio_source_cache_rebuild_slot;
	}

	bool SoundReload::install( const Module& engine, const game::engine_signatures_t& signatures ) {
		if( installed( ) )
			return true;
		if( !engine || !supported( signatures ) )
			return false;

		const Module tier0{ signatures.sound_mutex_module };
		if( !tier0 )
			return false;

		const Address stop_all = engine.find( signatures.sound_stop_all );
		const Address purge    = engine.find( signatures.sound_purge );
		const Address init     = engine.find( signatures.sound_cache_init );
		const Address flush    = engine.find( signatures.sound_wave_cache_flush );
		auto*         lock     = tier0.export_function< mutex_fn_t >( signatures.thread_mutex_lock_export );
		auto*         unlock   = tier0.export_function< mutex_fn_t >( signatures.thread_mutex_unlock_export );
		if( !stop_all || !purge || !init || !flush || !lock || !unlock )
			return false;

		// every global the operands name is in the engine's own image.
		const Address mutex    = stop_all.at< std::uintptr_t >( signatures.xref_sound_stop_all_mutex );
		const Address count    = stop_all.at< std::uintptr_t >( signatures.xref_sound_stop_all_active_count );
		const Address list     = stop_all.at< std::uintptr_t >( signatures.xref_sound_stop_all_active_list );
		const Address channels = stop_all.at< std::uintptr_t >( signatures.xref_sound_stop_all_channels );
		const Address sounds   = purge.at< std::uintptr_t >( signatures.xref_sound_purge_sfx_table );
		const Address cache    = init.at< std::uintptr_t >( signatures.xref_sound_cache_init_cache );
		const Address waves    = flush.at< std::uintptr_t >( signatures.xref_sound_wave_cache_flush_cache );
		const bool    inside   = engine.contains( mutex ) && engine.contains( count, sizeof( int ) ) &&
		                    engine.contains( list, sizeof( std::int16_t ) * signatures.sound_max_channels ) &&
		                    engine.contains( channels, signatures.sound_channel_size * signatures.sound_max_channels ) && engine.contains( sounds, map_root + 2 ) &&
		                    engine.contains( cache, sizeof( void* ) ) && engine.contains( waves, sizeof( void* ) );
		if( !inside )
			return false;

		m_signatures   = &signatures;
		m_mutex        = mutex.as< void* >( );
		m_lock         = lock;
		m_unlock       = unlock;
		m_active_count = count.as< const int* >( );
		m_active_list  = list.as< const std::int16_t* >( );
		m_channels     = channels.as< const std::uint8_t* >( );
		m_cache        = cache.as< void* const* >( );
		m_wave_cache   = waves.as< void* const* >( );
		m_sounds       = sounds.as< const std::uint8_t* >( );
		m_owner        = ModuleWatch{ m_sounds };
		return true;
	}

	void SoundReload::remove( ) noexcept {
		m_sounds = nullptr;
		m_owner  = { };
	}

	SoundReload::result_t SoundReload::reload( contains_fn_t contains, void* context ) {
		result_t result;
		if( !installed( ) || !contains || !m_owner.mapped( ) || !*m_cache || !*m_wave_cache )
			return result;

		const game::engine_signatures_t& signatures = *m_signatures;

		// every sound in the table whose file changed, in order.
		std::vector< target_t > targets;
		const auto*             nodes = Address{ m_sounds }.at< const std::uint8_t* >( map_nodes );
		std::uint16_t           stack[ max_depth ];
		std::size_t             depth{ };
		std::uint16_t           at = Address{ m_sounds }.at< std::uint16_t >( map_root );
		char                    name[ max_name ];
		while( nodes && ( at != no_node || depth > 0 ) ) {
			if( at != no_node ) {
				if( depth == max_depth )
					return result;  // not a tree as it should be: touch nothing
				stack[ depth++ ] = at;
				at               = node_at( nodes, at, 0 );
				continue;
			}

			const std::uint16_t node = stack[ --depth ];
			at                       = node_at( nodes, node, node_right );
			auto* sfx                = Address{ nodes + node * node_size }.at< std::uint8_t* >( node_value );
			if( !sfx )
				continue;

			name[ 0 ]               = '\0';
			const char*       found = call_virtual< const char*, char*, int >( sfx, signatures.sfx_get_name_slot, name, static_cast< int >( sizeof( name ) ) );
			const std::string path  = sound_file_path( found );
			if( !path.empty( ) && contains( context, path.c_str( ) ) )
				targets.push_back( { sfx, sound_source_type( path ), false, false } );
		}
		if( targets.empty( ) )
			return result;

		// the mixer reads the channels on its own thread: under its lock, the
		// changed sounds no channel plays lose their source, as the purge
		// does it.
		m_lock( m_mutex );
		const int count = std::clamp( *m_active_count, 0, static_cast< int >( signatures.sound_max_channels ) );
		for( int index = 0; index < count; ++index ) {
			const int channel = m_active_list[ index ];
			if( channel < 0 || channel >= static_cast< int >( signatures.sound_max_channels ) )
				continue;
			const auto* playing = Address{ m_channels + channel * signatures.sound_channel_size }.at< const std::uint8_t* >( signatures.sound_channel_sfx );
			for( target_t& target : targets )
				target.m_playing = target.m_playing || target.m_sfx == playing;
		}
		for( target_t& target : targets ) {
			if( target.m_playing ) {
				++result.m_playing;
				continue;
			}

			auto** source   = reinterpret_cast< void** >( target.m_sfx + signatures.sfx_source );
			target.m_loaded = *source != nullptr;
			if( *source ) {
				call_virtual< void >( *source, signatures.audio_source_cache_unload_slot );
				call_virtual< void, int >( *source, signatures.audio_source_delete_slot, 1 );
				*source = nullptr;
			}
		}
		m_unlock( m_mutex );

		// as the purge ends: the wave data cache lets go of every unlocked
		// entry, among them the data of the sources just deleted.
		bool dropped{ };
		for( const target_t& target : targets )
			dropped = dropped || ( target.m_loaded && !target.m_playing );
		if( dropped )
			call_virtual< void, int >( *m_wave_cache, signatures.wave_cache_flush_slot, 1 );

		// the header cache reads each dropped one's header again from the
		// file the file system finds now; its size check alone runs only
		// once. a sound never loaded has nothing stale: its first play reads
		// the file, and its entry isn't touched (a rebuild adds one).
		for( const target_t& target : targets ) {
			if( target.m_playing || !target.m_loaded )
				continue;
			if( target.m_type != 0 )
				call_virtual< void, int, bool, void* >( *m_cache, signatures.audio_source_cache_rebuild_slot, target.m_type, false, target.m_sfx );
			++result.m_reloaded;
		}

		return result;
	}

}
