#pragma once

#include "engine_signatures.h"
#include "materials.h"
#include "thread_pool.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the material system's internals that the frame-queue ring (fixes/fps/queued_frames) works with, down to operand
// positions inside CMaterialSystem::EndFrame (docs/re/fixes.md). each OS's signature file points
// engine_signatures_t::materials_layout at its layout, and the classes at the end read their objects through it.
//
// p2boost found the Windows values in Portal 2 build 23973718. the Linux ones come from GCC's materialsystem.so.
namespace p2sr::material_system {

	// how a build's EndFrame does what the ring repeats.
	enum class build_t : std::uint8_t {
		// MSVC (Windows): EndFrame calls helpers to wait for, build and mark the frame job, reaches tier0
		// through import slots, and keeps the render context in a kernel32 TLS slot.
		msvc,
		// GCC (Linux): EndFrame builds the job in place and checks its status inline, tier0's symbols are
		// relocated into the code, and the render context lives in ELF thread-local storage.
		gcc,
	};

	// an operand inside CMaterialSystem::EndFrame, checked against the byte before it at install. offset 0: not
	// in this build.
	struct operand_t {
		std::ptrdiff_t m_offset;
		std::uint8_t   m_opcode;
	};

	// a field EndFrame writes into a new job before it builds the event. GCC only, where the job is built in
	// place.
	struct job_field_t {
		std::ptrdiff_t m_offset;
		std::uint32_t  m_value;
		std::uint8_t   m_size;
	};

	struct layout_t {
		build_t build;

		// CMaterialSystem around the queued-context ring.
		std::ptrdiff_t hardware_context;
		std::ptrdiff_t queued_contexts;
		std::ptrdiff_t queued_context_size;

		// the CMemoryStack of the queued context's call queue. its constructor or CreateRenderContext reserves it, and
		// only its destructor lets it go. 0: unknown, and the context is freed without it.
		std::ptrdiff_t queued_context_call_stack;

		std::ptrdiff_t current_context_index;
		std::ptrdiff_t thread_mode;
		std::ptrdiff_t default_thread_mode;
		std::ptrdiff_t threading_allowed;
		std::ptrdiff_t force_single_threaded;
		std::ptrdiff_t in_end_frame;
		std::ptrdiff_t active_job;
		std::ptrdiff_t pending_deletions;

		// VProf's enabled flag, from what op_vprof leads to.
		std::ptrdiff_t vprof_enabled;

		// the frame job.
		std::size_t    job_size;
		std::ptrdiff_t job_complete_event;

		// MSVC's flags byte, and its flag for a queued job.
		std::ptrdiff_t job_flags;
		std::uint8_t   job_flag_queue;

		// GCC's status: the job is finished unless it is one of the three waiting values.
		std::ptrdiff_t job_status;
		std::int32_t   job_waiting[ 3 ];

		// GCC's functor, and the fields set before the event.
		std::ptrdiff_t     job_functor;
		std::ptrdiff_t     job_done;
		const job_field_t* job_fields;
		std::size_t        job_field_count;

		// CMemoryStack's size.
		std::ptrdiff_t render_data_stack_size;

		// in materials_lock_render_data: the operands with the stack's index and the stacks.
		std::ptrdiff_t lock_render_data_index;
		std::ptrdiff_t lock_render_data_stacks;

		// the engine's two stacks are an array, and it finds a stack at index * size, so the third has to lie right
		// after them. it overlays render_data_buffer_size bytes there: on MSVC the path buffer, which is only read
		// while the first render context initialises, on GCC the out-of-memory warning count and unreferenced bytes.
		std::ptrdiff_t third_render_data_stack;
		std::ptrdiff_t render_data_buffer_size;

		// GCC inlines the queued context's constructor, so the private one comes from
		// IMaterialSystem::CreateRenderContext( queued ) there. 0: the constructor signature instead.
		std::size_t vmt_materials_create_context;

		// EndFrame's operands in both builds. the first two are import slots on MSVC; on GCC they are a call and
		// VProf's flag itself.
		operand_t op_in_main_thread;    // tier0's ThreadInMainThread
		operand_t op_vprof;             // VProf's profile
		operand_t op_queue_mode;        // mat_queue_mode's global
		operand_t op_shader_api;        // the shader API's global
		operand_t op_thread_pool;       // the thread pool's global, at AddJob on MSVC and YieldWait on GCC
		operand_t op_begin_queue;       // the queued context's BeginQueue
		operand_t op_end_queue;         // its EndQueue
		operand_t op_context_shutdown;  // its Shutdown
		operand_t op_allocate;          // the allocator
		operand_t op_thread_execute;    // the material system's replay of a context

