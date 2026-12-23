#pragma once

#include <atomic>

namespace p2sr::sdk {

	// Source's CFunctor as the material system's call queue and its frame jobs use it (docs/re/world_overlay.md): a VMT
	// of AddRef, Release, the destructors and operator( ). derived_t implements Run( ), which is what the engine runs.
	// there is no virtual destructor, because it would add slots.
	//
	// the queue takes a reference of its own and releases the caller's before it returns. the last Release calls
	// Released( ), which deletes derived_t; a functor that is kept and queued again has a Released( ) of its own.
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
