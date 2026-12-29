#include "board_submit.h"

#include "board.h"
#include "files.h"
#include "http_body.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <cstring>
#include <utility>

// what runs on the leaderboard's worker: the files, asking the boards about the key, and sending the runs.
namespace p2sr::board_submit {
	namespace {
		// the boards answer a form with a short row.
		constexpr std::size_t max_answer{ 256 * 1024 };

		// a challenge mode demo is a few MB.
		constexpr std::size_t max_demo{ 64 * 1024 * 1024 };

		// a demo goes up on the answer's time, and not everybody's line is fast.
		constexpr std::uint32_t post_timeout_ms{ 30000 };

		// the key in SourceAutoRecord's file: in portal2, where the boards' page says to put it, or beside it.
		std::string sar_key( const std::string& game_folder, const std::string& host ) {
			const std::string name = key_file_name( host );
			const std::string key  = read_key_file( game_folder + "/portal2/" + name, host );

			return key.empty( ) ? read_key_file( game_folder + "/" + name, host ) : key;
		}
	}

	void BoardSubmit::work( void* context, const std::atomic_bool& cancel ) {
		auto& self = *static_cast< BoardSubmit* >( context );
		job_t job;

		// one pass after the other, until nothing is left to do.
		while( !cancel && self.next_job( job ) ) {
			const std::string host = host_of( job.m_place.m_base );

			if( job.m_tasks & task_t::read_files )
				self.read_files( job );

			if( job.m_tasks & task_t::write_account )
				self.write_account_file( job.m_account );

			if( job.m_tasks & task_t::check_key )
				self.tell( self.check_key( job, cancel ) );

			if( job.m_tasks & task_t::take_sar_key )
				self.tell( { news_t::sar_key, { host, sar_key( job.m_place.m_game_folder, host ), {} } } );

			if( job.m_tasks & task_t::look_in_downloads ) {
				const place_t&    place = job.m_place;
				const std::string file  = newest_key_file( place.m_downloads, key_file_name( host ), place.m_pressed );
				self.tell( { news_t::downloaded_key, { host, read_key_file( file, host ), {} } } );
			}

			if( job.m_run.m_id )
				self.send_run( job, cancel );

			if( job.m_tasks & task_t::write_queue )
				self.write_queue_file( );
		}

		// the client closes: remove( ) writes what is left.
		if( cancel )
			self.m_working = false;
	}

	// the next pass, with a copy of what it needs. false when there is nothing to do, and the worker is done with us.
	bool BoardSubmit::next_job( job_t& job ) {
		const std::lock_guard lock{ m_mutex };

		job           = { };
		job.m_tasks   = std::exchange( m_tasks, 0u );
		job.m_place   = m_place;
		job.m_account = m_account;

		if( const queued_run_t* run = due_run( ) )
			job.m_run = *run;

		if( job.m_tasks || job.m_run.m_id )
			return true;

		// when is the next one due?
		std::int64_t next_try{ };
		for( const queued_run_t& run : m_queue ) {
			if( run.m_state == run_state_t::queued && ( !next_try || run.m_next_try < next_try ) )
				next_try = run.m_next_try;
		}

		m_next_try = next_try;
		m_working  = false;

		return false;
	}

	// the only way out of the queue: nothing leaves it before the boards approve the client. under m_mutex.
	const queued_run_t* BoardSubmit::due_run( ) const {
		if( !m_open || !m_sends || m_account.m_host != host_of( m_place.m_base ) )
			return nullptr;

		for( const queued_run_t& run : m_queue ) {
			const bool due = run.m_state == run_state_t::queued && run.m_next_try <= now( );
			if( due && run.m_profile == m_account.m_profile )
				return &run;
		}

		return nullptr;
	}

	// -- the files --