		// the render context's TLS slot: MSVC's index variable; on GCC the GOT base, a relocated address plus a
		// constant, and the TLS index's displacement from it.
		operand_t op_tls;
		operand_t op_tls_got;
		operand_t op_tls_index;

		// MSVC's helpers: the job's IsFinished, WaitForFinish and constructor, the call queue's markers and the
		// function that queues them, the priority cvar, and the context's Init.
		operand_t op_job_finished;
		operand_t op_job_wait;
		operand_t op_job_construct;
		operand_t op_end_marker;
		operand_t op_begin_marker;
		operand_t op_queue_functor;
		operand_t op_priority;
		operand_t op_context_init;

		// GCC's inline job: its two vtables, tier0's CThreadEvent constructor, and the material system's own
		// job pool.
		operand_t op_job_vtable;
		operand_t op_job_vtable_secondary;
		operand_t op_event_construct;
		operand_t op_job_pool;
	};

	// the longest CMemoryStack of either build, for a copy on the stack.
	constexpr std::size_t max_render_data_stack_size{ 0x28 };

	constexpr layout_t make_msvc_layout( ) noexcept {
		layout_t layout{ };
		layout.build                     = build_t::msvc;
		layout.hardware_context          = 0x22f4;
		layout.queued_contexts           = 0x2534;
		layout.queued_context_size       = 0x2b8;
		layout.queued_context_call_stack = 0x1f8;
		layout.current_context_index     = 0x2aa4;
		layout.thread_mode               = 0x2aa8;
		layout.default_thread_mode       = 0x2aac;
		layout.threading_allowed         = 0x2bb5;
		layout.force_single_threaded     = 0x2bb4;
		layout.in_end_frame              = 0x2bb3;
		layout.active_job                = 0x2bbc;
		layout.pending_deletions         = 0x2bcc;
		layout.vprof_enabled             = 0x100c;

		layout.job_size           = 0x44;
		layout.job_complete_event = 0x28;
		layout.job_flags          = 0x1c;
		layout.job_flag_queue     = 8;

		layout.render_data_stack_size  = 0x28;
		layout.lock_render_data_index  = 0x05;
		layout.lock_render_data_stacks = 0x1e;
		layout.third_render_data_stack = 0x50;
		layout.render_data_buffer_size = 0x104;

		layout.op_in_main_thread   = { 0x0b, 0x15 };
		layout.op_vprof            = { 0x2d, 0x0d };
		layout.op_queue_mode       = { 0x84, 0xa1 };
		layout.op_shader_api       = { 0x9f, 0x0d };
		layout.op_thread_pool      = { 0x247, 0x15 };
		layout.op_begin_queue      = { 0x1a9, 0xe8 };
		layout.op_end_queue        = { 0x3ba, 0xe8 };
		layout.op_context_shutdown = { 0x536, 0xe8 };
		layout.op_allocate         = { 0x1ff, 0xe8 };
		layout.op_thread_execute   = { 0x215, 0xb8 };

		layout.op_tls = { 0x59, 0xb9 };

		layout.op_job_finished  = { 0x124, 0xe8 };
		layout.op_job_wait      = { 0x131, 0xe8 };
		layout.op_job_construct = { 0x227, 0xe8 };
		layout.op_end_marker    = { 0x171, 0x68 };
		layout.op_begin_marker  = { 0x1c9, 0x68 };
		layout.op_queue_functor = { 0x186, 0xe8 };
		layout.op_priority      = { 0x237, 0x0d };
		layout.op_context_init  = { 0x476, 0xe8 };

		return layout;
	}

	inline constexpr layout_t msvc_layout{ make_msvc_layout( ) };

	// what GCC's EndFrame writes into a new job before CThreadEvent's constructor: the reference count,
	// JOB_STATUS_UNSERVICED, JP_NORMAL, and the thread pool's bookkeeping as it leaves it.
	inline constexpr job_field_t gcc_job_fields[]{
	    { 0x08, 1, 4 }, { 0x0c, 4, 4 },       { 0x10, 1, 4 },           { 0x14, 0, 4 },
	    { 0x18, 0, 4 }, { 0x1c, 0xff00u, 2 }, { 0x20, 0xffffffffu, 4 }, { 0x24, 0, 4 },
	};

