#include "session_tools.h"

#include "button_row.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "config.h"
#include "find_or_add.h"
#include "game_state.h"
#include "open_settings.h"
#include "practice/practice.h"
#include "recorded_partner/recorded_partner.h"
#include "session_rows.h"
#include "settings_layout.h"
#include "ui.h"

#include <cstdint>
#include <initializer_list>

// each does what its bind does, through the same Practice action, so Run mode refuses both.
namespace p2sr::settings {
	namespace {
		Client& client_of( void* context ) {
			return *static_cast< Client* >( context );
		}

		void practice_action( void* context, const char* name ) {
			client_of( context ).get< practice::Practice >( ).action( name );
		}

		void toggle_noclip( void* context, std::int32_t ) {
			practice_action( context, "noclip" );
		}

		void toggle_timescale( void* context, std::int32_t ) {
			practice_action( context, "timescale" );
		}

		// a slot's first button saves, its second loads.
		void savestate_action( void* context, std::int32_t button ) {
			practice_action( context, button == 0 ? "save_savestate" : "load_savestate" );
		}

		void bookmark_action( void* context, std::int32_t button ) {
			practice_action( context, button == 0 ? "save_bookmark" : "load_bookmark" );
		}

		void set_slot_serial( void* context, std::int32_t ) {
			practice_action( context, "slot_serial" );
		}

		bool partner_plays( void* context ) {
			const auto& partner = client_of( context ).get< recorded_partner::RecordedPartner >( );

			return partner.session( ) || partner.armed( );
		}

		// on starts this coop chamber again with a partner, as the Practice screen does.
		void toggle_partner( void* context, std::int32_t ) {
			Client& client  = client_of( context );
			auto&   partner = client.get< recorded_partner::RecordedPartner >( );

			// off stops the one that plays.
			if( partner_plays( context ) ) {
				partner.stop( );
				return;
			}

			// only a coop chamber with a board run has one.
			const char* map = client.game_state( ).m_map;

			if( !cm::coop_map( map ) || !partner.start( map ) )
				client.ui( ).toast( "A recorded partner plays in a coop chamber with a board run", toast_t::info );
		}

		// adds them, up to the first the screen refuses.
		bool add_tools( Client& client, std::initializer_list< row_tool_t > tools ) {
			for( row_tool_t tool : tools ) {
				tool.m_context = &client;

				if( !client.get< settings::OpenSettings >( ).screen( ).set_row_tool( tool ) )
					return false;
			}

			return true;
		}

		// the rows with a switch, which shows whether the tool is on.
		bool add_switch_rows( Client& client ) {
			row_tool_t noclip{ };
			noclip.m_setting = practice::noclip_row_setting;
			noclip.m_state   = component_callback< &practice::Practice::noclipping >;
			noclip.m_act     = &toggle_noclip;

			row_tool_t timescale{ };
			timescale.m_setting = practice::timescale_row_setting;
			timescale.m_state   = component_callback< &practice::Practice::timescaled >;
			timescale.m_act     = &toggle_timescale;

			row_tool_t partner{ };
			partner.m_setting = recorded_partner::row_setting;
			partner.m_state   = &partner_plays;
			partner.m_act     = &toggle_partner;

			return add_tools( client, { noclip, timescale, partner } );
		}

		// the rows with buttons: Save and Load beside a slot, Set beside the EHM serial.
		bool add_slot_rows( Client& client ) {
			row_tool_t savestates{ };
			savestates.m_setting    = practice::savestate_slot_setting;
			savestates.m_act        = &savestate_action;
			savestates.m_icons[ 0 ] = "save";
			savestates.m_icons[ 1 ] = "export";
			savestates.m_tips[ 0 ]  = "Save savestate";
			savestates.m_tips[ 1 ]  = "Load savestate";

			row_tool_t bookmarks{ };
			bookmarks.m_setting    = practice::bookmark_slot_setting;
			bookmarks.m_act        = &bookmark_action;
			bookmarks.m_icons[ 0 ] = "save";
			bookmarks.m_icons[ 1 ] = "export";
			bookmarks.m_tips[ 0 ]  = "Save bookmark";
			bookmarks.m_tips[ 1 ]  = "Load bookmark";

			row_tool_t serial{ };
			serial.m_setting    = practice::ehm_serial_setting;
			serial.m_act        = &set_slot_serial;
			serial.m_icons[ 0 ] = "check";
			serial.m_tips[ 0 ]  = "Set slot serial";

			return add_tools( client, { savestates, bookmarks, serial } );
		}

		// the Session settings panel sets its buttons.
		bool add_editors_row( Client& client ) {
			const setting_info_t row =
			    button_row( editors_row, tools_section, "Editors", "Move split triggers and viewsnaps in the world." );

			return find_or_add( client.config( ), row ) != invalid_setting;
		}
	}

	bool add_tool_rows( Client& client ) {
		return add_switch_rows( client ) && add_slot_rows( client ) && add_editors_row( client );
	}
}
