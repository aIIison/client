#include "faded_models.h"

#include "client/entities.h"
#include "engine/render_view.h"
#include "materialsystem/material_system.h"
#include "model_backdrop.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace p2sr {

	namespace {
		// below this much of its model a shadow is gone. a shadow map can't hold a lighter one.
		constexpr float shadow_shown{ 0.5f };

		void**& table_pointer( sdk::IClientRenderable& renderable ) noexcept {
			return *reinterpret_cast< void*** >( &renderable );
		}
	}

	FadedModels*                                                 FadedModels::m_instance{ };
	std::array< FadedModels::table_t, FadedModels::table_count > FadedModels::m_tables;

	FadedModels::~FadedModels( ) {
		remove( );
	}

	bool FadedModels::install( const sources_t& sources ) noexcept {
		if( m_instance || !sources.m_client )
			return false;

		if( !sources.m_render_view || !sources.m_materials || !sources.m_backdrop )
			return false;

		// remove( ) had taken them all.
		for( BackdropCall& call : m_calls )
			call.Released( );

		m_sources  = sources;
		m_instance = this;

		return true;
	}

	void FadedModels::remove( ) noexcept {
		if( m_instance != this )
			return;

		begin( );

		for( table_t& table : m_tables ) {
			table.m_DrawModel.remove( );
			table.m_GetClientModelRenderable.remove( );
			table.m_game = nullptr;
		}

		// queued calls run on the render thread; let each one finish before its code goes away.
		for( BackdropCall& call : m_calls ) {
			for( int waited = 0; !call.take( ) && waited < 1000; ++waited )
				std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
		}

		m_sources  = { };
		m_instance = nullptr;
	}

	void FadedModels::end( ) noexcept {
		begin( );

		if( BackdropCall* const call = m_instance == this ? free_call( ) : nullptr )
			queue( *call, step_t::drop, 0.0f );
	}

	// -- the models --

	bool FadedModels::add( sdk::C_BaseEntity& entity, float shown ) noexcept {
		if( m_instance != this || m_count == m_models.size( ) )
			return false;

		// our copy of its class's table, once.
		sdk::IClientRenderable& renderable = entity.renderable( );
		if( !table_of( &renderable ) ) {
			table_t* const table = copy_table( table_pointer( renderable ), renderable );
			if( !table )
				return false;

			table_pointer( renderable ) = table->ours( );
		}

		m_models[ m_count++ ] = { &renderable, shown };
		return true;
	}

	void FadedModels::give_back( sdk::C_BaseEntity& entity ) noexcept {
		sdk::IClientRenderable& renderable = entity.renderable( );
		if( const table_t* const table = table_of( &renderable ) )
			table_pointer( renderable ) = table->m_game;
	}

	FadedModels::table_t* FadedModels::table_of( sdk::IClientRenderable* renderable ) noexcept {
		void** const current = table_pointer( *renderable );
		for( table_t& table : m_tables ) {
			if( table.m_game && table.ours( ) == current )
				return &table;
		}

		return nullptr;
	}

	FadedModels::table_t* FadedModels::copy_table( void** game, sdk::IClientRenderable& renderable ) {
		const auto known = std::find_if( m_tables.begin( ), m_tables.end( ),
		                                 [ game ]( const table_t& table ) { return table.m_game == game; } );
		if( known != m_tables.end( ) )
			return &*known;

		const auto unused = std::find_if( m_tables.begin( ), m_tables.end( ),
		                                  []( const table_t& table ) { return !table.m_game; } );
		if( unused == m_tables.end( ) )
			return nullptr;

		// the two calls lead to ours in the copy alone: it is hooked as this object's for that long.
		std::copy_n( game - type_words, renderable_words, unused->m_words.begin( ) );
		table_pointer( renderable ) = unused->ours( );

		const Module& client = m_sources.m_client;
		const bool    hooked =
		    unused->m_DrawModel.install_in_object< &DrawModel >( &renderable.DrawModel, client ) &&
		    unused->m_GetClientModelRenderable.install_in_object< &GetClientModelRenderable >(
		        &renderable.GetClientModelRenderable, client );

		table_pointer( renderable ) = game;
		if( !hooked ) {
			unused->m_DrawModel.remove( );
			unused->m_GetClientModelRenderable.remove( );
			return nullptr;
		}

		unused->m_game = game;
		return &*unused;
	}

	const FadedModels::model_t* FadedModels::model_of( const sdk::IClientRenderable* renderable ) const noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_models[ index ].m_renderable == renderable )
				return &m_models[ index ];
		}

		return nullptr;
	}

	// -- drawing them --

	// a model in a batch never gets to its DrawModel.
	void* FadedModels::GetClientModelRenderable( sdk::IClientRenderable* renderable ) {
		const table_t* const table = table_of( renderable );
		if( !table || ( m_instance && m_instance->model_of( renderable ) ) )
			return nullptr;

		return table->m_GetClientModelRenderable.original( renderable );
	}

	int FadedModels::DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance ) {
		const table_t* const table = table_of( renderable );
		if( !table )
			return 0;

		return m_instance ? m_instance->draw( *table, renderable, flags, instance )
		                  : table->m_DrawModel.original( renderable, flags, instance );
	}

	int FadedModels::draw( const table_t& table, sdk::IClientRenderable* renderable, int flags, const void* instance ) {
		const model_t* const model = model_of( renderable );
		if( !model )
			return table.m_DrawModel.original( renderable, flags, instance );

		// a light's shadow map knows no alpha.
		if( flags & sdk::STUDIO_SHADOWDEPTHTEXTURE )
			return model->m_shown < shadow_shown ? 0 : table.m_DrawModel.original( renderable, flags, instance );

		// the game has set how solid its alpha makes it.
		sdk::IVRenderView* const view  = m_sources.m_render_view;
		const float              blend = view->GetBlend( );
		if( blend <= 0.0f )
			return 0;

		if( blend >= 1.0f || !( flags & sdk::STUDIO_RENDER ) || !m_sources.m_backdrop->ready( ) )
			return table.m_DrawModel.original( renderable, flags, instance );

		// without a call for each side of it the game's own way has to do.
		BackdropCall* const before = free_call( );
		BackdropCall* const after  = before ? free_call( ) : nullptr;
		if( !after ) {
			if( before )
				before->Released( );

			return table.m_DrawModel.original( renderable, flags, instance );
		}

		queue( *before, step_t::keep, 0.0f );
		view->SetBlend( 1.0f );
		const int drawn = table.m_DrawModel.original( renderable, flags, instance );
		view->SetBlend( blend );
		queue( *after, step_t::cover, 1.0f - blend );

		return drawn;
	}

	FadedModels::BackdropCall* FadedModels::free_call( ) noexcept {
		// they come back in the order they went.
		BackdropCall& call = m_calls[ m_next_call ];
		if( !call.take( ) )
			return nullptr;

		m_next_call = ( m_next_call + 1 ) % m_calls.size( );
		return &call;
	}

	void FadedModels::queue( BackdropCall& call, step_t step, float covered ) noexcept {
		call.arm( m_sources.m_backdrop, step, covered );

		// without a queue the game renders at once, so the call runs here, at the same point.
		const sdk::RenderContextRef context{ m_sources.m_materials };
		if( sdk::ICallQueue* const queue = context ? context->GetCallQueue( ) : nullptr ) {
			queue->QueueFunctor( &call );
			return;
		}

		call.Run( );
		call.Release( );
	}

	bool FadedModels::BackdropCall::take( ) noexcept {
		return !m_taken.exchange( true, std::memory_order_acq_rel );
	}

	void FadedModels::BackdropCall::arm( ModelBackdrop* backdrop, step_t step, float covered ) noexcept {
		m_backdrop = backdrop;
		m_step     = step;
		m_covered  = covered;
		rearm( );
	}

	void FadedModels::BackdropCall::Run( ) {
		switch( m_step ) {
		case step_t::keep:
			m_backdrop->keep( );
			break;
		case step_t::cover:
			m_backdrop->cover( m_covered );
			break;
		case step_t::drop:
			m_backdrop->release( );
			break;
		}
	}

	void FadedModels::BackdropCall::Released( ) noexcept {
		m_taken.store( false, std::memory_order_release );
	}

}
