#include "board_submit.h"

#include "boards/boards.h"
#include "callback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "find_or_add.h"
#include "settings/open_settings.h"
#include "shell.h"
#include "text.h"

// linking the player's account: the key from SourceAutoRecord's file, from a new one in Downloads or from the clipboard,
// and what the account's row in Settings does.
namespace p2sr::board_submit {
	// -- the row --

	bool BoardSubmit::add_account_row( ) {
		if( find_or_add( config( ), account_setting_info( ) ) == invalid_setting )
			return false;

		// its buttons change with the account.
		show_state( );
		return true;
	}

	void BoardSubmit::show_state( ) {
		// the second button keeps its label while it fades away.
		if( second_button( ) )
			m_second_label = m_row.label( 1 );

		// the account's buttons as they are now.
		settings::row_tool_t account{ };
		account.m_setting      = account_setting;
		account.m_act          = member_callback< &BoardSubmit::press >;
		account.m_labels[ 0 ]  = m_row.label( 0 );
		account.m_labels[ 1 ]  = m_second_label;
		account.m_second_shown = member_callback< &BoardSubmit::second_button >;
		account.m_note         = member_callback< &BoardSubmit::account_note >;
		account.m_context      = this;
		get< settings::OpenSettings >( ).screen( ).set_row_tool( account );

		// what became of the run the panel is about.
		if( get< cm::CmFinishScreen >( ).showing( ) )
			get< cm::CmFinishScreen >( ).set_submit_line( finish_line( ) );
	}

	void BoardSubmit::press( std::size_t button ) {
		if( !m_installed )
			return;

		switch( m_row.action( button ) ) {
		case link_action_t::make_key:
			make_key( );
			break;

		case link_action_t::use_sar_key:
			set_account( { }, link_state_t::checking, task_t::take_sar_key );
			break;

		case link_action_t::paste_key:
			paste_key( );
			break;

		case link_action_t::check_again:
			check_again( );
			break;

		case link_action_t::cancel:
			// a key that is in the account's file stays there.
			if( m_kept )
				set_account( m_account, link_state_t::unreached, 0 );
			else
				set_account( { }, link_state_t::unlinked, 0 );
			break;

		case link_action_t::unlink:
			forget_account( link_state_t::unlinked );
			fail_waiting_runs( );
			say( "Account unlinked. Your key still works until you remove it on the boards.", "account unlinked" );
			break;

		default:
			break;
		}

		changed( );
	}

	const char* BoardSubmit::note( const char* own_profile, const char* name ) {
		const bool theirs = !m_account.m_profile.empty( ) && m_account.m_profile == own_profile;
		m_row.note( theirs ? name : "", key_hint( m_account.m_key ).c_str( ), m_note, sizeof( m_note ) );

		return m_note;
	}

	const char* BoardSubmit::account_note( ) {
		boards::Boards&                boards = get< boards::Boards >( );
		const leaderboard::standing_t* you    = boards.standing( );

		return note( boards.profile( ), you ? you->m_name : "" );
	}

	// -- what the buttons do --

	void BoardSubmit::set_account( const account_t& account, link_state_t state, std::uint32_t tasks ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_account = account;

			// what was asked about the old one doesn't matter any more.
			m_tasks &= ~( task_t::check_key | task_t::take_sar_key | task_t::look_in_downloads );
		}

		if( tasks & task_t::write_account )
			m_kept = !account.m_key.empty( );