	void BoardSubmit::read_files( const job_t& job ) {
		const std::string host = host_of( job.m_place.m_base );
		std::string       text;

		// the queue first, so its runs are known once the account is. until the boards approve the client, no run waits.
		const std::string queue_path = user_file( queue_file );
		if( m_open && read_file( queue_path, text ) ) {
			std::vector< queued_run_t > runs;
			if( !read_queue( text, runs ) )
				move_aside( queue_path );

			for( const queued_run_t& run : runs )
				tell( { news_t::run_read, { }, { }, false, run } );

			// before what was offered meanwhile.
			const std::lock_guard lock{ m_mutex };
			m_queue.insert( m_queue.begin( ), runs.begin( ), runs.end( ) );
		}

		// the account, and whether SAR has one.
		message_t account{ news_t::account_read };
		if( read_file( user_file( account_file ), text, max_key_file ) )
			account.m_account = read_account( text );

		account.m_sar_has_key = !sar_key( job.m_place.m_game_folder, host ).empty( );
		tell( std::move( account ) );
	}

	// without a key there is no file: it is nowhere once the account is unlinked.
	void BoardSubmit::write_account_file( const account_t& account ) const {
		const std::string path = user_file( account_file );

		if( account.m_key.empty( ) )
			remove_file( path );
		else
			write_private_file( path, write_account( account ) );
	}

	void BoardSubmit::write_queue_file( ) {
		std::string text;
		{
			const std::lock_guard lock{ m_mutex };
			if( m_queue.empty( ) )
				return;

			trim_queue( m_queue );
			text = write_queue( m_queue );
		}

		write_file( user_file( queue_file ), text );
	}

	// -- the boards --

	BoardSubmit::message_t BoardSubmit::check_key( const job_t& job, const std::atomic_bool& cancel ) const {
		message_t message{ news_t::key_checked, job.m_account, link_state_t::unreached };

		// the boards say 400 to a key they don't know. any other error may come from something in front of them, and
		// costs nobody a key that is shown only once.
		const answer_t answer = post( job, "validate-user", { }, cancel );
		if( answer.m_code == 400 || answer.m_code == 401 )
			message.m_state = link_state_t::refused;

		// an answer without a player isn't the boards'.
		const std::string profile = answer.m_outcome == outcome_t::taken ? parse_user( answer.m_body ) : std::string{ };
		if( !profile.empty( ) ) {
			message.m_state             = link_state_t::linked;
			message.m_account.m_profile = profile;
		}

		return message;
	}

	void BoardSubmit::send_run( const job_t& job, const std::atomic_bool& cancel ) {
		queued_run_t run = job.m_run;
		std::string  demo;

		// the boards' own PB decides, just before: a run that got in on a try whose answer was lost isn't sent twice.
		if( read_demo( run, demo ) && beats_board( job, run, cancel ) )
			post_run( job, run, demo, cancel );

		// the client closes in the middle of it: the run stays as it was.
		if( cancel )
			return;

		// a run that waits for another key hasn't changed.
		const bool tried = run.m_state != run_state_t::queued || run.m_tries != job.m_run.m_tries;
		if( tried )
			settle( run );
	}

	bool BoardSubmit::read_demo( queued_run_t& run, std::string& demo ) const {
		if( !read_file( run.m_demo, demo, max_demo ) ) {
			try_again( run, "its demo couldn't be read" );
			return false;
		}

		if( leaderboard::demo_header_valid( demo.data( ), demo.size( ) ) )
			return true;

		run.m_state = run_state_t::failed;
		run.m_note  = "its demo is broken";

		return false;
	}

	bool BoardSubmit::beats_board( const job_t& job, queued_run_t& run, const std::atomic_bool& cancel ) {
		const answer_t answer = post( job, "current-pb", { form_field( "mapId", run.m_map_id ) }, cancel );

		// was it the key? then the run waits until the player links the account again.
		if( answer.m_outcome == outcome_t::refused ) {
			message_t checked = check_key( job, cancel );

			if( checked.m_state == link_state_t::unreached ) {
				try_again( run, "the boards don't answer" );
				return false;
			}

			if( checked.m_state == link_state_t::linked ) {
				run.m_state = run_state_t::rejected;
				run.m_note  = "http " + std::to_string( answer.m_code );
				return false;
			}

			tell( std::move( checked ) );

			const std::lock_guard lock{ m_mutex };
			m_sends = false;
			return false;
		}

		std::int64_t score{ };
		if( answer.m_outcome != outcome_t::taken || !parse_current_pb( answer.m_body, score ) ) {
			try_again( run, "the boards don't answer" );
			return false;
		}

		if( !score || run.m_score < score )
			return true;

		run.m_state = run_state_t::not_pb;
		return false;
	}

