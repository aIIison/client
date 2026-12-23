#pragma once

#include <atomic>

namespace p2sr::sdk {

	// Source's CFunctor ABI as the material system's call queue and its frame
	// jobs use it: AddRef (slot 0), Release (slot 1), then operator(), which
	// is slot 3 on Windows (after one destructor) and slot 4 on Linux (after
	// GCC's two; docs/re/world_overlay.md). Both run Run, and the slots before
	// them are never called. The queue AddRefs a functor it takes and
	// Releases the caller's reference before returning; the last Release
	// calls derived_t::Released( ), which deletes it unless derived_t has its
	// own (a functor kept and queued again, engine/world/scene_depth.h). derived_t
	// implements Run(). There is deliberately no virtual destructor, which
	// would add slots: Released deletes derived_t.
	template < typename derived_t >
	class Functor {
	public:
		Functor( )                           = default;
		Functor( const Functor& )            = delete;
		Functor& operator=( const Functor& ) = delete;

		virtual int AddRef( ) {
			return m_references.fetch_add( 1, std::memory_order_acq_rel ) + 1;
		}

		virtual int Release( ) {
			const int remaining = m_references.fetch_sub( 1, std::memory_order_acq_rel ) - 1;
			if( remaining == 0 )
				static_cast< derived_t* >( this )->Released( );

			return remaining;
		}

		// keeps Run in slot 3; the engine never calls it.
		virtual void Unused( ) {
		}

		// operator() on Windows (slot 3).
		virtual void Run( ) = 0;

		// operator() on Linux (slot 4).
		virtual void RunAfterDestructors( ) {
			Run( );
		}

		// the last reference went.
		void Released( ) {
			delete static_cast< derived_t* >( this );
		}

	protected:
		~Functor( ) = default;

		// a kept functor takes its one reference again before it is queued.
		void rearm( ) noexcept {
			m_references.store( 1, std::memory_order_release );
		}

	private:
		std::atomic_int m_references{ 1 };
	};

}
