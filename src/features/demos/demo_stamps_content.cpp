#include "demo_stamps.h"

#include "callback.h"

#include <utility>

// what a demo says of the game's files, its VPKs and its scripts: when the client looks at them (game_files.h,
// script_inputs.h), and what goes into which file.
namespace p2sr::demos {
	// -- what the game looks in --

	// true when it is another than the last time: then the worker looks at everything again.
	bool DemoStamps::follow_mounts( ) {
		content_places_t places;
		places.m_client_folder = m_sources.m_client_folder;

		if( m_sources.m_game_root )
			places.m_game_root = m_sources.m_game_root( );

		// without the game's folder nothing has a name.
		if( !places.m_game_root.empty( ) && m_sources.m_mounted )
			places.m_mounts_known = m_sources.m_mounted( m_sources.m_context, places.m_mounted );

		if( places.m_mounts_known == m_places.m_mounts_known && places.m_mounted == m_places.m_mounted )
			return false;

		m_places = std::move( places );
		m_files.ask( );
		m_hashing.post( [ this, looked = m_places ] { m_files.look( looked, m_stop ); } );

		return true;
	}

	void DemoStamps::mounts_changed( ) {
		if( !follow_mounts( ) || !takes_data( ) )
			return;

		write_mounts( );
		m_files_written = false;
	}

	void DemoStamps::write_mounts( ) {
		// the look at the files says it when nobody knows.
		if( !m_places.m_mounts_known )
			return;

		for( const stamp::MessageWriter& message : stamp::mounts( m_places.mounts( ) ) )
			write( message, stream_t::files );
	}

	// -- the files --

	void DemoStamps::write_files( ) {
		m_files_written = true;
		m_files.visit( member_callback< &DemoStamps::write_scan >, this );
	}

	// what couldn't be looked at, then each VPK, then each file, and what all of it comes to.
	void DemoStamps::write_scan( const content_scan_t& scan ) {
		for( const unread_t& unread : scan.m_unread )
			write( stamp::unread( unread.m_kind, unread.m_name, unread.m_problem ), stream_t::files );

		for( const stamp::archive_t& archive : scan.m_archives ) {
			for( const stamp::MessageWriter& message : stamp::archive( archive ) )
				write( message, stream_t::files );
		}

		for( const checked_file_t& file : scan.m_files ) {
			if( file.m_problem )
				write( stamp::unread( stamp::content_file, file.m_name, file.m_problem ), stream_t::files );
			else
				write( stamp::file_checksum( file.m_crc, file.m_name.c_str( ) ), stream_t::files );
		}

		write( stamp::files_result( scan_result( scan ), count_files( scan ) ), stream_t::files );
	}

	// -- the scripts --

	void DemoStamps::script_machine_made( const void* machine, const char* owner ) {
		m_scripts.add_machine( machine, owner );
	}

	void DemoStamps::script_machine_gone( const void* machine ) {
		if( m_recording )
			m_scripts.flush( );

		// the running file gets the last ones.
		if( takes_data( ) )
			write_scripts( );

		// between two files they wait for the next one, which won't find the machine any more.
		stamp::script_t script;
		stamp::moment_t moment{ };

		while( m_recording && m_scripts.take( machine, script, moment ) )
			m_held.hold( stream_t::scripts, stamp::script( script ), moment );

		if( m_recording )
			lose_scripts( m_scripts.take_dropped( machine ) );

		m_scripts.remove_machine( machine );
	}

	void DemoStamps::script_input( const void* machine, const char* name, const char* text ) {
		m_scripts.add( machine, name, text, now( ) );
	}

	// a file starts: every text of the machines there are goes into it, however long ago it was given.
	void DemoStamps::start_scripts( ) {
		const char* problem = "the client doesn't listen";

		if( m_sources.m_scripts_problem )
			problem = m_sources.m_scripts_problem( m_sources.m_context );

		write( stamp::script_watch( problem ), stream_t::scripts );
		m_scripts.rewind( );
		write_scripts( );
	}

	// each under the moment the game gave it, in the order it did. only while the file takes data.
	void DemoStamps::write_scripts( ) {
		stamp::script_t script;
		stamp::moment_t moment{ };

		while( m_scripts.next( script, moment ) ) {
			m_held.hold( stream_t::scripts, stamp::script( script ), moment );
			settle( );
		}

		lose_scripts( m_scripts.take_dropped( ) );
	}

	void DemoStamps::lose_scripts( std::uint32_t count ) {
		if( count )
			m_held.lose( stream_t::scripts, "more than the client keeps", count, now( ) );
	}
}
