#include "projected_shadow_cache.h"

#include "address.h"
#include "frame_metrics.h"
#include "qpc.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	ProjectedShadowCache* ProjectedShadowCache::m_instance{ };

	namespace {
		// ComputeShadowDepthTextures: its call that picks a view's lights, and its search for a free depth slot, with
		// the offset of the slots' count in the shadow manager.
		constexpr Signature build_active_call{
		    sdk::client,
		    "8D 4D EC 51 8D 95 88 F6 FF FF 52 68 00 04 00 00 50 8B CE C7 45 EC 00 00 00 00 [1: E8 ? ? ? ?] 8B 15",
		    on_linux( "8D 85 ? ? ? ? 50 68 00 04 00 00 57 53 [1: E8 ? ? ? ?] 8B 95 ? ? ? ? 83 C4 20" ) };
		constexpr Signature depth_slot_search{
		    sdk::client, "23 75 D8 8B 81 [1: ? ? 00 00] 3B F0 7D 21 8B 91 ? ? 00 00 80 3C 32 00 75 10 8B 91 ? ? 00 00",
		    on_linux( "8B 83 [1: ? ? 00 00] 83 C4 10 B9 00 00 00 00 80 BE 94 00 00 00 00 0F 44 8D ? ? ? ? 39 C1 7D ? "
		              "8B 93 ? ? 00 00" ) };

		// Source's handle of no shadow.
		constexpr std::uint16_t invalid_shadow{ 0xffff };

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

		// VClient016 tells the client's updates apart on every machine; the server's GameFrame doesn't run for the
		// guest of a coop game.
		auto* base_client = interfaces.base_client( );
		if( !base_client )
			return false;

		// a client ragdoll takes over its source entity's model instance through ChangeInstance.
		auto* model_render = interfaces.model_render( );
		if( !model_render )
			return false;

		// the engine bridge hooks FrameStageNotify first, so the entry may lead to the core; ours goes on top of
		// whatever is there.
		const Address frame_stage = ( &base_client->FrameStageNotify ).function( );
		if( !modules.m_client.contains( frame_stage ) && !modules.m_core.contains( frame_stage ) )
			return false;

		const sdk::CClientShadowMgr* manager = &sdk::s_ClientShadowMgr;
		if( !manager )
			return false;

		// UpdateProjectedTexture's second direct call removes the handle from both dirty trees and must never be
		// skipped.
		const Address update_projected = ( &manager->UpdateProjectedTexture ).function( );
		const Address remove_dirty =
		    update_projected.add( sdk::CClientShadowMgr::remove_shadow_from_dirty_list_call ).call_target( );

		m_remove_dirty = remove_dirty.as< decltype( m_remove_dirty ) >( );
		if( !m_remove_dirty )
			return false;

		// does ComputeShadowDepthTextures' call go to the selection of lights we know?
		const marked_code_t build_active = build_active_call.find( ).mark( 1 );
		const auto          selection    = &sdk::CClientShadowMgr::BuildActiveShadowDepthList;
		if( !selection || build_active.lead( ) != selection.m_address )
			return false;

		if( !find_globals( ) )
			return false;

		m_metrics = metrics;
		m_states.reserve( 16 );
		m_instance = this;

		// all five hooks, or none.
		if( !m_ChangeInstance.install< &ChangeInstance >( &model_render->ChangeInstance, modules.m_engine ) ||
		    !m_DestroyShadow.install< &DestroyShadow >( &manager->DestroyShadow, modules.m_client ) ||
		    !m_UpdateProjectedTexture.install< &UpdateProjectedTexture >( &manager->UpdateProjectedTexture,
		                                                                  modules.m_client ) ||
		    !m_BuildActiveShadowDepthList.install_at_call< &BuildActiveShadowDepthList >( build_active ) ||
		    !m_FrameStageNotify.install_on_top< &FrameStageNotify >( &base_client->FrameStageNotify,
		                                                             modules.m_client ) ) {
			remove( );
			return false;
		}

		return true;
	}

	bool ProjectedShadowCache::find_globals( ) {
		// r_flashlightmodels decides which models a light reaches even when its shadow entry is unchanged, so its value
		// is part of what a cached light was built from.
		m_flashlight_models_parent = &sdk::r_flashlightmodels_parent;
		if( !m_flashlight_models_parent || !*m_flashlight_models_parent )
			return false;

		// the engine's shadow manager.
		m_shadow_manager = &sdk::shadowmgr;
		if( !m_shadow_manager || !*m_shadow_manager )
			return false;

		// optional: is the depth slots' count where we have it? if not, only the stable depth order is off.
		constexpr std::size_t slot_count_offset = offsetof( sdk::CClientShadowMgr, m_DepthTextureCache.m_Size );
		m_depth_capacity_known = depth_slot_search.find( ).mark( 1 ).value< std::uint32_t >( ) == slot_count_offset;

		return true;
	}

	void ProjectedShadowCache::remove( ) {
		// the hooks come out in the reverse order.
		m_FrameStageNotify.remove( );
		m_BuildActiveShadowDepthList.remove( );
		m_UpdateProjectedTexture.remove( );
		m_DestroyShadow.remove( );
		m_ChangeInstance.remove( );
		invalidate_all( );

		// forget the game's objects.
		m_metrics                  = nullptr;
		m_flashlight_models_parent = nullptr;
		m_remove_dirty             = nullptr;
		m_shadow_manager           = nullptr;

		m_enabled.store( false, std::memory_order_relaxed );
		m_hits.store( 0, std::memory_order_relaxed );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool ProjectedShadowCache::ChangeInstance( sdk::IVModelRender* render, std::uint16_t handle,
	                                           sdk::IClientRenderable* renderable ) {
		const bool changed = m_ChangeInstance.original( render, handle, renderable );

		// the engine has removed all its own shadows by now. the move also changes which client entity receives a
		// light, which is not part of ClientShadow_t, so no cached light may survive it.
		if( changed && m_instance )
			m_instance->invalidate_all( );

		return changed;
	}

	// the only way a client shadow is freed: the deferred destroy queue drains through this same vtable entry.
	void ProjectedShadowCache::DestroyShadow( sdk::CClientShadowMgr* manager, std::uint16_t handle ) {
		// forget the handle before the slot can be recycled. a recreated light starts with no leaf projection even if
		// its record bytes match.
		if( ProjectedShadowCache* cache = m_instance )
			cache->forget( handle );

		m_DestroyShadow.original( manager, handle );
	}

	void ProjectedShadowCache::FrameStageNotify( sdk::IBaseClientDLL* client, int stage ) {
		ProjectedShadowCache* cache = m_instance;

		// drop the previous generation before any OnDataChanged handler can replace a player with its goo-death
		// ragdoll.
		if( cache && stage == game::frame_stage_net_update_start )
			cache->invalidate( );

		m_FrameStageNotify.original( client, stage );

		// drop what was built while the packet was being applied: rendering starts from the final entities only.
		if( cache && stage == game::frame_stage_net_update_end )
			cache->invalidate( );
	}

	int ProjectedShadowCache::BuildActiveShadowDepthList( sdk::CClientShadowMgr* manager, const sdk::CViewSetup* view,
	                                                      int maximum, std::uint16_t* handles,
	                                                      int* high_priority_count ) {
		// a new view begins.
		ProjectedShadowCache* cache    = m_instance;
		const auto            listener = cache ? cache->m_view_listener.load( std::memory_order_acquire ) : nullptr;
		if( listener )
			listener( cache->m_view_context, view );

		// Portal 2's complete stock selection: every visibility, split-screen, priority and maximum-shadow rule. the
		// cache only reorders it.
		const int selected = m_BuildActiveShadowDepthList.original( manager, view, maximum, handles,
		                                                            high_priority_count );
		if( !cache || !cache->m_enabled.load( std::memory_order_relaxed ) )
			return selected;

		if( selected <= 0 || !handles || !high_priority_count )
			return selected;

		if( !cache->m_stable_depth_order.load( std::memory_order_relaxed ) || selected <= 1 )
			return selected;

		// does every light get a slot, and does none need the high-resolution range?
		if( *high_priority_count != 0 || !cache->m_depth_capacity_known ||
		    selected > manager->m_DepthTextureCache.m_Size )
			return selected;

		// then any order is as good. each light gets the first free depth slot in list order, and the stock list is
		// sorted by facing, which differs per view. in handle order each light has the same slot in every view of the
		// frame, so a later view can reuse the earlier depth map (ShadowDepthReuse).
		std::sort( handles, handles + selected );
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

	void ProjectedShadowCache::forget( std::uint16_t handle ) noexcept {
		const std::lock_guard lock{ m_state_mutex };
		const auto            state = find_state( handle );
		if( state != m_states.end( ) )
			m_states.erase( state );

		++m_epoch;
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

	bool ProjectedShadowCache::reusable( std::uint16_t handle, const sdk::ClientShadow_t& entry,
	                                     int models_value ) noexcept {
		const auto prior = find_state( handle );
		if( prior == m_states.end( ) )
			return false;

		// a leaf-projected light hands its leaves to the client leaf system, which re-adds the light to every
		// renderable whose bounds move into them. a target-entity light walks that entity's live children instead.
		const bool current = prior->m_persistent || prior->m_generation == m_generation;

		// built from the same values?
		return current && prior->m_flashlight_models_value == models_value &&
		       std::memcmp( &prior->m_entry, &entry, sizeof( prior->m_entry ) ) == 0;
	}

	void ProjectedShadowCache::UpdateProjectedTexture( sdk::CClientShadowMgr* manager, std::uint16_t handle,
	                                                   bool force ) {
		ProjectedShadowCache* cache = m_instance;
		if( !cache || handle == invalid_shadow || !manager->m_Shadows ) {
			m_UpdateProjectedTexture.original( manager, handle, force );
			return;
		}

		// a projection built in the engine's leafless flashlight mode carries no receivers, so neither reuse it nor
		// keep it.
		sdk::IShadowMgr* shadow_manager = cache->m_shadow_manager ? *cache->m_shadow_manager : nullptr;
		if( !shadow_manager || shadow_manager->LeaflessFlashlightMode( ) ) {
			m_UpdateProjectedTexture.original( manager, handle, force );
			return;
		}

		const int models_value = flashlight_models_value( cache->m_flashlight_models_parent );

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
			    cache->reusable( handle, manager->m_Shadows[ handle ], models_value ) ) {
				cache->m_remove_dirty( manager, handle );
				cache->m_hits.fetch_add( 1, std::memory_order_relaxed );

				if( collecting )
					cache->m_metrics->record_shadow_update( timer.elapsed_ms( ), true );

				return;
			}
		}

		// otherwise the engine rebuilds it.
		m_UpdateProjectedTexture.original( manager, handle, force );

		if( collecting )
			cache->m_metrics->record_shadow_update( timer.elapsed_ms( ), false );

		// that may have run engine callbacks: read the entry again, and don't keep a result whose lifetime one of them
		// ended.
		const std::lock_guard lock{ cache->m_state_mutex };

		if( !manager->m_Shadows )
			return;

		const sdk::ClientShadow_t& entry      = manager->m_Shadows[ handle ];
		const bool                 persistent = !entry.targets_entity( );
		if( cache->m_epoch != epoch || ( !persistent && cache->m_generation != generation ) )
			return;

		// keep what it was built from.
		cached_state_t& state           = cache->find_or_add_state( handle );
		state.m_entry                   = entry;
		state.m_flashlight_models_value = models_value;
		state.m_generation              = generation;
		state.m_persistent              = persistent;
	}

}
