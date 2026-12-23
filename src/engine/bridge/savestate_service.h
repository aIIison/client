#pragma once

#include "console_commands.h"
#include "savestates/savestates.h"

#include <cstddef>
#include <cstdint>

// instant savestates on the engine bridge's frame (#619,
// docs/re/savestates.md): a save or load asked for during a frame runs at the
// start of a later one, once the engine's worker threads have nothing in
// flight. the engine's threading (render queue, threaded host, async mixer,
// queued packets) is switched off from the request until the operation is
// done, by writing the cvars' values directly so no change callback runs;
// the engine reads them every frame. adapted from ChocolateLoading (MIT,
// Copyright (c) 2026 Blenderiste09; see savestates/arena.h).
namespace p2sr {

	enum class savestate_op_t : std::uint8_t {
		save,
		load,
	};

	struct savestate_done_t {
		savestate_op_t m_op;
		std::size_t    m_slot;  // 0 to savestates::slot_limit - 1
		bool           m_ok;
		double         m_ms;     // the operation itself, in milliseconds
		std::size_t    m_bytes;  // the savestate's memory
		const char*    m_error;  // why it failed; empty on success
	};

	using savestate_done_fn_t = void ( * )( void* context, const savestate_done_t& done );

	class SavestateService {
	public:
		// once the engine runs, on the game thread: the engine's objects and
		// its threading cvars. false when instant savestates can't work in
		// this session (problem( ) says why).
		bool connect( const ConsoleCommandRegistry& commands, const savestates::engine_t& engine );

		bool available( ) const noexcept {
			return savestates::available( );
		}

		const char* problem( ) const noexcept {
			return savestates::unavailable_reason( );
		}

		// ask for an operation; done runs on the game thread once it ran (or
		// was dropped by a level change). false when one is already waiting.
		bool request( savestate_op_t op, std::size_t slot, savestate_done_fn_t done, void* context );

		bool pending( ) const noexcept {
			return m_pending;
		}

		// the waiting operation.
		savestate_op_t op( ) const noexcept {
			return m_op;
		}

		std::size_t slot( ) const noexcept {
			return m_slot;
		}

		// what a frame allows a waiting operation.
		struct frame_t {
			bool                           m_in_map;  // a map runs and nothing loads
			const char*                    m_map;
			bool                           m_hold;     // not in this frame (an online guest's data is on its way, #1624)
			const char*                    m_refusal;  // it can't run at all, and why; null when it can
			const savestates::kept_span_t* m_kept;     // what a load leaves as it is; null for nothing more
		};

		// frame_start( frame ) will run the waiting operation.
		bool runs( const frame_t& frame ) const noexcept {
			return m_pending && frame.m_in_map && !frame.m_refusal && !frame.m_hold && m_wait <= 1;
		}

		// the start of a frame. true when the waiting operation ran or was
		// refused; result says how, and finish tells whoever asked once the
		// bridge has caught up with it.
		bool frame_start( const frame_t& frame, savestate_done_t& result );
		void finish( const savestate_done_t& result );

		// late in the frame, after everything that may have set the threading
		// cvars back (a fix re-asserting the render queue): off again, so the
		// engine sees them off when it reads them.
		void frame_end( );

		// the level goes: a waiting operation is dropped, and so are the
		// savestates the guards can't keep across it.
		void level_shutdown( );
		void map_loaded( const char* map );

		// the game quits: a savestate's graphics objects would keep the
		// device's threads running after its module is gone.
		void shutdown( );

	private:
		static constexpr std::size_t thread_variable_count{ 4 };
		// frames the worker threads get to drain after the cvars go off.
		static constexpr std::uint32_t drain_frames{ 4 };

		void force_threading( bool off );

		con_var_t*            m_variables[ thread_variable_count ]{ };
		int                   m_saved_integer[ thread_variable_count ]{ };
		float                 m_saved_float[ thread_variable_count ]{ };
		bool                  m_forced{ };
		bool                  m_pending{ };
		savestate_op_t        m_op{ };
		std::size_t           m_slot{ };
		std::uint32_t         m_wait{ };
		savestate_done_fn_t   m_done{ };
		void*                 m_context{ };
		savestates::outcome_t m_outcome{ };
	};

}
