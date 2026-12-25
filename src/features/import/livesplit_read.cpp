// the review's files: picked with the system's picker or from LiveSplit's recent list, read on their own thread.
#include "livesplit_import.h"

#include "files.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::livesplit_import {
	namespace {
		// LiveSplit's settings file, in its folder.
		constexpr const char* settings_file{ "settings.cfg" };

		// a read thread's work: the folder's recent Portal 2 files, then each file.
		void read_files( std::vector< std::string > paths, const std::string& folder, std::string& problem,
		                 std::vector< std::string >& out_paths ) {
			// LiveSplit's own list first, when its folder is given.
			if( !folder.empty( ) ) {
				std::string                    text;
				std::vector< recent_splits_t > recent;

				if( !read_file( folder + "/" + settings_file, text ) )
					problem = "its settings.cfg couldn't be read";
				else if( !parse_recent_splits( text, recent ) )
					problem = "its settings.cfg has no recent splits list";

				// add its Portal 2 files that still exist, each once.
				for( const recent_splits_t& file : recent ) {
					std::error_code error;

					if( !contains_without_case( file.m_game.c_str( ), "portal 2" ) ||
					    !std::filesystem::is_regular_file( std::filesystem::u8path( file.m_path ), error ) ||
					    std::find( paths.begin( ), paths.end( ), file.m_path ) != paths.end( ) )
						continue;

					paths.push_back( file.m_path );
				}
			}

			// no more than the review holds.
			if( paths.size( ) > max_pages )
				paths.resize( max_pages );

			out_paths = std::move( paths );
		}
	}

	bool LivesplitImport::choose_file( ) {
		if( !m_installed || busy( ) )
			return false;

		// ask the system's picker; poll( ) takes its answer.
		const pick_fn_t pick = m_sources.m_pick ? m_sources.m_pick : &os::pick_files;
		m_pick               = pick( "Import LiveSplit splits", "LiveSplit splits", "lss" );
		m_pick_kind          = pick_kind_t::splits;

		if( !m_pick )
			return false;

		listen( );
		poll( );

		return true;
	}

	bool LivesplitImport::find_files( ) {
		if( !m_installed || busy( ) )
			return false;

		// a known folder needs no picker.
		if( !m_folder.empty( ) )
			return read_recent( m_folder );

		const pick_fn_t pick = m_sources.m_pick ? m_sources.m_pick : &os::pick_file;
		m_pick               = pick( "Find LiveSplit's files: choose settings.cfg in LiveSplit's folder", "LiveSplit settings",
		                             "cfg" );
		m_pick_kind          = pick_kind_t::settings;

		if( !m_pick )
			return false;

		listen( );
		poll( );

		return true;
	}

	bool LivesplitImport::read_recent( const std::string& folder ) {
		if( !m_installed || busy( ) || folder.empty( ) )
			return false;

		auto job      = std::make_shared< read_job_t >( );
		job->m_folder = folder;
		start_read( std::move( job ) );

		return true;
	}

	// splits files with a long history are a few megabytes each: they are
	// read and parsed on a thread of their own, or here when none can start.
	void LivesplitImport::start_read( std::shared_ptr< read_job_t > job ) {
		// the work owns the job, so it can outlive the screen.
		m_read          = job;
		const auto work = [ job ] { run_read( *job ); };

		try {
			std::thread{ work }.detach( );
		} catch( ... ) {
			work( );
		}

		listen( );
		publish( );
	}

	void LivesplitImport::run_read( read_job_t& job ) {
		std::vector< std::string > paths;
		read_files( std::move( job.m_paths ), job.m_folder, job.m_problem, paths );

		for( const std::string& path : paths ) {
			read_file_t& file = job.m_files.emplace_back( );
			file.m_path       = path;
			file.m_read       = read_lss( path, file.m_run, file.m_problem );
		}

		job.m_done.store( true, std::memory_order_release );
	}

	void LivesplitImport::take_read( read_job_t& job ) {
		Ui* ui = m_sources.m_ui;

		// did the folder's list read?
		if( !job.m_folder.empty( ) ) {
			if( !job.m_problem.empty( ) ) {
				// a folder that moved is asked for again next time.
				set_folder( "" );
				std::snprintf( m_empty_note, sizeof( m_empty_note ), "That isn't LiveSplit's folder: %s.",
				               job.m_problem.c_str( ) );

				if( ui )
					ui->toast( m_empty_note, toast_t::error );

				publish( );
				return;
			}

			set_folder( job.m_folder );

			if( job.m_files.empty( ) )
				copy_text( m_empty_note, "LiveSplit hasn't opened Portal 2 splits lately. Choose the files instead." );
		}

		std::size_t first = 0;
		bool        added = false;

		// each file becomes a page, or a toast says why not.
		for( read_file_t& file : job.m_files ) {
			const std::string name = base_name( file.m_path );

			if( !file.m_read ) {
				if( ui ) {
					char text[ 192 ];
					std::snprintf( text, sizeof( text ), "%s can't be imported: %s.", name.c_str( ),
					               file.m_problem.c_str( ) );
					ui->toast( text, toast_t::error );
				}

				continue;
			}

			if( file.m_run.m_segments.size( ) > max_segments ) {
				if( ui )
					ui->toast( "That splits file has more segments than any Portal 2 run.", toast_t::error );

				continue;
			}

			if( review( std::move( file.m_run ), name.c_str( ), file.m_path.c_str( ) ) && !added ) {
				first = m_page;
				added = true;
			}
		}

		// show the first of the new ones.
		if( added )
			set_page( first );
		else
			publish( );
	}
}
