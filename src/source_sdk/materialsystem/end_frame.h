#pragma once

#include "address.h"
#include "function.h"
#include "linux_build.h"
#include "opcodes.h"

#include <cstddef>
#include <cstdint>

// what the code of CMaterialSystem::EndFrame names, for the frame-queue ring to do the same (docs/re/fixes.md, "The
// layout"). it is too far into the function for its signature's marks, and an install checks every one of them.
// MSVC's EndFrame calls helpers to wait for, build and mark the frame job, and GCC's does that in place.
namespace p2sr::sdk {
	class CJob;
	class CMaterialSystem;
	class CMatQueuedRenderContext;
	class CShaderAPI;
	class IThreadPool;
}

namespace p2sr::sdk::end_frame {

	// an address or a number in that code.
	struct operand_t {
		std::ptrdiff_t m_offset;  // from the start of EndFrame; 0: this OS's doesn't have it
		std::uint8_t   m_opcode;  // the byte before it: the opcode, or its ModRM, SIB or displacement

		constexpr bool present( ) const noexcept {
			return m_offset != 0;
		}

		// whether the code there is the expected one.
		bool matches( Address end_frame ) const noexcept {
			return end_frame.operand< std::uint8_t >( m_offset - 1 ) == m_opcode;
		}

		template < typename value_t = Address >
		value_t value( Address end_frame ) const noexcept {
			return end_frame.operand< value_t >( m_offset );
		}

		// the function that a call there goes to.
		Address called( Address end_frame ) const noexcept {
			return end_frame.add( m_offset ).rel32( );
		}

		// the address of a function or variable of another module: MSVC names the import slot that holds it.
		Address imported( Address end_frame ) const noexcept {
			return os::linux_build ? value( end_frame ) : value( end_frame ).operand( 0 );
		}
	};

	// where it stands on each OS.
	constexpr operand_t operand( operand_t windows, operand_t on_linux ) noexcept {
		return os::linux_build ? on_linux : windows;
	}

	inline constexpr operand_t not_there{ };

	// -- both builds' --

	// tier0's ThreadInMainThread, which GCC calls directly.
	using in_main_thread_t                    = Free< bool( ) >;
	inline constexpr operand_t in_main_thread = operand( { 0x0b, x86::call_absolute }, { 0x0d, x86::call_rel32 } );

	// VProf's profile.
	inline constexpr operand_t vprof = operand( { 0x2d, x86::ecx_absolute }, { 0x41, x86::mov_eax_moffs } );

	// where it says that it is on. GCC names that itself.
	inline const int* vprof_enabled( Address end_frame ) noexcept {
		return vprof.imported( end_frame ).add( os::linux_build ? 0 : 0x100c ).as< const int* >( );
	}

	// the variables that point to mat_queue_mode, to the shader API and to vstdlib's thread pool. the pool's is where
	// MSVC adds the job, and where GCC waits for one.
	inline constexpr operand_t queue_mode  = operand( { 0x84, x86::mov_eax_moffs }, { 0x8b, x86::mov_eax_moffs } );
	inline constexpr operand_t shader_api  = operand( { 0x9f, x86::ecx_absolute }, { 0x9e, x86::mov_eax_moffs } );
	inline constexpr operand_t thread_pool = operand( { 0x247, x86::edx_absolute }, { 0xb10, x86::mov_eax_moffs } );

	// a queued context's BeginQueue, which takes over the state of the one recorded before it, EndQueue and Shutdown.
	using begin_queue_t                         = void( CMatQueuedRenderContext* context, CMatQueuedRenderContext* recorded );
	using end_queue_t                           = void( CMatQueuedRenderContext* context, bool replay );
	using context_shutdown_t                    = void( CMatQueuedRenderContext* context );
	inline constexpr operand_t begin_queue      = operand( { 0x1a9, x86::call_rel32 }, { 0x56b, x86::call_rel32 } );
	inline constexpr operand_t end_queue        = operand( { 0x3ba, x86::call_rel32 }, { 0x1d0, x86::call_rel32 } );
	inline constexpr operand_t context_shutdown = operand( { 0x536, x86::call_rel32 }, { 0x83a, x86::call_rel32 } );

