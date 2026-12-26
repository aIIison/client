// the modpacks' order, their mounts compared, and which kind of file a path is.
#include "modpack_files.h"

#include "text.h"

#include <algorithm>
#include <unordered_map>

namespace p2sr::modpacks {
	namespace {
		// which mount the game reads a path from, and that file's state.
		struct winner_t {
			const mount_t*      m_mount;
			const file_state_t* m_file;
		};

		std::unordered_map< std::string, winner_t > winners( const std::vector< mount_t >& mounts ) {
			std::unordered_map< std::string, winner_t > found;
			for( const mount_t& mount : mounts ) {
				for( const file_state_t& file : mount.m_files )
					found.emplace( file.m_path, winner_t{ &mount, &file } );
			}

			return found;
		}

		bool same_winner( const winner_t& left, const winner_t& right ) noexcept {
			return left.m_mount->m_pack == right.m_mount->m_pack && left.m_file->m_size == right.m_file->m_size &&
			       left.m_file->m_stamp == right.m_file->m_stamp;
		}
	}

	// -- two lists of mounts --

	bool same_mount( const mount_t& left, const mount_t& right ) noexcept {
		return left.m_base == right.m_base && left.m_stamp == right.m_stamp;
	}

	std::size_t kept_tail( const std::vector< mount_t >& before, const std::vector< mount_t >& after ) noexcept {
		const std::size_t most = std::min( before.size( ), after.size( ) );
		std::size_t       kept{ };
		while( kept < most && same_mount( before[ before.size( ) - 1 - kept ], after[ after.size( ) - 1 - kept ] ) )
			++kept;

		return kept;
	}

	bool removal_only( const std::vector< mount_t >& before, const std::vector< mount_t >& after ) noexcept {
		std::size_t matched{ };
		for( const mount_t& mount : before ) {
			if( matched < after.size( ) && same_mount( mount, after[ matched ] ) )
				++matched;
		}

		return matched == after.size( );
	}

	std::vector< std::size_t > leaving( const std::vector< mount_t >& before, const std::vector< mount_t >& after ) {
		std::vector< std::size_t > out;
		if( removal_only( before, after ) ) {
			std::size_t matched{ };
			for( std::size_t index = 0; index < before.size( ); ++index ) {
				if( matched < after.size( ) && same_mount( before[ index ], after[ matched ] ) )
					++matched;
				else
					out.push_back( index );
			}

			return out;
		}

		const std::size_t kept = kept_tail( before, after );
		for( std::size_t index = 0; index + kept < before.size( ); ++index )
			out.push_back( index );

		return out;
	}

	std::vector< mount_t > removal_now( const std::vector< mount_t >& before, const std::vector< mount_t >& after ) {
		if( !removal_only( before, after ) )
			return before;

		const std::vector< std::size_t > out = leaving( before, after );
		std::vector< mount_t >           now;

		for( std::size_t index = 0; index < before.size( ); ++index ) {
			const bool stays = std::find( out.begin( ), out.end( ), index ) == out.end( );
			if( stays || before[ index ].m_streams )
				now.push_back( before[ index ] );
		}

		return now;
	}

	std::vector< mount_t > run_mounts( const std::vector< mount_t >& mounts ) {
		std::vector< mount_t > kept;
		for( const mount_t& mount : mounts ) {
			if( !mount.m_run_refused )
				kept.push_back( mount );
		}

		return kept;
	}

	std::vector< std::string > changed_paths( const std::vector< mount_t >& before,
	                                          const std::vector< mount_t >& after ) {
		const auto old_winners = winners( before );
		const auto new_winners = winners( after );

		// those that are gone or changed, then the new ones.
		std::vector< std::string > changed;
		for( const auto& [ path, winner ] : old_winners ) {
			const auto now = new_winners.find( path );
			if( now == new_winners.end( ) || !same_winner( winner, now->second ) )
				changed.push_back( path );
		}

		for( const auto& [ path, winner ] : new_winners ) {
			if( old_winners.find( path ) == old_winners.end( ) )
				changed.push_back( path );
		}

		std::sort( changed.begin( ), changed.end( ) );
		return changed;
	}

	// -- the kinds of files --

	namespace {
		bool in_folder( const std::string& path, const char* folder ) noexcept {
			return path.compare( 0, std::char_traits< char >::length( folder ), folder ) == 0;
		}
	}

	reload_t reload_kind( const std::string& path ) noexcept {
		if( in_folder( path, "materials/" ) && ( ends_with( path, ".vmt" ) || ends_with( path, ".vtf" ) ) )
			return reload_t::material;

		if( sound_file( path ) )
			return reload_t::sound;

		return model_file( path ) ? reload_t::model : reload_t::later;
	}

