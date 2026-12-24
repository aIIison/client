#include "asset_mounts.h"

#include "engine_signatures.h"
#include "interfaces/filesystem.h"
#include "materialsystem/material_system.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>

namespace p2sr {

	namespace {
		// AddVPKFile's add types: 0 puts the VPK first in the list.
		constexpr int vpk_add_to_head{ 0 };

		// ReloadMaterials( filter ) makes the material system single-threaded for the rest of the frame before
		// it reloads the materials whose name holds filter, as mat_reloadmaterial does. no material name holds
		// this, so it reloads none (docs/re/modpacks.md).
		constexpr const char* no_material{ "|p2sr|" };

		// a texture's name as the material system asks for it: "materials/<name>.vtf", with the suffix in lowercase.
		bool texture_file( const char* name ) noexcept {
			constexpr const char  suffix[]{ ".vtf" };
			constexpr std::size_t suffix_length{ sizeof( suffix ) - 1 };
			const std::size_t     length = name ? std::strlen( name ) : 0;

			return length >= suffix_length && std::memcmp( name + length - suffix_length, suffix, suffix_length ) == 0;
		}
	}

	bool AssetMounts::ReloadGate::contains( void* gate, const char* name ) {
		// did the file change?
		auto& self = *static_cast< ReloadGate* >( gate );
		if( !self.m_contains || !self.m_contains( self.m_context, name ) )
			return false;

		if( texture_file( name ) )
			self.m_textures = true;

		return true;
	}

	bool AssetMounts::supported( const game::engine_signatures_t& signatures ) noexcept {
		return signatures.file_system_add_vpk_file_slot && signatures.file_system_remove_vpk_file_slot &&
		       signatures.file_system_async_finish_all_slot;
	}

	bool AssetMounts::install( sdk::IFileSystem* file_system, sdk::IMaterialSystem* material_system, sdk::ICvar* cvar,
	                           const Module& engine, const game::engine_signatures_t& signatures ) {
		if( installed( ) )
			return true;

		if( !file_system || !material_system || !supported( signatures ) )
			return false;

		m_material_system = material_system;
		m_file_system     = file_system;

		// it works without either of these.
		m_models.install( cvar, signatures );
		m_sounds.install( engine, signatures );

		return true;
	}

	void AssetMounts::remove( ) {
		// no read may still be queued when a VPK goes.
		if( m_file_system && !m_mounted.empty( ) ) {
			finish_reads( );

			for( const std::string& base : m_mounted )
				m_file_system->RemoveVPKFile( base.c_str( ) );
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

		m_file_system->AddVPKFile( base, vpk_add_to_head );

		if( std::find( m_mounted.begin( ), m_mounted.end( ), base ) == m_mounted.end( ) )
			m_mounted.emplace_back( base );
	}

	void AssetMounts::unmount( const char* base ) {
		if( !m_file_system || !base )
			return;

		const auto mounted = std::find( m_mounted.begin( ), m_mounted.end( ), base );
		if( mounted == m_mounted.end( ) )
			return;

		m_file_system->RemoveVPKFile( base );
		m_mounted.erase( mounted );
	}

	void AssetMounts::finish_reads( ) {
		// the argument the file system passes itself: INT_MIN, every priority.
		if( m_file_system )
			m_file_system->AsyncFinishAll( INT_MIN );
	}

	void AssetMounts::settle( ) {
		if( m_material_system )
			m_material_system->ReloadMaterials( no_material );

		finish_reads( );
	}

	void AssetMounts::reload_files( contains_fn_t contains, void* context ) {
		if( !m_material_system || !contains )
			return;

		ReloadGate    gate{ contains, context };
		sdk::FileList list{ &ReloadGate::contains, &gate };
		m_material_system->ReloadFilesInList( &list );

		// the textures' handles changed, and nothing has drawn since.
		if( gate.reloads_textures( ) )
			mark_materials( );
	}

	void AssetMounts::reload_all( ) {
		if( !m_material_system )
			return;

		m_material_system->ReloadMaterials( nullptr );
		m_material_system->ReloadTextures( );
		mark_materials( );
	}

	void AssetMounts::mark_materials( ) {
		const sdk::MaterialHandle_t invalid = m_material_system->InvalidMaterial( );
		sdk::MaterialHandle_t       handle  = m_material_system->FirstMaterial( );

		while( handle != invalid ) {
			if( sdk::IMaterial* material = m_material_system->GetMaterial( handle ) )
				material->ReportVarChanged( nullptr );

			handle = m_material_system->NextMaterial( handle );
		}
	}

	bool AssetMounts::reload_models( ) {
		return m_file_system && m_models.reload( );
	}

	SoundReload::result_t AssetMounts::reload_sounds( contains_fn_t contains, void* context ) {
		return m_file_system ? m_sounds.reload( contains, context ) : SoundReload::result_t{ };
	}

}
