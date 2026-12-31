#include "sar_files.h"

#include "cfg_text.h"
#include "files.h"
#include "folders.h"
#include "text.h"

#include <algorithm>
#include <filesystem>

namespace p2sr::sar_import {
	namespace {
		namespace fs = std::filesystem;

		struct read_context_t {
			const std::string*               m_folder;
			const std::vector< cfg_file_t >* m_files;
		};

		bool read_cfg( void* context, const std::string& name, std::string& text ) {
			const read_context_t& read = *static_cast< const read_context_t* >( context );
			for( const cfg_file_t& file : *read.m_files ) {
				if( file.m_picked && equal_without_case( name, file.m_name.c_str( ) ) )
					return read_file( file.m_path, text );
			}

			return read_file( ( fs::u8path( *read.m_folder ) / fs::u8path( name ) ).u8string( ), text );
		}

		// whether a file's text uses SAR: a SAR command, an svar or cond.
		bool uses_sar( const std::string& text ) {
			for( const cfg_command_t& command : split_cfg( text ) ) {
				const std::string& word = command.m_words[ 0 ];
				if( starts_without_case( word.c_str( ), "sar_" ) || starts_without_case( word.c_str( ), "svar_" ) )
					return true;

				if( equal_without_case( word, "cond" ) || equal_without_case( word, "conds" ) )
					return true;
			}

			return false;
		}

		bool listed( const std::vector< cfg_file_t >& files, const std::string& name ) {
			for( const cfg_file_t& file : files ) {
				if( equal_without_case( file.m_name, name.c_str( ) ) )
					return true;
			}

			return false;
		}
	}

	bool game_file( const std::string& name ) noexcept {
		constexpr const char* names[]{ "config.cfg", "config_default.cfg", "joystick.cfg",
		                               "listenserver.cfg", "server.cfg", "game.cfg",
		                               "skill.cfg", "skill_manifest.cfg", "valve.rc" };

		for( const char* game : names ) {
			if( equal_without_case( name, game ) )
				return true;
		}

		return false;
	}

	namespace {
		// the files a listed file runs, in the order it runs them, after it:
		// srconfigs' own files stay under srconfigs.cfg.
		void add_chain( const std::string& cfg_folder, std::vector< cfg_file_t >& files, std::size_t parent ) {
			// see what it execs, with the same reader the import uses.
			script_t       reached;
			read_context_t context{ &cfg_folder, &files };
			Interpreter    reader{ reached, { read_cfg, nullptr, &context } };
			reader.exec( files[ parent ].m_name );

			const std::string name   = files[ parent ].m_name;
			const fs::path    folder = fs::u8path( cfg_folder );
			std::size_t       at     = parent + 1;

			// list those, after it and after one another.
			for( const file_read_t& file : reached.m_files ) {
				if( !file.m_found || listed( files, file.m_name ) )
					continue;

				// of srconfigs' own files, only the one that runs the others.
				if( file.m_srconfigs && !equal_without_case( file.m_name, "srconfigs/srconfigs.cfg" ) )
					continue;

				const std::string runner = listed( files, file.m_by ) ? file.m_by : name;
				cfg_file_t        child{ file.m_name,
                                  ( folder / fs::u8path( file.m_name ) ).u8string( ),
                                  "Run by " + runner,
                                  true,
                                  false,
                                  name,
                                  runner };
				files.insert( files.begin( ) + static_cast< std::ptrdiff_t >( at++ ), std::move( child ) );
			}
		}

		void add_file( const std::string& cfg_folder, std::vector< cfg_file_t >& files, const std::string& name,
		               const char* note, bool chosen ) {
			const std::string path = ( fs::u8path( cfg_folder ) / fs::u8path( name ) ).u8string( );
			files.push_back( { name, path, note, chosen, false, { }, {} } );
			add_chain( cfg_folder, files, files.size( ) - 1 );
		}

		// runs the chosen files in order; what one of them runs comes with it.
		void exec_chosen( Interpreter& reader, const std::vector< cfg_file_t >& files ) {
			for( const cfg_file_t& file : files ) {
				if( file.m_chosen && file.m_parent.empty( ) )
					reader.exec( file.m_name );
			}
		}

		// the file a bind line is in, run on its own: a listed file's parent.
		const cfg_file_t* root_of( const std::vector< cfg_file_t >& files, const std::string& name ) {
			for( const cfg_file_t& file : files ) {
				if( equal_without_case( file.m_name, name.c_str( ) ) )
					return file.m_parent.empty( ) ? &file : root_of( files, file.m_parent );
			}

			return nullptr;
		}
	}