	changes_t sort_changes( const std::vector< std::string >& paths ) {
		changes_t changes;
		for( const std::string& path : paths ) {
			switch( reload_kind( path ) ) {
			case reload_t::material:
				changes.m_materials.push_back( path );
				break;

			case reload_t::model:
				++changes.m_models;
				break;

			case reload_t::sound:
				changes.m_sounds.push_back( path );
				break;

			case reload_t::later:
				++changes.m_later;
				break;
			}
		}

		std::sort( changes.m_materials.begin( ), changes.m_materials.end( ) );
		std::sort( changes.m_sounds.begin( ), changes.m_sounds.end( ) );

		return changes;
	}

	// -- when a change applies --

	wait_t apply_wait( const std::vector< mount_t >& mounted, const std::vector< mount_t >& plan,
	                   const changes_t& changes, bool loading, bool map_loaded, bool models_reload ) {
		if( loading )
			return wait_t::loading;

		if( !map_loaded )
			return wait_t::none;

		// mounts go to the head of the list, so everything in front of the ones that stay comes out, even to
		// go back in; for removal_only just the ones taken out.
		for( const std::size_t index : leaving( mounted, plan ) ) {
			if( mounted[ index ].m_streams )
				return wait_t::streaming;
		}

		if( changes.m_models > 0 )
			return models_reload ? wait_t::level_end : wait_t::models;

		return wait_t::none;
	}

	// -- paths and names --

	bool model_file( const std::string& path ) noexcept {
		if( !in_folder( path, "models/" ) )
			return false;

		for( const char* extension : { ".mdl", ".vvd", ".vtx", ".ani", ".phy" } ) {
			if( ends_with( path, extension ) )
				return true;
		}

		return false;
	}

	bool physics_file( const std::string& path ) noexcept {
		return ends_with( path, ".phy" );
	}

	bool sound_file( const std::string& path ) noexcept {
		return in_folder( path, "sound/" ) && ( ends_with( path, ".wav" ) || ends_with( path, ".mp3" ) );
	}

	bool packed_loose( const std::string& path ) noexcept {
		return in_folder( path, "materials/" ) || model_file( path );
	}

	std::string normalize_path( const char* path ) {
		std::string out;
		if( !path )
			return out;

		for( const char* at = path; *at; ++at ) {
			const char letter = *at == '\\' ? '/' : lowercase( *at );

			// one slash between parts, none in front.
			if( letter == '/' && ( out.empty( ) || out.back( ) == '/' ) )
				continue;

			out.push_back( letter );
		}

		while( out.compare( 0, 2, "./" ) == 0 )
			out.erase( 0, 2 );

		return out;
	}

	bool valid_pack_name( const std::string& name ) noexcept {
		if( name.empty( ) || name.size( ) > 48 || name.front( ) == '.' )
			return false;

		for( const char letter : name ) {
			const bool plain = ( letter >= 'a' && letter <= 'z' ) || ( letter >= 'A' && letter <= 'Z' );
			const bool digit = letter >= '0' && letter <= '9';
			const bool mark  = letter == ' ' || letter == '_' || letter == '-' || letter == '.';
			if( !plain && !digit && !mark )
				return false;
		}

		return true;
	}

	// -- the saved order --

	namespace {
		bool listed( const std::vector< pack_order_t >& order, const std::string& name ) {
			return std::any_of( order.begin( ), order.end( ),
			                    [ &name ]( const pack_order_t& pack ) { return pack.m_name == name; } );
		}

		// "name:1"; false for anything else.
		bool parse_entry( const std::string& entry, pack_order_t& pack ) {
			const std::size_t colon = entry.rfind( ':' );
			if( colon == std::string::npos || colon + 2 != entry.size( ) )
				return false;

			const char on = entry.back( );
			if( on != '0' && on != '1' )
				return false;

			pack.m_name    = entry.substr( 0, colon );
			pack.m_enabled = on == '1';

			return valid_pack_name( pack.m_name );
		}
	}

	std::vector< pack_order_t > parse_order( const char* text ) {
		std::vector< pack_order_t > order;
		if( !text )
			return order;

		std::string entry;
		for( const char* at = text;; ++at ) {
			if( *at != ',' && *at != '\0' ) {
				entry.push_back( *at );
				continue;
			}

			// one entry's end.
			pack_order_t pack;
			if( parse_entry( entry, pack ) && !listed( order, pack.m_name ) )
				order.push_back( std::move( pack ) );

			entry.clear( );
			if( *at == '\0' )
				break;
		}

		return order;
	}

	std::string format_order( const std::vector< pack_order_t >& order ) {
		std::string text;
		for( const pack_order_t& pack : order ) {
			if( !text.empty( ) )
				text += ',';

			text += pack.m_name + ( pack.m_enabled ? ":1" : ":0" );
		}

		return text;
	}

	std::vector< pack_order_t > merge_order( const std::vector< pack_order_t >& saved,
	                                         const std::vector< std::string >&  found ) {
		std::vector< pack_order_t > merged;
		for( const pack_order_t& pack : saved ) {
			if( std::find( found.begin( ), found.end( ), pack.m_name ) != found.end( ) )
				merged.push_back( pack );
		}

		for( const std::string& name : found ) {
			if( !listed( merged, name ) )
				merged.push_back( { name, false } );
		}

		return merged;
	}
}
