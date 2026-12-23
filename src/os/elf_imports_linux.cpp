#include "elf_imports.h"

#include <elf.h>
#include <sys/mman.h>

#include <cstring>

namespace p2sr::os {

	namespace {

		constexpr std::uintptr_t page_mask{ 0xfff };

		struct dynamic_t {
			std::uintptr_t    m_base{ };
			const Elf32_Phdr* m_headers{ };
			std::size_t       m_header_count{ };
			Elf32_Sym*        m_symbols{ };
			const char*       m_strings{ };
			const Elf32_Rel*  m_relocations[ 2 ]{ };  // the data's and the PLT's
			std::size_t       m_relocation_count[ 2 ]{ };
		};

		bool read_dynamic( std::uintptr_t base, dynamic_t& out ) noexcept {
			const auto* header = reinterpret_cast< const Elf32_Ehdr* >( base );
			if( !base || std::memcmp( header->e_ident, ELFMAG, SELFMAG ) != 0 ||
			    header->e_ident[ EI_CLASS ] != ELFCLASS32 )
				return false;

			out.m_base         = base;
			out.m_headers      = reinterpret_cast< const Elf32_Phdr* >( base + header->e_phoff );
			out.m_header_count = header->e_phnum;
			const Elf32_Dyn* dynamic{ };

			for( std::size_t index = 0; index < out.m_header_count; ++index )
				if( out.m_headers[ index ].p_type == PT_DYNAMIC )
					dynamic = reinterpret_cast< const Elf32_Dyn* >( base + out.m_headers[ index ].p_vaddr );

			if( !dynamic )
				return false;

			// older loaders add the module's base to these in place, newer ones don't.
			const auto pointer = [ & ]( Elf32_Addr value ) { return value < base ? base + value : value; };

			for( ; dynamic->d_tag != DT_NULL; ++dynamic ) {
				switch( dynamic->d_tag ) {
				case DT_SYMTAB:
					out.m_symbols = reinterpret_cast< Elf32_Sym* >( pointer( dynamic->d_un.d_ptr ) );
					break;
				case DT_STRTAB:
					out.m_strings = reinterpret_cast< const char* >( pointer( dynamic->d_un.d_ptr ) );
					break;
				case DT_REL:
					out.m_relocations[ 0 ] = reinterpret_cast< const Elf32_Rel* >( pointer( dynamic->d_un.d_ptr ) );
					break;
				case DT_RELSZ:
					out.m_relocation_count[ 0 ] = dynamic->d_un.d_val / sizeof( Elf32_Rel );
					break;
				case DT_JMPREL:
					out.m_relocations[ 1 ] = reinterpret_cast< const Elf32_Rel* >( pointer( dynamic->d_un.d_ptr ) );
					break;
				case DT_PLTRELSZ:
					out.m_relocation_count[ 1 ] = dynamic->d_un.d_val / sizeof( Elf32_Rel );
					break;
				default:
					break;
				}
			}

			return out.m_symbols && out.m_strings;
		}

		// the protection the module's own headers give the page of address.
		int own_protection( const dynamic_t& module, std::uintptr_t address ) noexcept {
			for( std::size_t index = 0; index < module.m_header_count; ++index ) {
				const Elf32_Phdr&    header = module.m_headers[ index ];
				const std::uintptr_t start  = ( module.m_base + header.p_vaddr ) & ~page_mask;
				if( header.p_type != PT_LOAD || address < start ||
				    address >= module.m_base + header.p_vaddr + header.p_memsz )
					continue;

				return ( header.p_flags & PF_R ? PROT_READ : 0 ) | ( header.p_flags & PF_W ? PROT_WRITE : 0 ) |
				       ( header.p_flags & PF_X ? PROT_EXEC : 0 );
			}

			return PROT_READ;
		}

