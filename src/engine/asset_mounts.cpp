#include "asset_mounts.h"

#include "engine_signatures.h"
#include "interfaces/filesystem.h"
#include "interfaces/materials.h"
#include "vmt.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>

namespace p2sr {

	namespace {
		// AddVPKFile's add types: 0 puts the VPK first in the list.
		constexpr int vpk_add_to_head{ 0 };

		// ReloadMaterials( filter ) makes the material system single-threaded
		// for the rest of the frame before it reloads the materials whose name
		// holds filter, as mat_reloadmaterial does. no material name holds
		// this, so it reloads none (docs/re/modpacks.md).
		constexpr const char* no_material{ "|p2sr|" };

		// a texture's name as the material system asks for it:
		// "materials/<name>.vtf", the suffix spelled by its own format.
		bool texture_file( const char* name ) noexcept {
			constexpr const char  suffix[]{ ".vtf" };
			constexpr std::size_t suffix_length{ sizeof( suffix ) - 1 };
			const std::size_t     length = name ? std::strlen( name ) : 0;
			return length >= suffix_length && std::memcmp( name + length - suffix_length, suffix, suffix_length ) == 0;
		}
	}

	bool AssetMounts::ReloadGate::contains( void* gate, const char* name ) {
		auto& self = *static_cast< ReloadGate* >( gate );
		if( !self.m_contains || !self.m_contains( self.m_context, name ) )
			return false;
		if( !texture_file( name ) )
			return true;

		++( self.m_textures ? self.m_reloaded : self.m_skipped );
		return self.m_textures;
	}

	bool AssetMounts::supported( const game::engine_signatures_t& signatures ) noexcept {
		return signatures.file_system_add_vpk_file_slot && signatures.file_system_remove_vpk_file_slot && signatures.file_system_async_finish_all_slot &&
		       signatures.material_system_reload_files_slot;
	}

	bool AssetMounts::install( sdk::IFileSystem* file_system, sdk::IMaterialSystem* material_system, sdk::ICvar* cvar, const Module& engine,
	                           const game::engine_signatures_t& signatures ) {
		if( installed( ) )
			return true;
		if( !file_system || !material_system || !supported( signatures ) )
			return false;

		m_add_vpk_slot      = signatures.file_system_add_vpk_file_slot;
		m_remove_vpk_slot   = signatures.file_system_remove_vpk_file_slot;
		m_finish_reads_slot = signatures.file_system_async_finish_all_slot;
		m_reload_files_slot = signatures.material_system_reload_files_slot;
		// all five or none: textures reload in place only where every
		// material can be marked changed after them.
		if( signatures.material_system_first_material_slot && signatures.material_system_next_material_slot && signatures.material_system_invalid_material_slot &&
		    signatures.material_system_get_material_slot && signatures.material_report_var_changed_slot ) {
			m_first_material_slot     = signatures.material_system_first_material_slot;
			m_next_material_slot      = signatures.material_system_next_material_slot;
			m_invalid_material_slot   = signatures.material_system_invalid_material_slot;
			m_get_material_slot       = signatures.material_system_get_material_slot;
			m_report_var_changed_slot = signatures.material_report_var_changed_slot;
		}
		m_material_system = material_system;
		m_file_system       = file_system;
		m_models.install( cvar, signatures );
		m_sounds.install( engine, signatures );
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
		m_file_system             = nullptr;
		m_material_system         = nullptr;
		m_report_var_changed_slot = 0;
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

	std::size_t AssetMounts::reload_files( contains_fn_t contains, void* context ) {
		if( !m_material_system || !contains )
			return 0;

		ReloadGate    gate{ contains, context, textures_reload( ) };
		sdk::FileList list{ &ReloadGate::contains, &gate };
		call_virtual< void, void* >( m_material_system, m_reload_files_slot, &list );
		// after the textures, before anything draws again.
		if( gate.reloaded( ) > 0 )
			mark_materials( );
		return gate.skipped( );
	}

	void AssetMounts::reload_all( ) {
		if( !m_material_system )
			return;

		m_material_system->ReloadMaterials( nullptr );
		if( !textures_reload( ) )
			return;

		m_material_system->ReloadTextures( );
		mark_materials( );
	}

	void AssetMounts::mark_materials( ) {
		if( !m_material_system || !textures_reload( ) )
			return;

		// MaterialHandle_t is an unsigned short.
		using handle_t         = std::uint16_t;
		const handle_t invalid = call_virtual< handle_t >( m_material_system, m_invalid_material_slot );
		for( handle_t handle = call_virtual< handle_t >( m_material_system, m_first_material_slot ); handle != invalid;
		     handle          = call_virtual< handle_t, handle_t >( m_material_system, m_next_material_slot, handle ) ) {
			void* material = call_virtual< void*, handle_t >( m_material_system, m_get_material_slot, handle );
			// ReportVarChanged doesn't read which var: it only counts a change.
			if( material )
				call_virtual< void, void* >( material, m_report_var_changed_slot, nullptr );
		}
	}

	bool AssetMounts::reload_models( ) {
		return m_file_system && m_models.reload( );
	}

	SoundReload::result_t AssetMounts::reload_sounds( contains_fn_t contains, void* context ) {
		return m_file_system ? m_sounds.reload( contains, context ) : SoundReload::result_t{ };
	}

}