	constexpr layout_t make_gcc_layout( ) noexcept {
		layout_t layout{ };
		layout.build                     = build_t::gcc;
		layout.hardware_context          = 0x22f0;
		layout.queued_contexts           = 0x2530;
		layout.queued_context_size       = 0x2a0;
		layout.queued_context_call_stack = 0x1f8;
		layout.current_context_index     = 0x2a70;
		layout.thread_mode               = 0x2a74;
		layout.default_thread_mode       = 0x2a78;
		layout.threading_allowed         = 0x2b81;
		layout.force_single_threaded     = 0x2b80;
		layout.in_end_frame              = 0x2b7f;
		layout.active_job                = 0x2b8c;
		layout.pending_deletions         = 0x2b9c;

		layout.job_size           = 0x90;
		layout.job_complete_event = 0x28;
		layout.job_status         = 0x0c;
		layout.job_waiting[ 0 ]   = 1;
		layout.job_waiting[ 1 ]   = 2;
		layout.job_waiting[ 2 ]   = 4;
		layout.job_functor        = 0x7c;
		layout.job_done           = 0x80;
		layout.job_fields         = gcc_job_fields;
		layout.job_field_count    = sizeof( gcc_job_fields ) / sizeof( gcc_job_fields[ 0 ] );

		layout.render_data_stack_size  = 0x20;
		layout.lock_render_data_index  = 0x09;
		layout.lock_render_data_stacks = 0x1c;
		layout.third_render_data_stack = 0x40;
		layout.render_data_buffer_size = 0x20;

		layout.vmt_materials_create_context = 118;

		layout.op_in_main_thread   = { 0x0d, 0xe8 };
		layout.op_vprof            = { 0x41, 0xa1 };
		layout.op_queue_mode       = { 0x8b, 0xa1 };
		layout.op_shader_api       = { 0x9e, 0xa1 };
		layout.op_thread_pool      = { 0xb10, 0xa1 };
		layout.op_begin_queue      = { 0x56b, 0xe8 };
		layout.op_end_queue        = { 0x1d0, 0xe8 };
		layout.op_context_shutdown = { 0x83a, 0xe8 };
		layout.op_allocate         = { 0x5db, 0xe8 };
		layout.op_thread_execute   = { 0x5c2, 0x10 };

		layout.op_tls       = { 0x51, 0xbb };
		layout.op_tls_got   = { 0x57, 0xc3 };
		layout.op_tls_index = { 0x5e, 0x1d };

		layout.op_job_vtable           = { 0x63c, 0x00 };
		layout.op_job_vtable_secondary = { 0x643, 0x04 };
		layout.op_event_construct      = { 0x633, 0xe8 };
		layout.op_job_pool             = { 0x65b, 0xe8 };

		return layout;
	}

	inline constexpr layout_t gcc_layout{ make_gcc_layout( ) };

	// every EndFrame operand of a layout, in one list for install's check.
	constexpr std::array< operand_t, 25 > operands( const layout_t& layout ) noexcept {
		return { layout.op_in_main_thread,
		         layout.op_vprof,
		         layout.op_queue_mode,
		         layout.op_shader_api,
		         layout.op_thread_pool,
		         layout.op_begin_queue,
		         layout.op_end_queue,
		         layout.op_context_shutdown,
		         layout.op_allocate,
		         layout.op_thread_execute,
		         layout.op_tls,
		         layout.op_tls_got,
		         layout.op_tls_index,
		         layout.op_job_finished,
		         layout.op_job_wait,
		         layout.op_job_construct,
		         layout.op_end_marker,
		         layout.op_begin_marker,
		         layout.op_queue_functor,
		         layout.op_priority,
		         layout.op_context_init,
		         layout.op_job_vtable,
		         layout.op_job_vtable_secondary,
		         layout.op_event_construct,
		         layout.op_job_pool };
	}