		m_row.m_state = state;
		ask( tasks );
	}

	void BoardSubmit::make_key( ) {
		const std::string page = key_page_url( base_url( ) );
		if( page.empty( ) ) {
			say( "No key can be made: the boards' address is unknown", "no page to make a key on" );
			return;
		}

		// a scripted test opens no browser, and has its own folder for Downloads.
		const bool test = client( ).test_mode( );

		if( !test && !os::open_url( page.c_str( ) ) )
			say( ( "The browser didn't open. Make your key at " + page ).c_str( ), "the browser didn't open" );

		// only a file newer than this press counts.
		{
			const std::lock_guard lock{ m_mutex };
			m_place.m_pressed   = std::filesystem::file_time_type::clock::now( );
			m_place.m_downloads = test ? user_file( "downloads" ) : os::downloads_folder( );
		}

		m_wait_until = now( ) + wait_seconds;
		set_account( { }, link_state_t::waiting, task_t::look_in_downloads );
	}

	// the only place that reads the clipboard; a scripted test leaves it alone.
	void BoardSubmit::paste_key( ) {
		std::string text;
		if( !client( ).test_mode( ) )
			os::paste_text( text );

		take_key( text );
	}

	void BoardSubmit::take_key( const std::string& text ) {
		const std::string key = key_from_text( text, host_of( base_url( ) ) );
		if( key.empty( ) )
			say( "There is no key in the clipboard. Copy yours on the boards' page first", "no key was pasted" );
		else
			link( key );
	}

	void BoardSubmit::check_again( ) {
		m_row.m_state = link_state_t::checking;
		ask( task_t::check_key );
	}

	void BoardSubmit::link( const std::string& key ) {
		m_kept = false;
		set_account( { host_of( base_url( ) ), key, {} }, link_state_t::checking, task_t::check_key );
	}

	void BoardSubmit::forget_account( link_state_t state ) {
		set_account( { }, state, task_t::write_account );
	}

	// runs of an account the player takes away never go anywhere.
	void BoardSubmit::fail_waiting_runs( ) {
		{
			const std::lock_guard lock{ m_mutex };
			for( std::vector< queued_run_t >* runs : { &m_queue, &m_runs } ) {
				for( queued_run_t& run : *runs ) {
					if( run.m_state != run_state_t::queued )
						continue;

					run.m_state = run_state_t::failed;
					run.m_note  = "the account was unlinked";

					if( run.m_id == m_finish_id )
						copy_text( m_finish_line, "Not submitted to portal2.sr: the account was unlinked" );
				}
			}
		}

		ask( task_t::write_queue );
	}

	// -- what the worker found --

	void BoardSubmit::hear_account( const message_t& message ) {
		m_row.m_sar_has_key = message.m_sar_has_key;

		// the player was faster than the disk.
		if( m_row.m_state != link_state_t::loading )
			return;

		// another board's key stays in its file, for when the boards' address goes back.
		const account_t& account = message.m_account;
		const bool       usable  = !account.m_key.empty( ) && account.m_host == host_of( base_url( ) );

		m_kept = usable;

		if( !usable )
			set_account( { }, link_state_t::unlinked, 0 );
		else if( account.m_profile.empty( ) )
			set_account( account, link_state_t::checking, task_t::check_key );
		else
			set_account( account, link_state_t::linked, 0 );
	}

	void BoardSubmit::hear_key( const message_t& message ) {
		const std::string& key = message.m_account.m_key;

		// from SAR's file: the player pressed for it and didn't cancel since.
		if( message.m_news == news_t::sar_key ) {
			if( m_row.m_state != link_state_t::checking || !m_account.m_key.empty( ) )
				return;

			if( !key.empty( ) ) {
				link( key );
				return;
			}

			m_row.m_sar_has_key = false;
			m_row.m_state       = link_state_t::unlinked;
			say( "SAR's key file is gone. Link your account with a new key", "SAR's key file is gone" );
			return;
		}

		// from Downloads: only while the client waits for one, and not forever.
		if( m_row.m_state != link_state_t::waiting )
			return;

		if( !key.empty( ) ) {
			say( m_row.m_sar_has_key ? "Got your key. SAR needs that file too: copy it from Downloads to Portal 2/portal2"
			                         : "Got your key from Downloads",
			     "a key file came" );
			link( key );
		}
		else if( now( ) >= m_wait_until ) {
			m_row.m_state = link_state_t::unlinked;
			say( "No key file came. Press Link account to try again", "no key file came" );
		}
	}

	void BoardSubmit::hear_check( const message_t& message ) {
		// another key since, or none.
		if( m_account.m_key.empty( ) || message.m_account.m_key != m_account.m_key )
			return;

		switch( message.m_state ) {
		case link_state_t::linked:
			set_account( message.m_account, link_state_t::linked, task_t::write_account );
			say( "Account linked", "account linked" );
			break;

		case link_state_t::refused:
			forget_account( link_state_t::refused );
			say( "The boards didn't take that key", "the boards refused the key" );
			break;

		default:
			// kept all the same, and checked at the next start.
			set_account( m_account, link_state_t::unreached, task_t::write_account );
			say( "The boards don't answer. Your key is kept", "the boards didn't answer about the key" );
			break;
		}
	}
}
