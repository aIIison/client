#pragma once

#include <cstdint>

// calling conventions and compiler attributes for 32-bit x86, the one place
// besides build defines where the project uses macros (docs/style.md).
// Windows' game is built with MSVC: member functions are __thiscall, COM and
// Win32 __stdcall. Linux' is built with GCC and DXVK-native, where all of them
// are cdecl with this as the first argument, so the macros expand to nothing.
#if !defined( _M_IX86 ) && !defined( __i386__ )
#error "Portal 2 is 32-bit x86; build with the vs2022-x86 or linux-x86 preset"
#endif

#if defined( _MSC_VER )

// calling an engine member function: this in ecx.
#define P2SR_THISCALL __thiscall
// COM methods (D3D9) and Win32 callbacks.
#define P2SR_STDCALL __stdcall
// free functions, varargs and engine callbacks such as console commands.
#define P2SR_CDECL __cdecl

// a hook callback that replaces a member function. MSVC can't declare a static
// function __thiscall, so it is __fastcall, where P2SR_EDX names the unused
// second register argument. the original is called through P2SR_THISCALL:
//     static void P2SR_THISCALL_HOOK Paint( void* self P2SR_EDX, int mode );
#define P2SR_THISCALL_HOOK __fastcall
#define P2SR_EDX           , void*

#define P2SR_FORCEINLINE __forceinline
#define P2SR_NOINLINE    __declspec( noinline )
// a function without prologue or epilogue; its body is inline assembly only.
#define P2SR_NAKED __declspec( naked )

// defines `void P2SR_CDECL name( )`, a thunk for a patched call site that has
// no ordinary calling convention (see registers_t below). MSVC code needs
// only 4-byte stack alignment, so the pointer to the saved registers is
// pushed as is.
#define P2SR_REGISTER_THUNK( name, dispatch )                                                                          \
	extern "C" void P2SR_CDECL dispatch( ::p2sr::os::registers_t* registers );                                         \
	P2SR_NAKED void P2SR_CDECL name( ) {                                                                               \
		__asm pushad __asm push esp __asm call dispatch __asm add esp, 4 __asm popad __asm ret                         \
	}

#elif defined( __GNUC__ )  // GCC and Clang

#define P2SR_THISCALL
#define P2SR_STDCALL
#define P2SR_CDECL

// GCC passes this as the first stack argument, so a hook callback is a plain
// cdecl function and there is no edx argument.
#define P2SR_THISCALL_HOOK
#define P2SR_EDX

#define P2SR_FORCEINLINE inline __attribute__( ( always_inline ) )
#define P2SR_NOINLINE    __attribute__( ( noinline ) )
#define P2SR_NAKED       __attribute__( ( naked ) )

// the same thunk in AT&T syntax. GCC-built code expects a 16-byte aligned stack
// at every call, so the thunk realigns it and keeps the old one in ebx, which
// dispatch saves and popal restores. hidden visibility keeps the call direct.
// clang-format off
#define P2SR_REGISTER_THUNK( name, dispatch )                                                                   \
	extern "C" __attribute__( ( visibility( "hidden" ) ) ) void dispatch( ::p2sr::os::registers_t* registers ); \
	P2SR_NAKED void name( ) {                                                                                   \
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

	// every general register at a patched call site, in pushad order.
	// P2SR_REGISTER_THUNK( name, dispatch ), used at namespace scope, defines a
	// thunk that a CallSitePatch calls from code with no usable convention. it
	// calls dispatch with the registers and restores them, changes included, but
	// not the flags. dispatch has C linkage, so its name is unique in the program.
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