	// a layout has everything its build's ring uses: the operands both builds read and its own, GCC's job, and
	// stacks that fit the copy BeginFrame keeps of one.
	constexpr bool complete( const layout_t& layout ) noexcept {
		const operand_t common[]{
		    layout.op_in_main_thread, layout.op_vprof,          layout.op_queue_mode, layout.op_shader_api,
		    layout.op_thread_pool,    layout.op_begin_queue,    layout.op_end_queue,  layout.op_context_shutdown,
		    layout.op_allocate,       layout.op_thread_execute, layout.op_tls };
		const operand_t msvc[]{ layout.op_job_finished, layout.op_job_wait,     layout.op_job_construct,
		                        layout.op_end_marker,   layout.op_begin_marker, layout.op_queue_functor,
		                        layout.op_priority,     layout.op_context_init };
		const operand_t gcc[]{ layout.op_tls_got,         layout.op_tls_index,
		                       layout.op_job_vtable,      layout.op_job_vtable_secondary,
		                       layout.op_event_construct, layout.op_job_pool };
		const bool      is_gcc = layout.build == build_t::gcc;

		// every operand both builds have, and those of this build but not of the other.
		for( const operand_t& operand : common )
			if( operand.m_offset == 0 )
				return false;

		for( const operand_t& operand : msvc )
			if( ( operand.m_offset != 0 ) == is_gcc )
				return false;

		for( const operand_t& operand : gcc )
			if( ( operand.m_offset != 0 ) != is_gcc )
				return false;

		// what builds GCC's job in place.
		const bool job_known = layout.job_fields && layout.job_field_count != 0 && layout.job_functor != 0;
		if( is_gcc && ( !job_known || layout.vmt_materials_create_context == 0 ) )
			return false;

		// a stack fits the copy, and the third one lies right after the engine's two, inside the bytes it overlays.
		const std::ptrdiff_t stack_size = layout.render_data_stack_size;
		if( stack_size <= 0 || static_cast< std::size_t >( stack_size ) > max_render_data_stack_size )
			return false;

		return layout.third_render_data_stack == 2 * stack_size && layout.render_data_buffer_size >= stack_size;
	}

	static_assert( complete( msvc_layout ) && complete( gcc_layout ) );

}

namespace p2sr::sdk {

	// the running OS's layout. every accessor below needs it, and the ring installs only with one.
	inline const material_system::layout_t& materials_layout( ) noexcept {
		return *game::portal2_engine_signatures( ).materials_layout;
	}

	// CMemoryStack (the public SDK's memstack.h): the parameters Init takes. only Windows' has a commit size.
	struct CMemoryStack {
		std::uint8_t  m_unknown_00[ 0x18 ];
		std::uint32_t m_maxSize;
		std::uint32_t m_alignment;
		std::uint32_t m_commitSize;
		std::uint32_t m_minCommit;

		std::uint32_t commit_size( ) const noexcept {
			return materials_layout( ).build == material_system::build_t::msvc ? m_commitSize : 0;
		}
	};

	static_assert( offsetof( CMemoryStack, m_maxSize ) == 0x18, "CMemoryStack ABI changed" );
	static_assert( offsetof( CMemoryStack, m_alignment ) == 0x1c, "CMemoryStack ABI changed" );
	static_assert( offsetof( CMemoryStack, m_commitSize ) == 0x20, "CMemoryStack ABI changed" );
	static_assert( sizeof( CMemoryStack ) == material_system::max_render_data_stack_size, "CMemoryStack ABI changed" );

	// tier0's g_pMemAlloc.
	class IMemAlloc final : public Interface {
	public:
		static constexpr std::size_t free_slot{ 2 };

		void Free( void* memory ) {
			call_virtual< void, void* >( this, free_slot, memory );
		}
	};

	// a thread-pool job (the public SDK's jobthread.h).
	class CJob final : public Interface {
	public:
		static constexpr std::size_t add_ref_slot{ 0 };
		static constexpr std::size_t release_slot{ 1 };

		int AddRef( ) {
			return call_virtual< int >( this, add_ref_slot );
		}

		int Release( ) {
			return call_virtual< int >( this, release_slot );
		}

		// the CThreadEvent set when the job has finished.
		void* m_CompleteEvent( ) noexcept {
			return &field< std::uint8_t >( materials_layout( ).job_complete_event );
		}

		// Windows' build.
		std::uint8_t& m_flags( ) noexcept {
			return field< std::uint8_t >( materials_layout( ).job_flags );
		}

