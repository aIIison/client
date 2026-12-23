#include "projected_shadow_cache.h"

#include "address.h"
#include "frame_metrics.h"
#include "qpc.h"
#include "vmt.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace p2sr {

	ProjectedShadowCache* ProjectedShadowCache::m_instance{ };

	namespace {
		// the r_flashlightmodels value UpdateProjectedTexture reads.
		int flashlight_models_value( ConVar* const* parent ) noexcept {
			return parent && *parent ? ( *parent )->m_nValue : 0;
		}
	}

	ProjectedShadowCache::~ProjectedShadowCache( ) {
		remove( );
	}

	bool ProjectedShadowCache::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces,
	                                    FrameMetrics* metrics ) {
		if( m_instance || !modules.m_client || !modules.m_engine )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !game->shadow_manager )
			return false;

		// VClient016 tells the client's updates apart on every machine; the server's GameFrame doesn't run for the
		// guest of a coop game.
		auto* base_client = interfaces.base_client( );
		if( !base_client )
			return false;

		// a client ragdoll takes over its source entity's model instance through ChangeInstance.
		auto* model_render = interfaces.model_render( );
		if( !model_render )
			return false;

		// both have to be the game's own code. the engine bridge hooks FrameStageNotify first, so that slot may hold
		// its hook in the core; the cache chains on top of whatever is there.
		const Address frame_stage = base_client->FrameStageNotifyAddress( );
		if( !modules.m_client.contains( frame_stage ) && !modules.m_core.contains( frame_stage ) )
			return false;

		if( !modules.m_engine.contains( model_render->ChangeInstanceAddress( ) ) )
			return false;

		// this xref loads Portal 2's private CClientShadowMgr singleton.
		const Address manager_xref = modules.m_client.find( game->shadow_manager );
		auto*         manager      = manager_xref.operand< void* >( game->xref_shadow_manager_object );
		if( !manager )
			return false;

		void** update_projected_slot = vmt_slot( manager, static_cast< std::size_t >( game->vmt_update_projected ) );
		void** destroy_shadow_slot   = vmt_slot( manager, static_cast< std::size_t >( game->vmt_destroy_shadow ) );
		if( !update_projected_slot || !destroy_shadow_slot || !modules.m_client.contains( *destroy_shadow_slot ) )
			return false;

		// CClientShadowMgr::UpdateProjectedTexture's second direct call removes the handle from both dirty trees and
		// must never be skipped.
		const Address update_projected{ *update_projected_slot };
		const Address remove_dirty = update_projected.add( game->shadow_remove_dirty_call ).call_target( );

		m_remove_dirty = remove_dirty.as< remove_dirty_fn_t >( );
		if( !m_remove_dirty )
			return false;

		// the one call from ComputeShadowDepthTextures to the engine's selection of lights.
		const Address active_call_xref = modules.m_client.find( game->active_shadow_depth_call );
		const Address active_call      = active_call_xref.add( game->xref_active_shadow_depth_call );
		const Address build_active     = modules.m_client.find( game->active_shadow_depth_list );
		if( !build_active || active_call.call_target( ) != build_active )
			return false;

		if( !read_globals( modules.m_client, *game ) )
			return false;

		// that call as the signature matched it.
		const auto*                       bytes = active_call.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > active_call_bytes( bytes, bytes + 5 );

		m_original_build_active_depth = build_active.as< build_active_depth_fn_t >( );
		m_metrics                     = metrics;
		m_states.reserve( 16 );
		m_instance = this;

		// all five hooks, or none.
		if( !m_change_instance.install( model_render->ChangeInstanceSlot( ),
		                                reinterpret_cast< void* >( &ChangeInstance ) ) ||
		    !m_destroy_shadow.install( destroy_shadow_slot, reinterpret_cast< void* >( &DestroyShadow ) ) ||
		    !m_update_projected.install( update_projected_slot, reinterpret_cast< void* >( &UpdateProjected ) ) ||
		    !m_build_active_depth.install( active_call.as< void* >( ), active_call_bytes,
		                                   reinterpret_cast< void* >( &BuildActiveDepthList ) ) ||
		    !m_frame_stage.install( base_client->FrameStageNotifySlot( ),
		                            reinterpret_cast< void* >( &FrameStageNotify ) ) ) {
			remove( );
			return false;
		}

		return true;
	}

	bool ProjectedShadowCache::read_globals( const Module& client, const game::fixes_signatures_t& game ) {
		// r_flashlightmodels decides which models a light reaches even when its shadow entry is unchanged, so its value
		// is part of what a cached light was built from.
		const Address models_xref       = client.find( game.flashlight_models );
		m_flashlight_models_cvar_parent = models_xref.operand< ConVar* const* >( game.xref_flashlight_models_global );
		if( !m_flashlight_models_cvar_parent || !*m_flashlight_models_cvar_parent )
			return false;

		// the engine's shadow manager.
		const Address shadow_manager_xref = client.find( game.active_shadow_manager );

		m_shadow_manager_parent =
		    shadow_manager_xref.operand< sdk::IShadowMgr** >( game.xref_active_shadow_manager_global );
		if( !m_shadow_manager_parent || !*m_shadow_manager_parent )
			return false;

		// optional: where ComputeShadowDepthTextures reads its number of depth slots. a mismatch only disables the
		// stable depth order.
		constexpr auto capacity_offset =
		    static_cast< std::int32_t >( offsetof( sdk::CClientShadowMgr, m_DepthTextureCache.m_Size ) );

		const Address capacity = client.find( game.depth_slot_capacity );
		m_depth_capacity_known = capacity &&
		                         capacity.operand< std::int32_t >( game.xref_depth_slot_capacity ) == capacity_offset;

		return true;
	}

	void ProjectedShadowCache::remove( ) {
		// the hooks come out in the reverse order.
		m_frame_stage.remove( );
		m_build_active_depth.remove( );
		m_update_projected.remove( );
		m_destroy_shadow.remove( );
		m_change_instance.remove( );
		invalidate_all( );

		// forget the game's objects.
		m_metrics                       = nullptr;
		m_flashlight_models_cvar_parent = nullptr;
		m_remove_dirty                  = nullptr;
		m_original_build_active_depth   = nullptr;
		m_shadow_manager_parent         = nullptr;

		m_enabled.store( false, std::memory_order_relaxed );
		m_hits.store( 0, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool P2SR_THISCALL_HOOK ProjectedShadowCache::ChangeInstance( void* self P2SR_EDX, unsigned short handle,
	                                                              void* renderable ) {
		ProjectedShadowCache* cache = m_instance;
		if( !cache )
			return false;

		auto original = cache->m_change_instance.previous< change_instance_fn_t >( );
		if( !original )
			return false;

		const bool changed = original( self, handle, renderable );
		if( !changed )
			return false;

		// the engine has removed all its own shadows by now. the move also changes which client entity receives a
		// light, which is not part of ClientShadow_t, so no cached light may survive it.
		cache->invalidate_all( );
		return true;
	}

	// the only way a client shadow is freed: the deferred destroy queue drains through this same vtable entry.
	void P2SR_THISCALL_HOOK ProjectedShadowCache::DestroyShadow( void* self P2SR_EDX, unsigned int handle ) {
		ProjectedShadowCache* cache = m_instance;
		if( !cache )
			return;

		auto original = cache->m_destroy_shadow.previous< destroy_shadow_fn_t >( );

		// forget the handle before the slot can be recycled. a recreated light starts with no leaf projection even if
		// its record bytes match.
		{
			const std::lock_guard lock{ cache->m_state_mutex };
			const auto            index = static_cast< std::uint16_t >( handle & 0xffffu );

			const auto state = cache->find_state( index );
			if( state != cache->m_states.end( ) )
				cache->m_states.erase( state );

			++cache->m_epoch;
		}

		if( original )
			original( self, handle );
	}

	void P2SR_THISCALL_HOOK ProjectedShadowCache::FrameStageNotify( void* self P2SR_EDX, int stage ) {
		ProjectedShadowCache* cache = m_instance;
		if( !cache )
			return;

		auto original = cache->m_frame_stage.previous< frame_stage_fn_t >( );
		if( !original )
			return;

		// drop the previous generation before any OnDataChanged handler can replace a player with its goo-death
		// ragdoll.
		if( stage == game::frame_stage_net_update_start )
			cache->invalidate( );

		original( self, stage );

		// drop what was built while the packet was being applied: rendering starts from the final entities only.
		if( stage == game::frame_stage_net_update_end )
			cache->invalidate( );
	}

	int P2SR_THISCALL_HOOK ProjectedShadowCache::BuildActiveDepthList(
	    sdk::CClientShadowMgr* self P2SR_EDX, const sdk::CViewSetup* view, int maximum, std::uint16_t* output,
	    int* high_priority_count ) {
		ProjectedShadowCache* cache = m_instance;
		if( !cache || !cache->m_original_build_active_depth )
			return 0;

		// a new view begins.
		if( const auto listener = cache->m_view_listener.load( std::memory_order_acquire ) )
			listener( cache->m_view_context, view );

		// Portal 2's complete stock selection: every visibility, split-screen, priority and maximum-shadow rule. the
		// cache only reorders it.
		const int selected = cache->m_original_build_active_depth( self, view, maximum, output, high_priority_count );
		if( !cache->m_enabled.load( std::memory_order_relaxed ) )
			return selected;

		if( selected <= 0 || !output || !high_priority_count )
			return selected;

		if( !cache->m_stable_depth_order.load( std::memory_order_relaxed ) || selected <= 1 )
			return selected;

		// does every light get a slot, and does none need the high-resolution range?
		if( *high_priority_count != 0 || !cache->m_depth_capacity_known || selected > self->m_DepthTextureCache.m_Size )
			return selected;

		// then any order is as good. each light gets the first free depth slot in list order, and the stock list is
		// sorted by facing, which differs per view. in handle order each light has the same slot in every view of the
		// frame, so a later view can reuse the earlier depth map (ShadowDepthReuse).
		std::sort( output, output + selected );
		return selected;
	}

	ProjectedShadowCache::state_iterator_t ProjectedShadowCache::find_state( std::uint16_t handle ) noexcept {
		return std::find_if( m_states.begin( ), m_states.end( ),
		                     [ handle ]( const cached_state_t& state ) { return state.m_handle == handle; } );
	}

	ProjectedShadowCache::cached_state_t& ProjectedShadowCache::find_or_add_state( std::uint16_t handle ) {
		const auto known = find_state( handle );
		if( known != m_states.end( ) )
			return *known;

		m_states.push_back( { } );
		m_states.back( ).m_handle = handle;

		return m_states.back( );
	}

	void ProjectedShadowCache::invalidate( ) noexcept {
		// a rebuild that finishes meanwhile sees the new generation too, and isn't kept. leaf-projected lights'
		// rebuilds stay valid until the epoch changes.
		const std::lock_guard lock{ m_state_mutex };
		++m_generation;
	}

	void ProjectedShadowCache::invalidate_all( ) noexcept {
		const std::lock_guard lock{ m_state_mutex };
		m_states.clear( );
		++m_generation;
		++m_epoch;
	}

	void ProjectedShadowCache::set_enabled( bool enabled ) noexcept {
		// what was cached before the switch must not be used after it.
		if( m_enabled.exchange( enabled, std::memory_order_relaxed ) != enabled )
			invalidate_all( );
	}

	bool ProjectedShadowCache::reusable( std::uint16_t index, const sdk::ClientShadow_t& entry,
	                                     int models_value ) noexcept {
		const auto prior = find_state( index );
		if( prior == m_states.end( ) )
			return false;

		// a leaf-projected light hands its leaves to the client leaf system, which re-adds the light to every
		// renderable whose bounds move into them. a target-entity light walks that entity's live children instead.
		const bool current = prior->m_persistent || prior->m_generation == m_generation;

		// built from the same values?
		return current && prior->m_flashlight_models_value == models_value &&
		       std::memcmp( &prior->m_entry, &entry, sizeof( prior->m_entry ) ) == 0;
	}

	void P2SR_THISCALL_HOOK ProjectedShadowCache::UpdateProjected( sdk::CClientShadowMgr* self P2SR_EDX,
	                                                               unsigned int handle, bool force ) {
		ProjectedShadowCache* cache = m_instance;
		if( !cache )
			return;

		auto original = cache->m_update_projected.previous< update_projected_fn_t >( );
		if( !original )
			return;

		// 0xffff is Source's invalid projected-texture handle.
		const auto index = static_cast< std::uint16_t >( handle & 0xffffu );
		if( index == 0xffffu || !self->m_Shadows ) {
			original( self, handle, force );
			return;
		}

		// a projection built in the engine's leafless flashlight mode carries no receivers, so neither reuse it nor
		// keep it.
		sdk::IShadowMgr* shadow_manager = cache->m_shadow_manager_parent ? *cache->m_shadow_manager_parent : nullptr;
		if( !shadow_manager || shadow_manager->LeaflessFlashlightMode( ) ) {
			original( self, handle, force );
			return;
		}

		const int models_value = flashlight_models_value( cache->m_flashlight_models_cvar_parent );

		// time the update while a trace runs.
		const bool      collecting = cache->m_metrics && cache->m_metrics->collecting( );
		const Stopwatch timer{ collecting };

		std::uint64_t generation{ };
		std::uint64_t epoch{ };

		{
			// comparing and skipping the rebuild are one step: an entity callback must not clear the cache in between.
			const std::lock_guard lock{ cache->m_state_mutex };
			generation = cache->m_generation;
			epoch      = cache->m_epoch;

			// unchanged: only take it off the dirty lists.
			if( cache->m_enabled.load( std::memory_order_relaxed ) &&
			    cache->reusable( index, self->m_Shadows[ index ], models_value ) ) {
				cache->m_remove_dirty( self, handle );
				cache->m_hits.fetch_add( 1, std::memory_order_relaxed );

				if( collecting )
					cache->m_metrics->record_shadow_update( timer.elapsed_ms( ), true );

				return;
			}
		}

		// otherwise the engine rebuilds it.
		original( self, handle, force );

		if( collecting )
			cache->m_metrics->record_shadow_update( timer.elapsed_ms( ), false );

		// that may have run engine callbacks: read the entry again, and don't keep a result whose lifetime one of them
		// ended.
		const std::lock_guard lock{ cache->m_state_mutex };

		if( !self->m_Shadows )
			return;

		const sdk::ClientShadow_t& entry      = self->m_Shadows[ index ];
		const bool                 persistent = !entry.targets_entity( );
		if( cache->m_epoch != epoch || ( !persistent && cache->m_generation != generation ) )
			return;

		// keep what it was built from.
		cached_state_t& state           = cache->find_or_add_state( index );
		state.m_entry                   = entry;
		state.m_flashlight_models_value = models_value;
		state.m_generation              = generation;
		state.m_persistent              = persistent;
	}

}