	void BoardSubmit::post_run( const job_t& job, queued_run_t& run, const std::string& demo,
	                            const std::atomic_bool& cancel ) const {
		const std::string score     = std::to_string( run.m_score );
		const std::string file_name = base_name( run.m_demo );

		const std::vector< form_part_t > parts{
		    form_field( "mapId", run.m_map_id ),
		    form_field( "score", score ),
		    { "demoFile", file_name.c_str( ), demo.data( ), demo.size( ) },
		};
		const answer_t answer = post( job, "auto-submit", parts, cancel );

		switch( answer.m_outcome ) {
		case outcome_t::taken:
			run.m_state = run_state_t::submitted;
			run.m_note.clear( );
			break;

		case outcome_t::refused:
			run.m_state = run_state_t::rejected;
			run.m_note  = "http " + std::to_string( answer.m_code );
			break;

		case outcome_t::unreached:
			try_again( run, "the boards don't answer" );
			break;
		}
	}

	// later, or never after the last try.
	void BoardSubmit::try_again( queued_run_t& run, const char* why ) const {
		++run.m_tries;
		run.m_note     = why;
		run.m_next_try = now( ) + retry_delay( run.m_tries );

		if( run.m_tries >= max_tries )
			run.m_state = run_state_t::failed;
	}

	// what became of a run goes into the queue and to the player.
	void BoardSubmit::settle( const queued_run_t& run ) {
		{
			const std::lock_guard lock{ m_mutex };

			// the player unlinked the account meanwhile: that settled it.
			const auto same    = [ & ]( const queued_run_t& each ) { return each.m_id == run.m_id; };
			const auto waiting = std::find_if( m_queue.begin( ), m_queue.end( ), same );
			if( waiting == m_queue.end( ) || waiting->m_state != run_state_t::queued )
				return;

			*waiting = run;
			m_tasks |= task_t::write_queue;
		}

		tell( { news_t::run_tried, { }, { }, false, run } );
	}

	// one form with the key. it goes to the board the key is for and to no other.
	BoardSubmit::answer_t BoardSubmit::post( const job_t& job, const char* endpoint, std::vector< form_part_t > parts,
	                                         const std::atomic_bool& cancel ) const {
		if( job.m_account.m_key.empty( ) || job.m_account.m_host != host_of( job.m_place.m_base ) )
			return { outcome_t::unreached, 0, {} };

		// the last door, whoever asks: before the boards approve the client, they are only ever asked whose key it is.
		const bool about_a_run = std::strcmp( endpoint, "validate-user" ) != 0;
		if( about_a_run && !runs_may_go_to( job.m_place.m_base ) )
			return { outcome_t::unreached, 0, {} };

		// the form.
		parts.insert( parts.begin( ), form_field( "auth_hash", job.m_account.m_key ) );
		const std::string boundary     = form_boundary( static_cast< std::uint64_t >( now( ) ), parts );
		const std::string content_type = form_content_type( boundary );
		const std::string form         = form_body( boundary, parts );
		const std::string url          = leaderboard::api_v2_url( job.m_place.m_base.c_str( ), endpoint );

		// where its answer goes.
		http_body_t     received{ max_answer };
		os::http_post_t request{ };
		request.m_request.m_url          = url.c_str( );
		request.m_request.m_user_agent   = user_agent( );
		request.m_request.m_timeout_ms   = post_timeout_ms;
		request.m_request.m_sink         = &http_body_sink;
		request.m_request.m_sink_context = &received;
		request.m_request.m_cancel       = &cancel;

		request.m_content_type = content_type.c_str( );
		request.m_body         = form.data( );
		request.m_body_size    = form.size( );

		const os::http_response_t response =
		    m_sources.m_post ? m_sources.m_post( m_sources.m_context, request ) : os::http_post( request );

		return { outcome( response ), response.m_code, std::move( received.m_text ) };
	}

	void BoardSubmit::tell( message_t message ) {
		const std::lock_guard lock{ m_mutex };
		m_news.push_back( std::move( message ) );
		m_has_news = true;
	}
}