		// GCC's build: unfinished while it is one of the three waiting values.
		bool waiting( ) noexcept {
			const material_system::layout_t& layout = materials_layout( );
			const std::int32_t               status = field< std::int32_t >( layout.job_status );

			for( const std::int32_t value : layout.job_waiting )
				if( status == value )
					return true;

			return false;
		}

		// GCC's build: what EndFrame writes into a new job around the completion event's constructor. the
		// memory starts zeroed.
		void set_first_fields( ) noexcept {
			const material_system::layout_t& layout = materials_layout( );

			for( std::size_t index = 0; index < layout.job_field_count; ++index ) {
				const material_system::job_field_t& value = layout.job_fields[ index ];

				if( value.m_size == 2 )
					field< std::uint16_t >( value.m_offset ) = static_cast< std::uint16_t >( value.m_value );
				else
					field< std::uint32_t >( value.m_offset ) = value.m_value;
			}
		}

		void set_functor( void* vtable, void* secondary_vtable, void* functor ) noexcept {
			const material_system::layout_t& layout = materials_layout( );
			field< void* >( 0 )                     = vtable;
			field< void* >( sizeof( void* ) )       = secondary_vtable;
			field< void* >( layout.job_functor )    = functor;
			field< bool >( layout.job_done )        = false;
		}
	};

	// the shader API, for the one question EndFrame asks it.
	class CShaderAPI final : public Interface {
	public:
		static constexpr std::size_t threading_allowed_slot{ 143 };

		bool threading_allowed( ) {
			return call_virtual< bool >( this, threading_allowed_slot );
		}
	};

	// a render context that records a frame's calls for a job to replay.
	class CMatQueuedRenderContext final : public Interface {
	public:
		static constexpr std::size_t end_frame_hook_slot{ 221 };
		static constexpr std::size_t own_call_queue_slot{ 225 };

		// what EndFrame runs on the context it recorded into.
		void end_frame_hook( ) {
			call_virtual< void >( this, end_frame_hook_slot );
		}

		// the queue its own calls go to, not GetCallQueue's external one.
		void* own_call_queue( ) {
			return call_virtual< void* >( this, own_call_queue_slot );
		}
	};

	// the material system's own state around its two queued contexts.
	class CMaterialSystem final : public IMaterialSystem {
	public:
		static constexpr std::size_t frame_hook_slot{ 19 };
		static constexpr std::size_t can_end_frame_slot{ 128 };

		// MaterialContextType_t MATERIAL_QUEUED_CONTEXT (public SDK).
		static constexpr int queued_context_type{ 1 };

		// whether EndFrame may end this frame.
		bool can_end_frame( ) {
			return call_virtual< bool >( this, can_end_frame_slot );
		}

		// what EndFrame calls once per frame.
		void frame_hook( ) {
			call_virtual< void, int >( this, frame_hook_slot, 0 );
		}

		// only where the layout has the slot.
		CMatQueuedRenderContext* CreateRenderContext( ) {
			return call_virtual< CMatQueuedRenderContext*, int >(
			    this, materials_layout( ).vmt_materials_create_context, queued_context_type );
		}

		void* hardware_context( ) noexcept {
			return &field< std::uint8_t >( materials_layout( ).hardware_context );
		}

		CMatQueuedRenderContext* queued_context( int index ) noexcept {
			const material_system::layout_t& layout = materials_layout( );

			return &field< CMatQueuedRenderContext >( layout.queued_contexts + index * layout.queued_context_size );
		}

		int& current_context_index( ) noexcept {
			return field< int >( materials_layout( ).current_context_index );
		}

		int thread_mode( ) noexcept {
			return field< int >( materials_layout( ).thread_mode );
		}

		int default_thread_mode( ) noexcept {
			return field< int >( materials_layout( ).default_thread_mode );
		}

		bool threading_allowed( ) noexcept {
			return field< std::uint8_t >( materials_layout( ).threading_allowed ) != 0;
		}

		bool force_single_threaded( ) noexcept {
			return field< std::uint8_t >( materials_layout( ).force_single_threaded ) != 0;
		}

		std::uint8_t& in_end_frame( ) noexcept {
			return field< std::uint8_t >( materials_layout( ).in_end_frame );
		}

		CJob*& m_pActiveAsyncJob( ) noexcept {
			return field< CJob* >( materials_layout( ).active_job );
		}

		int pending_deletions( ) noexcept {
			return field< int >( materials_layout( ).pending_deletions );
		}
	};

}
