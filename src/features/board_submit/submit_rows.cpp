#include "submit_rows.h"

#include "settings/button_row.h"

#include <cstdio>
#include <iterator>

// the rows' texts, and what the account's says in each state.
namespace p2sr::board_submit {
	namespace {
		// one per action, in its order.
		constexpr const char* labels[]{
		    "",
		    "Link account",
		    "Use SAR's key",
		    "Paste key",
		    "Check again",
		    "Cancel",
		    "Unlink",
		};
		static_assert( std::size( labels ) == static_cast< std::size_t >( link_action_t::count ),
		               "every action needs a label" );

		// one per state, in its order.
		constexpr const char* state_texts[]{
		    "not read yet",
		    "not linked",
		    "waiting for a key",
		    "checking the key",
		    "linked",
		    "linked, not checked",
		    "key refused",
		};
		static_assert( std::size( state_texts ) == static_cast< std::size_t >( link_state_t::count ),
		               "every state needs a text" );
	}

	setting_info_t account_setting_info( ) {
		return settings::button_row( account_setting, rows_section, "Boards account",
		                             "Links the client to your account on portal2.sr. If you make a new key there, your old one stops "
		                             "working, also in SAR." );
	}

	setting_info_t submit_setting_info( ) {
		setting_info_t row{ };

		// the row's texts.
		row.m_name        = submit_setting;
		row.m_owner       = "client";
		row.m_section     = rows_section;
		row.m_label       = "Submit runs to the boards";
		row.m_description = "Each run that counts and beats your time there, with its demo.";

		// off; a toggle goes from 0 to 1.
		row.m_type    = setting_type_t::toggle;
		row.m_maximum = 1.0;

		return row;
	}

	// -- the account's row --

	link_action_t account_row_t::action( std::size_t button ) const noexcept {
		if( button >= link_buttons )
			return link_action_t::none;

		const bool right = button == 0;

		switch( m_state ) {
		case link_state_t::waiting:
			return right ? link_action_t::cancel : link_action_t::paste_key;

		case link_state_t::checking:
			return right ? link_action_t::cancel : link_action_t::none;

		case link_state_t::linked:
			return right ? link_action_t::unlink : link_action_t::none;

		case link_state_t::unreached:
			return right ? link_action_t::check_again : link_action_t::unlink;

		default:
			break;
		}

		// the key of a player who has SAR spares them a new one.
		if( m_sar_has_key )
			return right ? link_action_t::use_sar_key : link_action_t::make_key;

		return right ? link_action_t::make_key : link_action_t::paste_key;
	}

	const char* account_row_t::label( std::size_t button ) const noexcept {
		return labels[ static_cast< std::size_t >( action( button ) ) ];
	}

	void account_row_t::note( const char* name, const char* hint, char* out, std::size_t size ) const {
		const char* text{ "" };

		switch( m_state ) {
		case link_state_t::waiting:
			text = "Copy your key in your browser, then press Paste key here";
			break;

		case link_state_t::checking:
			text = "Checking the key with the boards";
			break;

		case link_state_t::linked:
			// theirs, by its name.
			if( name[ 0 ] )
				std::snprintf( out, size, "Linked as %s", name );
			else
				std::snprintf( out, size, "Linked with the key %s", hint );
			return;

		case link_state_t::unreached:
			text = "Your key is kept, but the boards haven't checked it yet";
			break;

		case link_state_t::refused:
			text = "The boards didn't take that key. A newer one may have replaced it";
			break;

		default:
			if( m_sar_has_key )
				text = "You have a key for SAR. A new one would stop it from working";
			break;
		}

		std::snprintf( out, size, "%s", text );
	}

	const char* account_row_t::state_text( ) const noexcept {
		return state_texts[ static_cast< std::size_t >( m_state ) ];
	}
}
