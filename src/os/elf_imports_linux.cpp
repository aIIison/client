#include "elf_imports.h"

#include "memory_page.h"

#include <elf.h>
#include <sys/mman.h>

#include <cstring>

namespace p2sr::os {

	namespace {

		constexpr std::uintptr_t page_mask{ page_bytes - 1 };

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

			// the segment that lists the tables below.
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

		// writes over the module's own memory; a page that isn't writable is so
		// only meanwhile.
		bool write_memory( const dynamic_t& module, std::uintptr_t address, const void* bytes,
		                   std::size_t size ) noexcept {
			void* const       page   = reinterpret_cast< void* >( address & ~page_mask );
			const std::size_t length = ( address & page_mask ) + size;

			const int own = own_protection( module, address );
			if( !( own & PROT_WRITE ) && mprotect( page, length, own | PROT_READ | PROT_WRITE ) != 0 )
				return false;

			std::memcpy( reinterpret_cast< void* >( address ), bytes, size );

			if( !( own & PROT_WRITE ) )
				mprotect( page, length, own );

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

		// before the loader resolved the module: the symbol becomes the module's
		// own, at the replacement, and the loader takes it from here for every
		// relocation.
		bool define_symbol( const dynamic_t& module, Elf32_Sym& symbol, std::uintptr_t target ) noexcept {
			Elf32_Sym own = symbol;
			own.st_info   = ELF32_ST_INFO( STB_LOCAL, ELF32_ST_TYPE( symbol.st_info ) );
			own.st_other  = STV_HIDDEN;
			own.st_value  = target - module.m_base;
			own.st_shndx  = 1;

			return write_memory( module, reinterpret_cast< std::uintptr_t >( &symbol ), &own, sizeof( own ) );
		}

		// after it: the relocation's place gets the replacement. false only when it
		// couldn't be written.
		bool replace_target( const dynamic_t& module, const Elf32_Rel& relocation, std::uintptr_t target ) noexcept {
			const std::uintptr_t site  = module.m_base + relocation.r_offset;
			std::uintptr_t       value = target;

			switch( ELF32_R_TYPE( relocation.r_info ) ) {
			case R_386_PC32:
				// a call counts from after its 4 bytes.
				value = target - site - 4;
				break;
			case R_386_32:
			case R_386_GLOB_DAT:
			case R_386_JMP_SLOT:
				break;
			default:
				return true;
			}

			return write_memory( module, site, &value, sizeof( value ) );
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

				// only a symbol another module defines is an import.
				Elf32_Sym& symbol = module.m_symbols[ number ];
				if( symbol.st_shndx != SHN_UNDEF )
					continue;

				const import_t* const import = wanted( module.m_strings + symbol.st_name, imports, count );
				if( !import )
					continue;

				const std::uintptr_t target = reinterpret_cast< std::uintptr_t >( import->m_replacement );

				if( done )
					ok = replace_target( module, relocation, target ) && ok;
				else
					ok = define_symbol( module, symbol, target ) && ok;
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
