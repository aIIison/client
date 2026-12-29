#pragma once

#include <cstdint>
#include <type_traits>

// calling conventions and compiler words for 32-bit x86 (docs/contracts.md), the one place besides build defines
// where the project uses macros. they have MSVC's names, and what MSVC has itself is written as it is.
#if !defined( _M_IX86 ) && !defined( __i386__ )
#error "Portal 2 is 32-bit x86; build with the vs2022-x86 or linux-x86 preset"
#endif

#if defined( _MSC_VER )

// before __edx below: Clang's own version of this header, which scripts/lint.py reads, has a variable of that name.
#include <intrin.h>

// free functions, varargs and the callbacks the game gets, such as console commands, are plain functions of ours.
static_assert( std::is_same_v< void ( * )( ), void( __cdecl* )( ) >, "the game expects __cdecl, the default" );

// the unused second argument of a hook callback that replaces a member function. MSVC can't declare a static function
// __thiscall, so it is __fastcall, which has this in ecx too:
//     static void __fastcall Paint( void* self, __edx, int mode );
#define __edx void*

#define __noinline __declspec( noinline )

// defines `void name( )`, a thunk for a patched call site that has no
// ordinary calling convention (see registers_t below). MSVC code needs only 4-byte
// stack alignment, so the pointer to the saved registers is pushed as is.
// clang-format off
#define __register_thunk( name, dispatch )                                                     \
	extern "C" void dispatch( ::p2sr::os::registers_t* registers );                            \
	__declspec( naked ) void name( ) {                                                         \
		__asm pushad __asm push esp __asm call dispatch __asm add esp, 4 __asm popad __asm ret \
	}
// clang-format on

#elif defined( __GNUC__ )  // GCC and Clang

// on Linux every call is cdecl with this as the first argument, so the build defines __thiscall, __stdcall and
// __fastcall as nothing (CMakeLists.txt). without that Clang would take them for its own words, with this in ecx.
static_assert( std::is_same_v< void ( * )( void* ), void( __thiscall* )( void* ) >,
               "build this file with p2sr_configure_target" );

namespace p2sr::os {
	// Linux has no edx argument: this one takes no room among the others. an empty struct would take four bytes in GCC.
	// only the game may call a function with it: GCC may inline a call of ours, which has no __edx, and then every
	// argument after the object lands one parameter too early.
	struct no_edx_t {
		int m_nothing[ 0 ];
	};
	static_assert( sizeof( no_edx_t ) == 0, "it would move the arguments after it" );
}

#define __edx ::p2sr::os::no_edx_t

#define __noinline __attribute__( ( noinline ) )

// the same thunk in AT&T syntax. GCC-built code expects a 16-byte aligned stack at every
// call; the old one stays in ebx, which dispatch saves.
// clang-format off
#define __register_thunk( name, dispatch )                                                                      \
	extern "C" __attribute__( ( visibility( "hidden" ) ) ) void dispatch( ::p2sr::os::registers_t* registers ); \
	__attribute__( ( naked ) ) void name( ) {                                                                   \
		asm( "pushal\n\t"                                                                                       \
		     "movl %esp, %ebx\n\t"                                                                              \
		     "andl $-16, %esp\n\t"                                                                              \
		     "subl $12, %esp\n\t"                                                                               \
		     "pushl %ebx\n\t"                                                                                   \
		     "call " #dispatch "\n\t"                                                                           \
		     "movl %ebx, %esp\n\t"                                                                              \
		     "popal\n\t"                                                                                        \
		     "ret\n\t" );                                                                                       \
	}
// clang-format on

#else
#error "unsupported compiler: P2SR Client builds with MSVC, Clang or GCC"
#endif

namespace p2sr::os {

	// every general register at a patched call site, in pushad order. __register_thunk
	// defines a thunk for a CallSitePatch in code with no usable convention: it calls dispatch
	// with them and restores them, changes included, but not the flags.
	struct registers_t {
		std::uint32_t m_edi;
		std::uint32_t m_esi;
		std::uint32_t m_ebp;
		std::uint32_t m_esp;  // the thunk's return address is at m_esp; read-only
		std::uint32_t m_ebx;
		std::uint32_t m_edx;
		std::uint32_t m_ecx;
		std::uint32_t m_eax;
	};

	static_assert( sizeof( registers_t ) == 32, "pushad saves eight 32-bit registers" );

}