	// the material system's replay of a context, for a job.
	using thread_execute_t                    = void( CMaterialSystem* materials, CMatQueuedRenderContext* context );
	inline constexpr operand_t thread_execute = operand( { 0x215, x86::mov_eax_imm32 }, { 0x5c2, 16 } );

	// the allocator.
	using allocate_t                    = Free< void*( std::size_t size ) >;
	inline constexpr operand_t allocate = operand( { 0x1ff, x86::call_rel32 }, { 0x5db, x86::call_rel32 } );

	// each thread's render context. MSVC: the variable with its TLS index. GCC: a relocated address, the constant that
	// makes it the GOT's, and how far from there the index entry is.
	inline constexpr operand_t tls       = operand( { 0x59, x86::mov_ecx_imm32 }, { 0x51, x86::mov_ebx_imm32 } );
	inline constexpr operand_t tls_got   = operand( not_there, { 0x57, x86::add_ebx } );
	inline constexpr operand_t tls_index = operand( not_there, { 0x5e, x86::ebx_and_address } );

	// -- MSVC's --

	// a queued context's Init.
	using context_init_t                    = void( void* context, CMaterialSystem* materials, void* hardware_context );
	inline constexpr operand_t context_init = operand( { 0x476, x86::call_rel32 }, not_there );

	// the job's constructor, IsFinished and WaitForFinish, and the ConVar that has it marked for the pool's queue.
	using job_construct_t                    = CJob*( void* memory, void* functor, const char* description );
	using job_finished_t                     = bool( CJob* job );
	using job_wait_t                         = bool( CJob* job, std::uint32_t timeout );
	inline constexpr operand_t job_construct = operand( { 0x227, x86::call_rel32 }, not_there );
	inline constexpr operand_t job_finished  = operand( { 0x124, x86::call_rel32 }, not_there );
	inline constexpr operand_t job_wait      = operand( { 0x131, x86::call_rel32 }, not_there );
	inline constexpr operand_t priority      = operand( { 0x237, x86::ecx_absolute }, not_there );

	// the markers around a frame's calls, and what queues them.
	using queue_functor_t                    = void( void* call_queue, CShaderAPI* shader_api, void* marker );
	inline constexpr operand_t queue_functor = operand( { 0x186, x86::call_rel32 }, not_there );
	inline constexpr operand_t begin_marker  = operand( { 0x1c9, x86::push_imm32 }, not_there );
	inline constexpr operand_t end_marker    = operand( { 0x171, x86::push_imm32 }, not_there );

	// -- GCC's --

	// tier0's constructor of the job's CThreadEvent, and the job's two method tables.
	using event_construct_t                         = void( void* event, bool manual_reset );
	inline constexpr operand_t event_construct      = operand( not_there, { 0x633, x86::call_rel32 } );
	inline constexpr operand_t job_vtable           = operand( not_there, { 0x63c, x86::at_eax } );
	inline constexpr operand_t job_vtable_secondary = operand( not_there, { 0x643, 4 } );

	// the material system's own pool of one thread, which it makes when it is first asked for.
	using job_pool_t                    = IThreadPool*( CMaterialSystem* materials );
	inline constexpr operand_t job_pool = operand( not_there, { 0x65b, x86::call_rel32 } );

	// all of them, for the check.
	inline constexpr operand_t operands[]{
	    in_main_thread,
	    vprof,
	    queue_mode,
	    shader_api,
	    thread_pool,
	    begin_queue,
	    end_queue,
	    context_shutdown,
	    allocate,
	    thread_execute,
	    tls,
	    tls_got,
	    tls_index,
	    job_finished,
	    job_wait,
	    job_construct,
	    priority,
	    end_marker,
	    begin_marker,
	    queue_functor,
	    context_init,
	    job_vtable,
	    job_vtable_secondary,
	    event_construct,
	    job_pool,
	};

}
