#pragma once

#include <cstdint>

// calling conventions and compiler attributes for 32-bit x86, the one place
// besides build defines where the project uses macros (docs/style.md).
//
// on Windows the game is built with MSVC: member functions are __thiscall
// (this in ecx, the callee pops its arguments), COM and Win32 are __stdcall.
// on Linux the game is built with GCC: every function is cdecl, member
// functions take this as the first stack argument, and DXVK-native's COM
// methods are cdecl too (its windows_base.h defines __stdcall away). so every
// convention below expands to nothing on Linux, where the default is right.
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

// a hook callback that replaces a member function. MSVC can't declare a
// static function __thiscall, so the callback is __fastcall: this arrives in
// ecx and edx is an unused second register argument, which P2SR_EDX names.
// write a callback as
//     static void P2SR_THISCALL_HOOK Paint( void* self P2SR_EDX, int mode );
// and call the original through a P2SR_THISCALL function pointer.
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

// the same thunk as the MSVC version, in AT&T syntax. GCC-built code expects
// a 16-byte aligned stack at every call, which a patched call site doesn't
// promise after pushal, so the thunk realigns it and keeps the old stack
// pointer in ebx (callee-saved, restored by popal). dispatch has C linkage,
// so the assembler sees its plain name; hidden visibility keeps the call a
// direct one inside our own module.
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
	//
	// P2SR_REGISTER_THUNK( name, dispatch ) defines a thunk that a
	// CallSitePatch can call from code with no usable calling convention (a
	// value live in esi, a frame read through ebp). it saves every register,
	// aligns the stack to 16 bytes where GCC-built code expects it, and calls
	//     extern "C" void P2SR_CDECL dispatch( os::registers_t* registers );
	// then restores the registers, including any the dispatch function
	// changed, and returns to the patched code. flags are not preserved, as
	// after any call. dispatch has C linkage, so its name must be unique in
	// the program; name it after the hook. use the macro at namespace scope.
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