		// call write with the pages of [address, address + size) writable.
		template < typename write_t >
		bool write_pages( const dynamic_t& module, std::uintptr_t address, std::size_t size, write_t write ) noexcept {
			void* const       page  = reinterpret_cast< void* >( address & ~page_mask );
			const std::size_t bytes = ( address & page_mask ) + size;

			const int own = own_protection( module, address );
			if( !( own & PROT_WRITE ) && mprotect( page, bytes, own | PROT_READ | PROT_WRITE ) != 0 )
				return false;

			write( );

			if( !( own & PROT_WRITE ) )
				mprotect( page, bytes, own );

			return true;
		}

		// glibc announces a new module before it relocates it, and from 2.42
		// on after it: then its first relative relocation holds an address.
		bool relocated( const dynamic_t& module ) noexcept {
			for( std::size_t index = 0; index < module.m_relocation_count[ 0 ]; ++index )
				if( ELF32_R_TYPE( module.m_relocations[ 0 ][ index ].r_info ) == R_386_RELATIVE )
					return *reinterpret_cast< const std::uintptr_t* >(
					           module.m_base + module.m_relocations[ 0 ][ index ].r_offset ) >= module.m_base;

			return false;
		}

		const import_t* wanted( const char* name, const import_t* imports, std::size_t count ) noexcept {
			for( std::size_t index = 0; index < count; ++index )
				if( std::strcmp( name, imports[ index ].m_name ) == 0 )
					return &imports[ index ];

			return nullptr;
		}

	}

	bool redirect_imports( std::uintptr_t base, const import_t* imports, std::size_t count ) noexcept {
		dynamic_t module;

		if( !read_dynamic( base, module ) )
			return false;

		const bool done = relocated( module );
		bool       ok   = true;

		for( std::size_t table = 0; table < 2; ++table ) {
			for( std::size_t index = 0; index < module.m_relocation_count[ table ]; ++index ) {
				const Elf32_Rel&  relocation = module.m_relocations[ table ][ index ];
				const std::size_t number     = ELF32_R_SYM( relocation.r_info );
				if( !number )
					continue;

				Elf32_Sym& symbol = module.m_symbols[ number ];
				if( symbol.st_shndx != SHN_UNDEF )
					continue;

				const import_t* const import = wanted( module.m_strings + symbol.st_name, imports, count );
				if( !import )
					continue;

				const std::uintptr_t target = reinterpret_cast< std::uintptr_t >( import->m_replacement );

				if( !done ) {
					// the symbol becomes the module's own, at the replacement:
					// the loader takes it from here for every relocation.
					ok = write_pages( module, reinterpret_cast< std::uintptr_t >( &symbol ), sizeof( symbol ),
					                  [ & ] {
						                  symbol.st_info  = ELF32_ST_INFO( STB_LOCAL, ELF32_ST_TYPE( symbol.st_info ) );
						                  symbol.st_other = STV_HIDDEN;
						                  symbol.st_value = target - base;
						                  symbol.st_shndx = 1;
					                  } ) &&
					     ok;
					continue;
				}

				const std::uintptr_t site = base + relocation.r_offset;
				const int            type = ELF32_R_TYPE( relocation.r_info );
				if( type != R_386_PC32 && type != R_386_32 && type != R_386_GLOB_DAT && type != R_386_JMP_SLOT )
					continue;

				ok = write_pages( module, site, sizeof( std::uintptr_t ),
				                  [ & ] {
					                  // a call's relocation counts from after its 4 bytes.
					                  const std::uintptr_t value = type == R_386_PC32 ? target - site - 4 : target;
					                  std::memcpy( reinterpret_cast< void* >( site ), &value, sizeof( value ) );
				                  } ) &&
				     ok;
			}
		}

		return ok;
	}

	void* elf_export( std::uintptr_t base, const char* name ) noexcept {
		dynamic_t module;

		if( !read_dynamic( base, module ) )
			return nullptr;

		// the strings follow the symbols.
		const auto* const end = reinterpret_cast< const Elf32_Sym* >( module.m_strings );
		for( const Elf32_Sym* symbol = module.m_symbols; symbol + 1 <= end; ++symbol )
			if( symbol->st_shndx != SHN_UNDEF && std::strcmp( module.m_strings + symbol->st_name, name ) == 0 )
				return reinterpret_cast< void* >( base + symbol->st_value );

		return nullptr;
	}

}
