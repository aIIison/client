#include "os.h"

#include "memory_page.h"

#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::os {
	namespace {

		// one line of /proc/self/maps.
		struct mapping_t {
			std::uintptr_t m_begin;
			std::uintptr_t m_end;
			protection_t   m_protection;
		};

		protection_t from_permissions( const char* permissions ) noexcept {
			const bool read    = permissions[ 0 ] == 'r';
			const bool write   = permissions[ 1 ] == 'w';
			const bool execute = permissions[ 2 ] == 'x';

			if( execute && write )
				return protection_t::read_write_execute;

			if( execute )
				return read ? protection_t::read_execute : protection_t::execute;

			if( write )
				return protection_t::read_write;

			return read ? protection_t::read : protection_t::none;
		}

		int to_native( protection_t protection ) noexcept {
			switch( protection ) {
			case protection_t::read:
				return PROT_READ;
			case protection_t::read_write:
				return PROT_READ | PROT_WRITE;
			case protection_t::execute:
				return PROT_EXEC;
			case protection_t::read_execute:
				return PROT_READ | PROT_EXEC;
			case protection_t::read_write_execute:
				return PROT_READ | PROT_WRITE | PROT_EXEC;
			case protection_t::none:
				break;
			}

			return PROT_NONE;
		}

		// reads the process's mappings one by one, in address order. the kernel has
		// no VirtualQuery; /proc/self/maps is the one source of the current
		// protection of a page.
		class MappingReader {
		public:
			MappingReader( ) noexcept : m_file{ std::fopen( "/proc/self/maps", "re" ) } {
			}

			~MappingReader( ) {
				if( m_file )
					std::fclose( m_file );
			}

			MappingReader( const MappingReader& )            = delete;
			MappingReader& operator=( const MappingReader& ) = delete;

			bool open( ) const noexcept {
				return m_file != nullptr;
			}

			// false when there are no more.
			bool next( mapping_t& mapping ) noexcept {
				char line[ 256 ];

				while( std::fgets( line, sizeof( line ), m_file ) ) {
					// a long path splits one line over several reads; only the first
					// part holds the range and the permissions.
					const bool first_part = m_line_start;
					m_line_start          = std::strchr( line, '\n' ) != nullptr;

					if( !first_part )
						continue;

					unsigned long begin{ };
					unsigned long end{ };
					char          permissions[ 5 ]{ };

					if( std::sscanf( line, "%lx-%lx %4s", &begin, &end, permissions ) != 3 )
						continue;

					mapping.m_begin      = static_cast< std::uintptr_t >( begin );
					mapping.m_end        = static_cast< std::uintptr_t >( end );
					mapping.m_protection = from_permissions( permissions );

					return true;
				}

				return false;
			}

		private:
			std::FILE* m_file;
			bool       m_line_start{ true };  // the next read starts a line
		};

		// one loaded object as the dynamic loader reports it.
		struct object_t {
			std::uintptr_t m_base;
			std::size_t    m_size;
			std::string    m_path;
		};

		// the mapped span of one object: from its first PT_LOAD segment, where
		// the ELF header lives, to the end of its last.
		bool object_span( const dl_phdr_info& info, std::uintptr_t& base, std::size_t& size ) noexcept {
			std::uintptr_t lowest{ ( std::numeric_limits< std::uintptr_t >::max )( ) };
			std::uintptr_t highest{ };

			for( Elf32_Half index = 0; index < info.dlpi_phnum; ++index ) {
				const Elf32_Phdr& header = info.dlpi_phdr[ index ];
				if( header.p_type != PT_LOAD )
					continue;

				if( header.p_vaddr < lowest )
					lowest = header.p_vaddr;

				if( header.p_vaddr + header.p_memsz > highest )
					highest = header.p_vaddr + header.p_memsz;
			}

			if( highest <= lowest )
				return false;

			const std::uintptr_t first = lowest & ~static_cast< std::uintptr_t >( page_size( ) - 1 );
			base                       = info.dlpi_addr + first;
			size                       = highest - first;

			return true;
		}

		struct objects_t {
			std::vector< object_t > m_objects;
			std::string             m_executable;
		};

		// dl_iterate_phdr's callback for objects( ); 0 goes on.
		int add_object( dl_phdr_info* info, std::size_t, void* context ) {
			auto& state = *static_cast< objects_t* >( context );

			object_t object{ };
			if( !object_span( *info, object.m_base, object.m_size ) )
				return 0;

			// the main program comes first and has no name of its own.
			const char* name = info->dlpi_name ? info->dlpi_name : "";
			if( state.m_objects.empty( ) && !name[ 0 ] )
				object.m_path = state.m_executable;
			else
				object.m_path = name;

			state.m_objects.push_back( std::move( object ) );
			return 0;
		}

		// a snapshot of every loaded object, so callers never run while the
		// loader's lock is held.
		std::vector< object_t > objects( ) {
			objects_t state;
			state.m_executable = executable_path( );
			dl_iterate_phdr( add_object, &state );

			return std::move( state.m_objects );
		}

		const char* base_name( const std::string& path ) noexcept {
			const std::size_t slash = path.rfind( '/' );
			return path.c_str( ) + ( slash == std::string::npos ? 0 : slash + 1 );
		}

		struct containing_t {
			std::uintptr_t m_address;
			std::uintptr_t m_base;  // 0 until an object has the address
		};

		// dl_iterate_phdr's callback for module_containing; 1 stops. only a loaded
		// segment counts, not the gaps between them.
		int find_containing( dl_phdr_info* info, std::size_t, void* context ) {
			auto& state = *static_cast< containing_t* >( context );

			for( Elf32_Half index = 0; index < info->dlpi_phnum; ++index ) {
				const Elf32_Phdr&    header = info->dlpi_phdr[ index ];
				const std::uintptr_t begin  = info->dlpi_addr + header.p_vaddr;

				const bool inside = state.m_address >= begin && state.m_address - begin < header.p_memsz;
				if( header.p_type != PT_LOAD || !inside )
					continue;

				std::size_t size{ };
				return object_span( *info, state.m_base, size ) ? 1 : 0;
			}

			return 0;
		}

		std::size_t read_page_size( ) noexcept {
			const long value = sysconf( _SC_PAGESIZE );
			return value > 0 ? static_cast< std::size_t >( value ) : page_bytes;
		}

	}

	bool query( const void* address, region_t& region ) noexcept {
		const auto target = reinterpret_cast< std::uintptr_t >( address );

		MappingReader mappings;

		if( !mappings.open( ) )
			return false;

		std::uintptr_t previous_end{ };
		mapping_t      mapping{ };
		while( mappings.next( mapping ) ) {
			// the gap before this mapping is unmapped.
			if( target < mapping.m_begin ) {
				region = { previous_end, mapping.m_begin - previous_end, protection_t::none };
				return true;
			}

			if( target < mapping.m_end ) {
				region = { mapping.m_begin, mapping.m_end - mapping.m_begin, mapping.m_protection };
				return true;
			}

			previous_end = mapping.m_end;
		}

		// past the last mapping, the rest of the address space is unmapped.
		constexpr std::uintptr_t last = ( std::numeric_limits< std::uintptr_t >::max )( );
		region                        = { previous_end, last - previous_end, protection_t::none };

		return true;
	}

	bool protect( void* address, std::size_t size, protection_t protection, protection_t* old_protection ) noexcept {
		if( !address || !size )
			return false;

		constexpr std::uintptr_t last = ( std::numeric_limits< std::uintptr_t >::max )( );
		const std::uintptr_t     mask = static_cast< std::uintptr_t >( page_size( ) - 1 );

		const std::uintptr_t first = reinterpret_cast< std::uintptr_t >( address );
		if( first > last - mask || size > last - mask - first )
			return false;

		// mprotect works on whole pages and reports nothing back, so the old
		// protection comes from the mappings, which must agree on every page.
		const std::uintptr_t begin = first & ~mask;
		const std::uintptr_t end   = ( first + size + mask ) & ~mask;

		MappingReader mappings;

		if( !mappings.open( ) )
			return false;

		std::uintptr_t cursor{ begin };
		protection_t   previous{ };
		mapping_t      mapping{ };
		while( cursor < end && mappings.next( mapping ) ) {
			if( mapping.m_end <= cursor )
				continue;

			// a gap, or another protection than the pages before.
			if( mapping.m_begin > cursor || ( cursor != begin && mapping.m_protection != previous ) )
				return false;

			previous = mapping.m_protection;
			cursor   = mapping.m_end;
		}

		if( cursor < end )
			return false;

		if( mprotect( reinterpret_cast< void* >( begin ), end - begin, to_native( protection ) ) != 0 )
			return false;

		if( old_protection )
			*old_protection = previous;

		return true;
	}

	void flush_instruction_cache( const void* address, std::size_t size ) noexcept {
		// x86 keeps its instruction cache coherent; this only orders the write.
		char* begin = const_cast< char* >( static_cast< const char* >( address ) );
		__builtin___clear_cache( begin, begin + size );
	}

	std::size_t page_size( ) noexcept {
		static const std::size_t size = read_page_size( );
		return size;
	}

	void* allocate_pages( std::size_t size, protection_t protection ) noexcept {
		if( !size )
			return nullptr;

		void* memory = mmap( nullptr, size, to_native( protection ), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0 );
		return memory == MAP_FAILED ? nullptr : memory;
	}

	void free_pages( void* address, std::size_t size ) noexcept {
		if( address && size )
			munmap( address, size );
	}

	void for_each_module( module_fn_t callback, void* context ) {
		if( !callback )
			return;

		for( const object_t& object : objects( ) ) {
			// held, a library can't go before the callback is done. the executable can't be held, and never goes.
			void* const held = dlopen( object.m_path.c_str( ), RTLD_LAZY | RTLD_NOLOAD );
			if( !held && module_containing( reinterpret_cast< const void* >( object.m_base ) ) != object.m_base )
				continue;

			const module_info_t information{ object.m_base, object.m_size, object.m_path.c_str( ) };
			const bool          goes_on = callback( information, context );
			free_library( held );

			if( !goes_on )
				return;
		}
	}

	std::uintptr_t find_module( const char* name ) noexcept {
		if( !name || !name[ 0 ] )
			return 0;

		// a name with a slash is a full path; anything else is a file name.
		const bool full_path = std::strchr( name, '/' ) != nullptr;

		for( const object_t& object : objects( ) ) {
			if( object.m_path.empty( ) )
				continue;

			if( std::strcmp( full_path ? object.m_path.c_str( ) : base_name( object.m_path ), name ) == 0 )
				return object.m_base;
		}

		return 0;
	}

	std::uintptr_t module_containing( const void* address ) noexcept {
		if( !address )
			return 0;

		containing_t state{ };
		state.m_address = reinterpret_cast< std::uintptr_t >( address );
		dl_iterate_phdr( find_containing, &state );

		return state.m_base;
	}

	std::string module_path( std::uintptr_t base ) {
		if( !base )
			return { };

		for( object_t& object : objects( ) ) {
			if( object.m_base == base )
				return std::move( object.m_path );
		}

		return { };
	}

	void* module_export( std::uintptr_t base, const char* name ) noexcept {
		if( !base || !name )
			return nullptr;

		// the object at base.
		const std::vector< object_t > loaded = objects( );
		std::size_t                   index{ };
		while( index < loaded.size( ) && loaded[ index ].m_base != base )
			++index;

		if( index == loaded.size( ) || loaded[ index ].m_path.empty( ) )
			return nullptr;

		// RTLD_NOLOAD only finds an object that is already loaded; the matching
		// dlclose drops the reference it added. the main program comes first,
		// and dlopen( nullptr ) is its handle.
		void* handle = index == 0 ? dlopen( nullptr, RTLD_LAZY )
		                          : dlopen( loaded[ index ].m_path.c_str( ), RTLD_LAZY | RTLD_NOLOAD );
		if( !handle )
			return nullptr;

		// dlsym also searches the object's dependencies; GetProcAddress doesn't,
		// so a symbol from another module counts as missing.
		void* symbol = dlsym( handle, name );
		dlclose( handle );

		// the dynamic linker's own handle has an empty search scope, so dlsym
		// on it finds nothing; its exports (__tls_get_addr) are found in the
		// global scope instead, and still only count when they lie in it.
		if( !symbol )
			symbol = dlsym( RTLD_DEFAULT, name );

		return symbol && module_containing( symbol ) == base ? symbol : nullptr;
	}

	void* load_library( const char* path ) noexcept {
		if( !path || !path[ 0 ] )
			return nullptr;

		return dlopen( path, RTLD_NOW | RTLD_LOCAL );
	}

	void free_library( void* library ) noexcept {
		if( library )
			dlclose( library );
	}

	void* library_symbol( void* library, const char* name ) noexcept {
		if( !library || !name )
			return nullptr;

		return dlsym( library, name );
	}

	std::string executable_path( ) {
		char          buffer[ 4096 ];
		const ssize_t length = readlink( "/proc/self/exe", buffer, sizeof( buffer ) );
		if( length <= 0 || static_cast< std::size_t >( length ) >= sizeof( buffer ) )
			return { };

		return std::string( buffer, static_cast< std::size_t >( length ) );
	}

	std::uint32_t current_thread_id( ) noexcept {
		return static_cast< std::uint32_t >( syscall( SYS_gettid ) );
	}

	void debug_print( const char* text ) noexcept {
		if( text )
			std::fputs( text, stderr );
	}

}
