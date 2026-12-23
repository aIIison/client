#include "paint_pool.h"

#include "engine_signatures.h"
#include "interfaces/thread_pool.h"
#include "module.h"

namespace p2sr::savestates::paint_pool {

	namespace {

		using create_fn_t  = sdk::IThreadPool*(P2SR_CDECL*)( );
		using destroy_fn_t = void( P2SR_CDECL* )( sdk::IThreadPool* pool );

		// the client's own two globals: the pool, and how many blob renderers use it. the last one destroys it.
		sdk::IThreadPool** g_pool{ };
		int*               g_users{ };
		create_fn_t        g_create{ };
		destroy_fn_t       g_destroy{ };

		// one of the users is us.
		bool g_held{ };

		// as the game's first blob renderer makes it.
		sdk::IThreadPool* make( ) {
			sdk::IThreadPool* const pool = g_create( );
			if( !pool )
				return nullptr;

			sdk::thread_pool_start_t start{ };
			start.m_threads    = 3;
			start.m_distribute = 1;
			start.m_stack_size = 0x8000;

			if( pool->Start( start, "BlobulatorJobs" ) )
				return pool;

			g_destroy( pool );
			return nullptr;
		}

	}

	bool find( ) {
		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
		const Module                     client{ signatures.client_module };
		const Module                     vstdlib{ signatures.vstdlib_module };

		// the renderer's constructor, where it makes the pool.
		const Address site = client.find( signatures.paint_pool_made );
		if( !site )
			return false;

		const Address pool  = site.operand< Address >( signatures.xref_paint_pool );
		const Address users = site.operand< Address >( signatures.xref_paint_pool_users );
		if( !client.writable( pool, sizeof( *g_pool ) ) || !client.writable( users, sizeof( *g_users ) ) )
			return false;

		g_create  = vstdlib.export_function< create_fn_t >( "CreateNewThreadPool" );
		g_destroy = vstdlib.export_function< destroy_fn_t >( "DestroyThreadPool" );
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
		( *g_pool )->Stop( );
		g_destroy( *g_pool );
		*g_pool = nullptr;
	}

}
