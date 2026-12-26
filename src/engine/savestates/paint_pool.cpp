#include "paint_pool.h"

#include "client/blobulator.h"
#include "vstdlib/job_thread.h"

namespace p2sr::savestates::paint_pool {

	namespace {

		// the client's own two globals: the pool, and how many blob renderers use it. the last one destroys it.
		sdk::IThreadPool** g_pool{ };
		int*               g_users{ };

		// vstdlib's.
		function_pointer_t< Free< sdk::IThreadPool*( ) > >           g_create{ };
		function_pointer_t< Free< void( sdk::IThreadPool* pool ) > > g_destroy{ };

		// one of the users is us.
		bool g_held{ };

		// as the game's first blob renderer makes it.
		sdk::IThreadPool* make( ) {
			sdk::IThreadPool* const pool = g_create( );
			if( !pool )
				return nullptr;

			sdk::ThreadPoolStartParams_t start{ };
			start.nThreads    = 3;
			start.fDistribute = sdk::TRS_TRUE;
			start.nStackSize  = 0x8000;

			if( pool->Start( start, "BlobulatorJobs" ) )
				return pool;

			g_destroy( pool );
			return nullptr;
		}

	}

	bool find( ) {
		const found_signature_t made  = sdk::blob_pool_made.find( );
		const Address           pool  = made.mark( 1 ).lead( );
		const Address           users = made.mark( 2 ).lead( );

		const Module client = sdk::client( );
		if( !client.writable( pool, sizeof( *g_pool ) ) || !client.writable( users, sizeof( *g_users ) ) )
			return false;

		g_create  = &sdk::CreateNewThreadPool;
		g_destroy = &sdk::DestroyThreadPool;
		if( !g_create || !g_destroy )
			return false;

		g_pool  = pool.as< sdk::IThreadPool** >( );
		g_users = users.as< int* >( );

		return true;
	}

	sdk::IThreadPool* hold( ) {
		if( g_held || !g_pool )
			return held( );

		// no paint was drawn in this level yet.
		if( !*g_users )
			*g_pool = make( );

		if( !*g_pool )
			return nullptr;

		++*g_users;
		g_held = true;

		return *g_pool;
	}

	sdk::IThreadPool* held( ) noexcept {
		return g_held ? *g_pool : nullptr;
	}

	void release( ) {
		if( !g_held )
			return;

		g_held = false;
		if( --*g_users )
			return;

		// no renderer is left to do it.
		( *g_pool )->Stop( -1 );
		g_destroy( *g_pool );
		*g_pool = nullptr;
	}

}