	std::vector< cfg_file_t > find_cfg_files( const std::string& cfg_folder ) {
		std::vector< cfg_file_t > files;
		const fs::path            folder = fs::u8path( cfg_folder );
		std::error_code           error;

		// the start file, then every file it runs.
		if( fs::is_regular_file( folder / "autoexec.cfg", error ) )
			add_file( cfg_folder, files, "autoexec.cfg", "Runs at every start", true );

		if( fs::is_regular_file( folder / "srconfigs" / "srconfigs.cfg", error ) &&
		    !listed( files, "srconfigs/srconfigs.cfg" ) )
			add_file( cfg_folder, files, "srconfigs/srconfigs.cfg", "srconfigs", false );

		// then the other cfg files that use SAR's words.
		std::vector< std::string > others;

		for( fs::directory_iterator at{ folder, error }, end; !error && at != end; at.increment( error ) ) {
			const std::string name = path_text( at->path( ).filename( ) );
			if( !at->is_regular_file( error ) || !ends_with( lowercase( name ), ".cfg" ) )
				continue;

			if( game_file( name ) || listed( files, name ) )
				continue;

			std::string text;

			if( read_file( at->path( ).u8string( ), text ) && uses_sar( text ) )
				others.push_back( name );
		}

		// by name.
		std::sort( others.begin( ), others.end( ) );

		for( const std::string& name : others ) {
			if( !listed( files, name ) )
				add_file( cfg_folder, files, name, "Uses SAR; you run it yourself", false );
		}

		return files;
	}

	std::vector< cfg_file_t > picked_files( const std::string& cfg_folder, const std::string& path,
	                                        const std::vector< cfg_file_t >& listed_files ) {
		std::vector< cfg_file_t > files = listed_files;

		// the picked file as a list entry.
		cfg_file_t file;
		file.m_name   = fs::u8path( path ).filename( ).u8string( );
		file.m_path   = path;
		file.m_note   = "Added by you";
		file.m_picked = true;

		// a file listed already is read from where it was picked, on its own.
		for( cfg_file_t& known : files ) {
			if( equal_without_case( known.m_name, file.m_name.c_str( ) ) ) {
				known = file;
				return files;
			}
		}

		// a new one goes at the end, with what it runs.
		files.push_back( file );
		add_chain( cfg_folder, files, files.size( ) - 1 );

		return files;
	}

	script_t read_setup( const std::string& cfg_folder, const std::vector< cfg_file_t >& files ) {
		script_t       script;
		read_context_t context{ &cfg_folder, &files };
		Interpreter    reader{ script, { read_cfg, nullptr, &context } };

		exec_chosen( reader, files );

		return script;
	}

	namespace {
		// "binds.cfg sets", "a.cfg, b.cfg set".
		std::string files_set( const std::vector< std::string >& names ) {
			std::string out;

			for( const std::string& name : names )
				out += ( out.empty( ) ? "" : ", " ) + name;

			return out + ( names.size( ) == 1 ? " sets" : " set" );
		}

		void add_once( std::vector< std::string >& names, const std::string& name ) {
			if( std::find( names.begin( ), names.end( ), name ) == names.end( ) )
				names.push_back( name );
		}
	}

	plan_t plan_setup( const std::string& cfg_folder, const std::vector< cfg_file_t >& files,
	                   const plan_sources_t& sources ) {
		script_t       script;
		read_context_t context{ &cfg_folder, &files };
		const reader_t reader{ read_cfg, nullptr, &context };
		Interpreter    interpreter{ script, reader };

		exec_chosen( interpreter, files );

		// the files that bind imported keys again: the client keeps the
		// import's binds over them (apply's kept binds), so it says so.
		plan_t                     plan = make_plan( script, reader, sources );
		std::vector< std::string > at_start;
		std::vector< std::string > by_hand;

		for( const bind_change_t& change : plan.m_binds ) {
			if( change.m_file.empty( ) )
				continue;

			const cfg_file_t* root  = root_of( files, change.m_file );
			const bool        start = root && equal_without_case( root->m_name, "autoexec.cfg" );

			add_once( start ? at_start : by_hand, change.m_file );
		}

		if( !at_start.empty( ) )
			plan.m_notes.push_back( files_set( at_start ) +
			                        " these keys at every start; the client keeps your imported binds." );

		if( !by_hand.empty( ) )
			plan.m_notes.push_back( files_set( by_hand ) + " these keys when you run " +
			                        ( by_hand.size( ) == 1 ? "it" : "them" ) +
			                        "; the client puts your imported binds back at the next map load." );

		return plan;
	}
}
