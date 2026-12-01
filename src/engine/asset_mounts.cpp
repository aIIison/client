#include "asset_mounts.h"

#include "engine_signatures.h"
#include "interfaces/filesystem.h"
#include "interfaces/materials.h"
#include "vmt.h"

#include <algorithm>
#include <climits>

namespace p2sr {

	namespace {
		// AddVPKFile's add types: 0 puts the VPK first in the list.
		constexpr int vpk_add_to_head{ 0 };

		// ReloadMaterials( filter ) makes the material system single-threaded
		// for the rest of the frame before it reloads the materials whose name
		// holds filter, as mat_reloadmaterial does. no material name holds
		// this, so it reloads none (docs/re/modpacks.md).
		constexpr const char* no_material{ "|p2sr|" };
	}

	bool AssetMounts::supported( const game::engine_signatures_t& signatures ) noexcept {
		return signatures.file_system_add_vpk_file_slot && signatures.file_system_remove_vpk_file_slot && signatures.file_system_async_finish_all_slot &&
		       signatures.material_system_reload_files_slot;
	}

	bool AssetMounts::install( sdk::IFileSystem* file_system, sdk::IMaterialSystem* material_system, sdk::ICvar* cvar, const Module& engine, const Module& tier0,
	                           const game::engine_signatures_t& signatures ) {
		if( installed( ) )
			return true;
		if( !file_system || !material_system || !supported( signatures ) )
			return false;

		m_add_vpk_slot      = signatures.file_system_add_vpk_file_slot;
		m_remove_vpk_slot   = signatures.file_system_remove_vpk_file_slot;
		m_finish_reads_slot = signatures.file_system_async_finish_all_slot;
		m_reload_files_slot = signatures.material_system_reload_files_slot;
		m_material_system   = material_system;
		m_file_system       = file_system;
		m_models.install( cvar, signatures );
		m_sounds.install( engine, tier0, signatures );
		return true;
	}

	void AssetMounts::remove( ) {
		if( m_file_system && !m_mounted.empty( ) ) {
			finish_reads( );
			for( const std::string& base : m_mounted )
				call_virtual< void, const char* >( m_file_system, m_remove_vpk_slot, base.c_str( ) );
		}
		m_mounted.clear( );
		m_models.remove( );
		m_sounds.remove( );
		m_file_system     = nullptr;
		m_material_system = nullptr;
	}

	void AssetMounts::mount( const char* base ) {
		if( !m_file_system || !base || !base[ 0 ] )
			return;

		call_virtual< void, const char*, int >( m_file_system, m_add_vpk_slot, base, vpk_add_to_head );
		if( std::find( m_mounted.begin( ), m_mounted.end( ), base ) == m_mounted.end( ) )
			m_mounted.emplace_back( base );
	}

	void AssetMounts::unmount( const char* base ) {
		if( !m_file_system || !base )
			return;

		const auto mounted = std::find( m_mounted.begin( ), m_mounted.end( ), base );
		if( mounted == m_mounted.end( ) )
			return;

		call_virtual< void, const char* >( m_file_system, m_remove_vpk_slot, base );
		m_mounted.erase( mounted );
	}

	void AssetMounts::finish_reads( ) {
		// the argument the file system passes itself: INT_MIN, every priority.
		if( m_file_system )
			call_virtual< void, int >( m_file_system, m_finish_reads_slot, INT_MIN );
	}

	void AssetMounts::settle( ) {
		if( m_material_system )
			m_material_system->ReloadMaterials( no_material );
		finish_reads( );
	}

	void AssetMounts::reload_files( contains_fn_t contains, void* context ) {
		if( !m_material_system || !contains )
			return;

		sdk::FileList list{ contains, context };
		call_virtual< void, void* >( m_material_system, m_reload_files_slot, &list );
	}

	void AssetMounts::reload_all( ) {
		if( !m_material_system )
			return;

		m_material_system->ReloadMaterials( nullptr );
		m_material_system->ReloadTextures( );
	}

	bool AssetMounts::reload_models( ) {
		return m_file_system && m_models.reload( );
	}

	SoundReload::result_t AssetMounts::reload_sounds( contains_fn_t contains, void* context ) {
		return m_file_system ? m_sounds.reload( contains, context ) : SoundReload::result_t{ };
	}

}
