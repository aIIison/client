#pragma once

#include <cstddef>
#include <cstdint>

// the calls a loaded ELF module makes into other libraries (Linux only, for
// instant savestates: #706, docs/re/savestates.md "Linux").
namespace p2sr::os {

	struct import_t {
		const char* m_name;
		void*       m_replacement;
	};

	// make the module's own imports of these names lead to the replacements;
	// no other module is affected. for a module that was just mapped
	// (watch_library_loads), before any of its code runs. reads only the
	// module's image, so it is safe inside the dynamic loader. false when the
	// image has no dynamic symbols or can't be written.
	bool redirect_imports( std::uintptr_t base, const import_t* imports, std::size_t count ) noexcept;

	// the address of a function the module at base exports, read from its
	// image alone. null when it has none of that name.
	void* elf_export( std::uintptr_t base, const char* name ) noexcept;

}
