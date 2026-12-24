#pragma once

#include <atomic>

namespace p2sr::sdk {

	// Source's CFunctor as the call queue and frame jobs use it (docs/re/world_overlay.md); derived_t implements
	// Run( ). it has no virtual destructor, which would add slots. the queue takes its own reference and releases the
	// caller's; the last Release calls Released( ), which deletes derived_t unless it has one of its own.
	template < typename derived_t >
	class Functor {
	public:
		Functor( )                           = default;
		Functor( const Functor& )            = delete;
		Functor& operator=( const Functor& ) = delete;

		// slot 0.
		virtual int AddRef( ) {
			return m_references.fetch_add( 1, std::memory_order_acq_rel ) + 1;
		}

		// slot 1.
		virtual int Release( ) {
			const int remaining = m_references.fetch_sub( 1, std::memory_order_acq_rel ) - 1;
			if( remaining == 0 )
				static_cast< derived_t* >( this )->Released( );

			return remaining;
		}

		// slot 2 is a destructor in the engine's own, which it never calls here; this keeps Run in slot 3.
		virtual void Unused( ) {
		}

		// slot 3: operator( ) on Windows, after its one destructor.
		virtual void Run( ) = 0;

		// slot 4: operator( ) on Linux, after GCC's two destructors.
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
