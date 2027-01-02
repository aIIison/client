#include "config.h"
#include "feature_table.h"
#include "practice/practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "run/ghost.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/place_editor.h"
#include "settings/row_menu.h"
#include "settings/row_places.h"
#include "settings/setting_binds.h"
#include "settings/value_bind.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "settings_shown.h"
#include "settings_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "visuals/crosshair_scale.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace settings;

		// what the value bar's key does.
		bind_kind_t ValueBind::* g_bind_kind{ };
	}

	template struct private_member_t< g_bind_kind, &ValueBind::m_kind >;

	namespace {
		// a tool a row switches, or runs buttons of.
		struct fake_tool_t {
			bool                        m_on{ };
			std::vector< std::int32_t > m_actions;
		};

		bool tool_on( void* context ) {
			return static_cast< fake_tool_t* >( context )->m_on;
		}

		void tool_flip( void* context, std::int32_t ) {
			auto& tool = *static_cast< fake_tool_t* >( context );
			tool.m_on  = !tool.m_on;
		}

		void tool_run( void* context, std::int32_t action ) {
			static_cast< fake_tool_t* >( context )->m_actions.push_back( action );
		}

		// an undo there is only sometimes, with a note.
		struct fake_undo_t {
			bool        m_shown{ };
			std::string m_note;
			int         m_presses{ };
		};

		bool undo_shown( void* context ) {
			return static_cast< fake_undo_t* >( context )->m_shown;
		}

		const char* undo_note( void* context ) {
			return static_cast< fake_undo_t* >( context )->m_note.c_str( );
		}

		void undo_press( void* context, std::int32_t ) {
			++static_cast< fake_undo_t* >( context )->m_presses;
		}

		// Import counts one, its Undo ten.
		void import_press( void* context, std::int32_t action ) {
			static_cast< fake_undo_t* >( context )->m_presses += action == 1 ? 10 : 1;
		}

		// a tool row switches its tool and shows its state; buttons run by index.
		bool tool_switch_rows( Config& config, SettingsModel& model, fake_tool_t& tool ) {
			const auto toggle = config.add(
			    { "tool_thing", "client", "Practice", "Thing", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto slot = config.add( { "thing_slot", "client", "Practice", "Thing slot", "",
			                                setting_type_t::integer, 1.0, 1.0, 9.0, nullptr } );

			// two tool rows: one with a switch, one with buttons only.
			row_tool_t thing{ "tool_thing", tool_on, tool_flip, &tool };
			row_tool_t buttons{ "thing_slot", nullptr, tool_run, &tool, { "save", "export" }, { "Save", "Load" } };
			if( !( model.set_row_tool( thing ) && model.set_row_tool( buttons ) && model.set_row_tool( thing ) ) )
				return false;

			// a tool row shows its tool's state.
			if( !( row_for( model, toggle ) && row_for( model, toggle )->m_tool &&
			       !row_for( model, toggle )->m_on && !row_for( model, toggle )->m_menu ) )
				return false;

			if( !( model.toggle( toggle ) && tool.m_on && row_for( model, toggle )->m_on &&
			       !row_for( model, toggle )->m_changed && config.saved( toggle ) == 0.0 && !config.toggle( toggle ) ) )
				return false;

			// the tool changed on its own (its bind): the row says so once rebuilt.
			tool.m_on = false;
			if( !model.tools_changed( ) )
				return false;

			model.rebuild( );
			if( !( !model.tools_changed( ) && !row_for( model, toggle )->m_on ) )
				return false;

			// buttons: their index; none past the ones given, and the toggle's 0 only for a toggle.
			if( !( row_for( model, slot )->m_actions == 2 &&
			       std::strcmp( row_for( model, slot )->m_action_tip0, "Save" ) == 0 && model.act( slot, 1 ) &&
			       model.act( slot, 0 ) && !model.act( slot, 2 ) && tool.m_actions == std::vector< std::int32_t >{ 1, 0 } ) )
				return false;

			// a setting without a tool has no actions.
			if( model.act( config.find( "feature_pb_ghost" ), 0 ) )
				return false;

			return true;
		}

		// a text button with no switch, with its note; Enter (toggle) presses it and the value stays.
		bool tool_button_row( Config& config, SettingsModel& model, fake_undo_t& undo ) {
			const auto undo_row = config.add(
			    { "tool_undo", "client", "Practice", "Undo", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			row_tool_t text{ "tool_undo" };
			text.m_context     = &undo;
			text.m_labels[ 0 ] = "Undo";
			text.m_note        = undo_note;
			text.m_act         = undo_press;
			if( !( model.set_row_tool( text ) && row_for( model, undo_row ) ) )
				return false;

			undo.m_note = "Imported today";
			if( !model.tools_changed( ) )
				return false;

			model.rebuild( );
			if( !( row_for( model, undo_row ) && row_for( model, undo_row )->m_type == -1 &&
			       std::strcmp( row_for( model, undo_row )->m_action_label0, "Undo" ) == 0 &&
			       std::strcmp( row_for( model, undo_row )->m_note, "Imported today" ) == 0 &&
			       model.buttons_only( undo_row ) && !model.tools_changed( ) ) )
				return false;

			if( !( model.toggle( undo_row ) && undo.m_presses == 1 && config.saved( undo_row ) == 0.0 &&
			       model.act( undo_row, 0 ) && undo.m_presses == 2 && !model.act( undo_row, 1 ) ) )
				return false;

			return true;
		}

		// an import's row: Import… always, Undo only while there
		// is an import; the row is rebuilt when that changes.
		bool tool_import_row( Config& config, SettingsModel& model, fake_undo_t& undo ) {
			const auto import_row = config.add(
			    { "tool_import", "client", "Practice", "Import", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			row_tool_t imports{ "tool_import" };
			imports.m_context     = &undo;
			imports.m_labels[ 0 ] = "Import…";
			imports.m_labels[ 1 ] = "Undo";
			imports.m_act         = import_press;

			// the second button, Undo, shows only while there is an import.
			imports.m_second_shown = undo_shown;
			undo.m_presses         = 0;
			if( !( model.set_row_tool( imports ) && row_for( model, import_row ) &&
			       row_for( model, import_row )->m_actions == 1 &&
			       std::strcmp( row_for( model, import_row )->m_action_label1, "Undo" ) == 0 &&
			       !model.act( import_row, 1 ) && model.act( import_row, 0 ) && undo.m_presses == 1 ) )
				return false;

			undo.m_shown = true;
			if( !model.tools_changed( ) )
				return false;

			model.rebuild( );
			if( !( !model.tools_changed( ) && row_for( model, import_row )->m_actions == 2 &&
			       model.act( import_row, 1 ) && undo.m_presses == 11 ) )
				return false;

			return true;
		}

		// a tool row shows its tool's state, not its setting's, and
		// switching it runs the tool; a row's buttons run their action. Tool
		// toggles have no Reset or menu.
		bool test_tool_rows( ) {
			fake_tool_t   tool;
			fake_undo_t   undo;
			Config        config;
			SettingsModel model( config );

			return tool_switch_rows( config, model, tool ) && tool_button_row( config, model, undo ) &&
			       tool_import_row( config, model, undo );
		}

		// a row's own note, as a value by place gives it one.
		bool own_note( void*, setting_id_t, char* note, std::size_t size ) {
			copy_text( note, size, "Practice here: Dot" );
			return false;
		}

		// a tool's note takes the place of the row's own; without one the row keeps its own, and nothing is new.
		bool test_tool_note( ) {
			fake_undo_t   tool;
			Config        config;
			SettingsModel model( config );
			model.set_row_state( own_note, nullptr );
			const auto style = config.add(
			    { "thing_style", "client", "Practice", "Style", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );

			// a button beside the row's switch, with nothing to say yet.
			row_tool_t folder{ "thing_style" };
			folder.m_context     = &tool;
			folder.m_labels[ 0 ] = "Open folder";
			folder.m_act         = undo_press;
			folder.m_note        = undo_note;
			folder.m_beside      = true;
			if( !( model.set_row_tool( folder ) && row_for( model, style ) ) )
				return false;

			if( !( text_is( row_for( model, style )->m_note, "Practice here: Dot" ) && !model.tools_changed( ) ) )
				return false;

			// its note comes, then goes.
			tool.m_note = "Not listed: a!.png";
			if( !model.tools_changed( ) )
				return false;

			model.rebuild( );
			if( !( text_is( row_for( model, style )->m_note, "Not listed: a!.png" ) && !model.tools_changed( ) ) )
				return false;

			tool.m_note.clear( );
			if( !model.tools_changed( ) )
				return false;

			model.rebuild( );

			return text_is( row_for( model, style )->m_note, "Practice here: Dot" ) && !model.tools_changed( );
		}

		// a row whose feature misses something says what, and isn't locked for it.
		bool test_row_need( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;

			if( !client.start_rows( ) )
				return false;

			const auto slot = config.add( { "savestate_slot", "client", savestates_section, "Slot", "",
			                                setting_type_t::integer, 1.0, 1.0, 9.0, nullptr } );
			rows.rows_added( );

			char       note[ 160 ]{ };
			const bool locked = rows.row_state( slot, note, sizeof( note ) );

			client.play_in( run_mode_t::practice );
			const bool open = !rows.row_state( slot, note, sizeof( note ) );
			const bool asks = text_is( note, client.get< practice::Savestates >( ).waits_for( ) );

			return locked && open && asks;
		}

		// a practice-only feature's tool row and tuning lock in Run
		// mode with their values kept, and Practice unlocks them.
		bool test_practice_only_rows( ) {
			RowsClient       client;
			Config&          config    = client.config( );
			FeatureSettings& rows      = client.m_rows;
			bool             passed    = client.start_rows( );
			const auto       timescale = config.add( { "practice_timescale", "client", "Practice", "Practice timescale", "",
			                                           setting_type_t::decimal, 0.5, 0.1, 10.0, nullptr } );
			const auto       noclip    = config.add(
                { "tool_noclip", "client", "Practice", "Noclip", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto partner = config.add( { recorded_partner::row_setting, "client", "Practice", "Recorded partner", "",
			                                   setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto wait    = config.add( { "recorded_partner_timing", "client", "Practice", "Partner timing", "",
			                                   setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const auto plain   = config.add( { "plain_number", "client", "Interface", "A number", "",
			                                   setting_type_t::integer, 1.0, 0.0, 9.0, nullptr } );
			rows.rows_added( );
			SettingsModel model( config );
			model.set_row_state( member_callback< &FeatureSettings::row_state >, &rows );
			model.set_heading_state( member_callback< &FeatureSettings::heading_state >, &rows );

			// each tuning setting belongs to its feature.
			passed = passed && FeatureSettings::owner_of( "practice_timescale" ) == practice::Timescale::which( ) &&
			         FeatureSettings::owner_of( "plain_number" ) == no_feature;
			passed = passed && model.locked( timescale ) && model.locked( noclip ) && model.locked( wait ) &&
			         !model.locked( plain );
			passed = passed && !model.step( timescale, 1.0 ) && config.decimal( timescale ) == 0.5 && !model.toggle( noclip ) &&
			         model.step( plain, 1.0 );

			// in Practice mode the rows open up.
			client.play_in( run_mode_t::practice );
			model.rebuild( );
			passed = passed && !model.locked( timescale ) && !model.locked( wait ) && model.step( timescale, 1.0 ) &&
			         config.decimal( timescale ) > 0.5;

			// a tool that can't be used where the player is (the recorded
			// partner out of challenge mode): its row alone is locked and says why.
			char note[ 160 ]{ };
			passed = passed && rows.row_state( partner, note, sizeof( note ) ) &&
			         text_is( note, recorded_partner::needs_challenge_mode ) && !model.toggle( partner ) &&
			         !model.locked( noclip ) && !model.locked( wait );
			client.game( ).m_state.m_challenge_mode = true;
			passed                                  = passed && !model.locked( partner );

			return passed;
		}

		// the tag of a setting's row, once shown; "(no row)" without one that has a menu.
		std::string row_tag( SettingsModel& model, setting_id_t setting ) {
			model.reveal( setting );

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const row_t& row = model.rows( )[ index ];
				if( row.m_id == static_cast< std::int32_t >( setting ) && row.m_menu )
					return row.m_tag;
			}

			return "(no row)";
		}

		// a toggle bind switches the row as a click does, and is refused
		// where a click is (a practice-only row in Run mode).
		bool test_toggle_bind( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = client.start_rows( );
			SettingsModel    model( config );
			model.set_row_state( member_callback< &FeatureSettings::row_state >, &rows );
			model.set_row_menu( member_callback< &FeatureSettings::row_menu >, &rows );
			const auto ghost  = config.find( "feature_pb_ghost" );
			const auto funnel = config.find( "feature_funnel_into_portals" );
			const auto rate   = config.find( "feature_partner_view_fps" );
			const auto mute   = config.find( "feature_dialogue_mute" );
			const auto plain =
			    config.add( { "plain_switch", "client", "Interface", "A switch", "A setting that isn't a feature row.",
			                  setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// what a row offers to bind, and toggling it.
			passed = passed && ( model.offers( ghost ) & row_offer::toggle_bind ) && model.toggle( ghost ) &&
			         client.value( ghost::Ghost::which( ) ) == 1 && model.toggle( ghost ) &&
			         client.value( ghost::Ghost::which( ) ) == 0;
			passed = passed && !model.toggle( funnel ) && config.toggle( funnel );
			passed = passed && model.offers( rate ) == ( row_offer::places | row_offer::value_bind ) &&
			         model.offers( plain ) == ( row_offer::places | row_offer::toggle_bind | row_offer::hold_binds ) &&
			         model.toggle( plain ) && config.toggle( plain ) &&
			         model.offers( config.find( FeatureSettings::places_setting ) ) == 0;

			// the row shows its first place, then how many more.
			passed = passed && rows.set_places( mute, one_place( only_in::coop | only_in::orange, 1.0 ) ) &&
			         text_is( row_tag( model, mute ).c_str( ), "Coop \xC2\xB7 Orange: On" );
			passed = passed &&
			         rows.set_places( rate, { exception_t{ { only_in::challenge_mode, {} }, 60.0 },
			                                  exception_t{ { only_in::coop, {} }, 30.0 },
			                                  exception_t{ { only_in::practice, {} }, 20.0 } } ) &&
			         text_is( row_tag( model, rate ).c_str( ), "CM: 60 \xC2\xB7 +2" ) && rows.set_places( rate, { } ) &&
			         text_is( row_tag( model, rate ).c_str( ), "" );

			return passed;
		}

		// a row that isn't a feature's: its exceptions and holds change
		// what the config returns, never the saved value the screen shows.
		bool test_plain_rows( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = client.start_rows( );
			SettingsModel    model( config );
			model.set_row_state( member_callback< &FeatureSettings::row_state >, &rows );
			model.set_row_menu( member_callback< &FeatureSettings::row_menu >, &rows );
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro3" );

			// added after the context was known, as the features' settings are.
			const auto plain =
			    config.add( { "plain_switch", "client", "Interface", "A switch", "A setting that isn't a feature row.",
			                  setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			const auto rate =
			    config.add( { "plain_rate", "client", "Interface", "A number", "A number that isn't a feature row.",
			                  setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } );
			const auto keep =
			    config.add( { "demos_keep", "client", "Demos", "Demos to keep", "How many demos are kept.",
			                  setting_type_t::integer, 100.0, 0.0, 1000.0, nullptr } );
			rows.rows_added( );
			passed = passed && rows.set_places( plain, one_place( only_in::coop, 1.0 ) ) && !config.toggle( plain );

			// a click changes the row's own value only.
			passed = passed && model.toggle( plain ) && config.saved( plain ) == 1.0 && config.toggle( plain ) &&
			         model.toggle( plain ) && config.saved( plain ) == 0.0 && !config.toggle( plain );

			// a number on two maps; it steps its own value, the exception stays.
			passed = passed && config.set_integer( rate, 8 ) &&
			         rows.set_places( rate, one_place( only_in::anywhere, 3.0, { "sp_a1_intro3", "sp_a1_intro4" } ) ) &&
			         config.integer( rate ) == 3 && model.step( rate, 1 ) && config.saved( rate ) == 9.0 &&
			         config.integer( rate ) == 3 && !rows.hold( rate, hold_t::on );
			char note[ 160 ]{ };
			passed = passed && !rows.row_state( rate, note, sizeof( note ) ) &&
			         text_is( note, "2 maps here: 3" );

			// a hold wins over the exception until it is let go.
			rows.set_context( in_level( true, true, false, true, false ), "mp_coop_doors" );
			passed = passed && config.toggle( plain ) && config.integer( rate ) == 9 && rows.hold( plain, hold_t::off ) &&
			         !config.toggle( plain );
			rows.release_holds( );
			passed = passed && config.toggle( plain ) && config.overridden( plain );
			rows.set_context( in_level( false, false, false, false, false ), "sp_a2_bts6" );
			passed = passed && !config.toggle( plain ) && !config.overridden( plain ) && !config.overridden( rate );

			// the number of demos kept never reads as another: it would delete demos.
			passed = passed && model.offers( keep ) == 0 && !rows.set_places( keep, one_place( only_in::coop, 5.0 ) );

			return passed;
		}

		// a locked section's rows keep their place while held: no map's value comes or goes there,
		// the other rows follow, and letting go applies where the player is then and reports what changed.
		bool test_section_places_held( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = client.start_rows( );
			const auto       size   = config.add(
                { "test_size", "client", "Crosshair", "Size", "", setting_type_t::integer, 6.0, 0.0, 64.0, nullptr } );
			const auto scale = config.find( "feature_crosshair_pixels" );
			const auto ghost = config.find( "feature_pb_ghost" );
			rows.rows_added( );
			passed = passed && rows.set_places( size, one_place( only_in::anywhere, 18.0, { "sp_a1_wakeup" } ) ) &&
			         rows.set_places( scale, one_place( only_in::anywhere, 48.0, { "sp_a1_intro1" } ) ) &&
			         rows.set_places( ghost, one_place( only_in::anywhere, 1.0, { "sp_a1_wakeup" } ) );

			// holding needs a locked section.
			rows.set_context( in_level( false, false, false, false, false ), "sp_a1_intro1" );
			rows.hold_section_places( );
			passed = passed && !rows.section_places_held( ) && config.integer( size ) == 6 &&
			         client.value( CrosshairScale::which( ) ) == 48;

			// the attempt's transition: the Crosshair rows keep the first map's.
			rows.set_locked_section( "Crosshair", "locked" );
			rows.hold_section_places( );
			const auto menu   = rows.set_context( possible_conditions( { } ), "" );
			const auto wakeup = rows.set_context( in_level( false, false, false, false, false ), "sp_a1_wakeup" );
			passed            = passed && rows.section_places_held( ) && menu.empty( ) && wakeup.size( ) == 1 &&
			         wakeup[ 0 ].m_setting == ghost && client.value( ghost::Ghost::which( ) ) == 1 &&
			         config.integer( size ) == 6 && rows.acting( size ) == 6.0 && !rows.holding_here( size ) &&
			         client.value( CrosshairScale::which( ) ) == 48 && rows.acting( scale ) == 48.0 &&
			         rows.holding_here( scale ) && rows.holding_here( scale )->m_value == 48.0;

			// let go: Wakeup's size comes and the first map's scale goes.
			const auto released = rows.release_section_places( );

			passed = passed && !rows.section_places_held( ) && released.size( ) == 2 && config.integer( size ) == 18 &&
			         client.value( CrosshairScale::which( ) ) == 21 && rows.release_section_places( ).empty( );
			rows.set_locked_section( nullptr, nullptr );

			return passed;
		}

		// exceptions are saved with the settings and come back at the next start.
		bool test_places_saved( ) {
			TempFolder folder{ "row_places" };
			{
				RowsClient       client;
				Config&          config = client.config( );
				FeatureSettings& rows   = client.m_rows;

				if( !config.load( folder.path( ) ) || !client.start_rows( ) ||
				    !rows.set_places(
				        config.find( "feature_pb_ghost" ),
				        one_place( only_in::challenge_mode | only_in::practice, 1.0, { "sp_a1_intro3" } ) ) )
					return false;

				client.stop( );

				// the Client's save, at its next save point.
				config.save( );
			}

			// the next start: at the menu no map is loaded, so the row is its own.
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = config.load( folder.path( ) ) && client.start_rows( );
			const auto       ghost  = config.find( "feature_pb_ghost" );
			passed                  = passed && rows.places( ghost ).size( ) == 1 &&
			         rows.places( ghost )[ 0 ].m_place.m_maps == std::vector< std::string >{ "sp_a1_intro3" } &&
			         client.value( ghost::Ghost::which( ) ) == 0;
			rows.set_context( in_level( false, false, false, false, true ), "sp_a1_intro3" );
			passed = passed && client.value( ghost::Ghost::which( ) ) == 1;

			return passed;
		}

		// is the menu's entry at index labelled so?
		bool menu_label_is( const RowMenu& menu, std::size_t index, const char* label ) {
			return index < menu.*g_menu_count && text_is( ( menu.*g_menu_items )[ index ].m_label, label );
		}

		// what row 7 has: its offers, condition and binds, as the menu sets them.
		struct menu_row_t {
			std::uint32_t m_offers{ row_offer::conditions | row_offer::toggle_bind | row_offer::hold_binds };
			condition_t   m_condition{ only_in::anywhere };
			setting_id_t  m_bound_setting{ invalid_setting };
			std::uint32_t m_bound_kinds{ };
			int           m_binds{ };
		};

		std::uint32_t kind_bit( bind_kind_t kind ) {
			return 1u << static_cast< std::uint32_t >( kind );
		}

		// row 8 has only a toggle bind, any other row nothing.
		std::uint32_t menu_offers( void* context, setting_id_t setting ) {
			if( setting == 7 )
				return static_cast< menu_row_t* >( context )->m_offers;

			return setting == 8 ? row_offer::toggle_bind : 0u;
		}

		condition_t menu_condition( void* context, setting_id_t ) {
			return static_cast< menu_row_t* >( context )->m_condition;
		}

		bool menu_set_condition( void* context, setting_id_t, condition_t condition ) {
			static_cast< menu_row_t* >( context )->m_condition = condition;
			return true;
		}

		void menu_bind( void* context, setting_id_t setting, bind_kind_t kind ) {
			auto& row           = *static_cast< menu_row_t* >( context );
			row.m_bound_setting = setting;
			row.m_bound_kinds |= kind_bit( kind );
			++row.m_binds;
		}

		bool menu_bound( void* context, setting_id_t setting, bind_kind_t kind, char* keys, std::size_t size ) {
			const auto& row = *static_cast< menu_row_t* >( context );
			if( row.m_bound_setting != setting || !( row.m_bound_kinds & kind_bit( kind ) ) )
				return false;

			copy_text( keys, size, "F5" );
			return true;
		}

		bool menu_unbind( void* context, setting_id_t setting, bind_kind_t kind ) {
			auto& row = *static_cast< menu_row_t* >( context );
			if( row.m_bound_setting != setting || !( row.m_bound_kinds & kind_bit( kind ) ) )
				return false;

			row.m_bound_kinds &= ~kind_bit( kind );
			return true;
		}

		// a row menu source that records what the menu asks.
		RowMenu::source_t menu_source( menu_row_t& row ) {
			RowMenu::source_t source{ };
			source.m_context       = &row;
			source.m_offers        = menu_offers;
			source.m_condition     = menu_condition;
			source.m_set_condition = menu_set_condition;
			source.m_bind          = menu_bind;
			source.m_bound         = menu_bound;
			source.m_unbind        = menu_unbind;

			return source;
		}

		// a right press opens the menu, and conditions tick on and off in it.
		bool menu_conditions( RowMenu& menu, menu_row_t& row ) {
			const auto& items = menu.*g_menu_items;

			// a left press opens nothing; a right press opens: two headings,
			// Anywhere, seven places and three binds; Anywhere ticked and first.
			menu.press( 7, 0 );
			if( menu.showing( ) )
				return false;

			menu.press( 7, 1 );
			if( !( menu.showing( ) && menu.*g_menu_row == 7 && menu.*g_menu_count == 13 &&
			       menu_label_is( menu, 0, "Only in" ) && items[ 0 ].m_heading &&
			       menu_label_is( menu, 1, "Anywhere" ) && items[ 1 ].m_checked && menu.*g_menu_at == 1 &&
			       menu_label_is( menu, 3, "Coop" ) && menu_label_is( menu, 9, "Bind" ) &&
			       menu_label_is( menu, 10, "Toggle" ) && menu_label_is( menu, 12, "Off while held" ) &&
			       items[ 1 ].m_highlighted ) )
				return false;

			// Coop then Orange: both ticked, Anywhere not, the menu stays.
			menu.pick( 3 );
			menu.pick( 5 );
			if( !( menu.showing( ) && row.m_condition == ( only_in::coop | only_in::orange ) &&
			       items[ 3 ].m_checked && items[ 5 ].m_checked && !items[ 1 ].m_checked &&
			       menu.*g_menu_at == 5 ) )
				return false;

			menu.pick( 3 );
			if( row.m_condition != only_in::orange )
				return false;

			menu.pick( 1 );
			if( !( row.m_condition == only_in::anywhere && items[ 1 ].m_checked ) )
				return false;

			return true;
		}

		// the keys move through it, and Enter picks a bind.
		bool menu_keys( RowMenu& menu, menu_row_t& row ) {
			// the keys: Up stops at the first entry, Down skips the heading,
			// End goes to the last; a heading can't be hovered or picked.
			menu.captured( ui_key::home, -1, 0 );
			menu.captured( ui_key::up, -1, 0 );
			if( menu.*g_menu_at != 1 )
				return false;

			menu.hover( 8 );
			menu.captured( ui_key::down, -1, 0 );
			if( menu.*g_menu_at != 10 )
				return false;

			menu.hover( 9 );
			menu.pick( 9 );
			if( !( menu.*g_menu_at == 10 && menu.showing( ) ) )
				return false;

			menu.captured( ui_key::end, -1, 0 );
			if( menu.*g_menu_at != 12 )
				return false;

			// Enter picks the bind: the menu closes and the bind's page opens.
			menu.captured( ui_key::enter, -1, 0 );
			if( !( !menu.showing( ) && row.m_binds == 1 && row.m_bound_setting == 7 &&
			       row.m_bound_kinds == ( 1u << static_cast< std::uint32_t >( bind_kind_t::hold_off ) ) ) )
				return false;

			return true;
		}

		// a bound row offers to take its binds off.
		bool menu_removes( RowMenu& menu, menu_row_t& row ) {
			// the bound row offers to remove it in place: the key is named,
			// the menu stays open and the entry goes once it is removed.
			if( !( menu.open( 7 ) && menu.*g_menu_count == 14 && menu_label_is( menu, 12, "Off while held (F5)" ) &&
			       menu_label_is( menu, 13, "Remove: Off while held on F5" ) ) )
				return false;

			menu.pick( 13 );
			if( !( menu.showing( ) && menu.*g_menu_count == 13 && row.m_bound_kinds == 0 && menu.*g_menu_at == 1 ) )
				return false;

			// two binds: one can go, or both at once.
			row.m_bound_setting = 7;
			row.m_bound_kinds   = ( 1u << static_cast< std::uint32_t >( bind_kind_t::toggle ) ) |
			                    ( 1u << static_cast< std::uint32_t >( bind_kind_t::hold_on ) );
			if( !( menu.open( 7 ) && menu.*g_menu_count == 16 && menu_label_is( menu, 15, "Remove all binds" ) ) )
				return false;

			menu.pick( 15 );
			if( !( menu.showing( ) && menu.*g_menu_count == 13 && row.m_bound_kinds == 0 ) )
				return false;

			return true;
		}

		// it closes, and a row offers only what it has.
		bool menu_closes( RowMenu& menu, menu_row_t& row ) {
			// a press outside or Escape closes; the wheel does nothing.
			if( !menu.open( 7 ) )
				return false;

			menu.captured( 0, -1, 1 );
			if( !menu.showing( ) )
				return false;

			menu.captured( 0, 0, 0 );
			if( !( !menu.showing( ) && menu.open( 7 ) ) )
				return false;

			menu.captured( ui_key::escape, -1, 0 );
			if( menu.showing( ) )
				return false;

			// a plain row has only its toggle bind; a row without offers no menu.
			if( !( menu.open( 8 ) && menu.*g_menu_count == 2 && menu_label_is( menu, 0, "Bind" ) &&
			       menu_label_is( menu, 1, "Toggle" ) && menu.*g_menu_at == 1 ) )
				return false;

			menu.captured( ui_key::space, -1, 0 );
			if( !( row.m_binds == 2 && row.m_bound_setting == 8 &&
			       row.m_bound_kinds == ( 1u << static_cast< std::uint32_t >( bind_kind_t::toggle ) ) &&
			       !menu.open( 9 ) && !menu.showing( ) ) )
				return false;

			return true;
		}

		// a right press on another row moves the menu there once the open one has faded out.
		bool test_row_menu_moves( ) {
			menu_row_t row;
			RowMenu    menu;
			menu.set_source( menu_source( row ) );
			checks_t check;

			// it closes with its own entries, and the other row's come with the end of the fade.
			menu.press( 7, 1 );
			menu.press( 8, 1, 40.0f );
			menu.captured( 0, 1, 0 );
			check( !menu.showing( ) && menu.*g_menu_count == 13 );
			menu.faded( "opacity" );
			check( !menu.showing( ) );
			menu.faded( "display" );
			check( menu.*g_menu_row == 8 && menu.*g_menu_count == 2 );

			// the row whose menu is open, a row without one and a place without a row only close it.
			menu.press( 8, 1 );
			menu.faded( "display" );
			check( !menu.showing( ) );
			menu.open( 7 );
			menu.press( 9, 1 );
			menu.faded( "display" );
			check( !menu.showing( ) );
			menu.open( 7 );
			menu.captured( 0, 1, 0 );
			menu.faded( "display" );
			check( !menu.showing( ) );

			// a left press outside closes it, and closing the screen forgets the row it was going to.
			menu.open( 7 );
			menu.captured( 0, 0, 0 );
			check( !menu.showing( ) );
			menu.open( 7 );
			menu.press( 8, 1 );
			menu.close( );
			menu.faded( "display" );
			check( !menu.showing( ) );

			return check.m_passed;
		}

		// a row that only goes on the Favourites page: its menu is that one entry, under no heading.
		bool test_row_menu_only_favourites( ) {
			RowMenu::source_t source{ };
			source.m_offers = []( void*, setting_id_t ) { return std::uint32_t{ row_offer::add_favourite }; };
			RowMenu menu;
			menu.set_source( source );

			// nor does the page put a line of its own over the entries.
			const std::string page = read_text( fixture_path( "../src/ui/screens/settings/settings_row.rml" ) );

			return menu.open( 7 ) && menu.*g_menu_count == 1 && !( menu.*g_menu_items )[ 0 ].m_heading &&
			       menu_label_is( menu, 0, "Add to favourites" ) && !page.empty( ) &&
			       page.find( "row-menu-about" ) == std::string::npos;
		}

		// the menu: its entries, the keys, a condition picked and a bind.
		bool test_row_menu( ) {
			menu_row_t row;
			RowMenu    menu;
			menu.set_source( menu_source( row ) );

			return menu_conditions( menu, row ) && menu_keys( menu, row ) && menu_removes( menu, row ) &&
			       menu_closes( menu, row );
		}

		// the binds' commands, and telling them from other binds.
		bool test_bind_commands( ) {
			bind_kind_t kind{ };
			std::string setting;
			const bool  made =
			    setting_bind( bind_kind_t::toggle, "feature_hud" ) == "p2sr_toggle feature_hud" &&
			    setting_bind( bind_kind_t::hold_on, "feature_pb_ghost" ) == "+p2sr_hold feature_pb_ghost" &&
			    setting_bind( bind_kind_t::hold_off, "ghost.opacity" ) == "+p2sr_setting_off ghost.opacity";
			const bool parsed = parse_setting_bind( " +p2sr_setting_off  feature_hud ", kind, setting ) &&
			                    kind == bind_kind_t::hold_off && setting == "feature_hud" &&
			                    parse_setting_bind( "p2sr_toggle a.b_c", kind, setting ) &&
			                    kind == bind_kind_t::toggle && setting == "a.b_c" &&
			                    parse_setting_bind( "+p2sr_setting_on a", kind, setting ) &&
			                    kind == bind_kind_t::hold_on && setting == "a" &&
			                    !parse_setting_bind( "-p2sr_hold feature_hud", kind, setting ) &&
			                    !parse_setting_bind( "+p2sr_hold", kind, setting ) &&
			                    !parse_setting_bind( "+p2sr_hold a b", kind, setting ) &&
			                    !parse_setting_bind( "+p2sr_setting_onx a", kind, setting ) &&
			                    !parse_setting_bind( "+jump", kind, setting );

			return made && parsed && std::strcmp( bind_kind_label( bind_kind_t::hold_on ), "On while held" ) == 0;
		}

		// a number's binds: worded as a toggle row's, each kind's
		// command and back, and what a press and a release give the row.
		bool test_number_bind_kinds( ) {
			const value_pair_t pair{ "console_height", 40.0, 60.0 };
			bind_kind_t        kind{ };
			std::string        setting;
			if( !( std::strcmp( bind_kind_label( bind_kind_t::values ), "Toggle" ) == 0 &&
			       std::strcmp( bind_kind_label( bind_kind_t::hold_second ), "Second value while held" ) == 0 &&
			       std::strcmp( bind_kind_label( bind_kind_t::hold_first ), "First value while held" ) == 0 &&
			       number_bind( bind_kind_t::hold_first ) && !number_bind( bind_kind_t::hold_on ) ) )
				return false;

			if( !( setting_bind( bind_kind_t::hold_second, value_pair( pair ).c_str( ) ) ==
			           "+p2sr_setting_second console_height 40 60" &&
			       setting_bind( bind_kind_t::hold_first, value_pair( pair ).c_str( ) ) ==
			           "+p2sr_setting_first console_height 40 60" &&
			       parse_setting_bind( "+p2sr_setting_second console_height 40 60", kind, setting ) &&
			       kind == bind_kind_t::hold_second && setting == "console_height 40 60" &&
			       parse_setting_bind( "+p2sr_setting_first console_height 40 60", kind, setting ) &&
			       kind == bind_kind_t::hold_first &&
			       !parse_setting_bind( "+p2sr_setting_first console_height", kind, setting ) &&
			       !parse_setting_bind( "-p2sr_setting_second console_height 40 60", kind, setting ) ) )
				return false;

			// a bind saved before there were holds loads as the toggle.
			if( !( parse_setting_bind( "p2sr_setting_switch console_height 40 60", kind, setting ) &&
			       kind == bind_kind_t::values && setting == "console_height 40 60" ) )
				return false;

			// toggle: each press goes to the other value, a release does nothing.
			double value{ };
			if( !( press_value( bind_kind_t::values, pair, 40.0, true, value ) && value == 60.0 &&
			       press_value( bind_kind_t::values, pair, 60.0, true, value ) && value == 40.0 &&
			       !press_value( bind_kind_t::values, pair, 40.0, false, value ) ) )
				return false;

			// second while held: 60 down, 40 up, wherever the row was.
			if( !( press_value( bind_kind_t::hold_second, pair, 40.0, true, value ) && value == 60.0 &&
			       press_value( bind_kind_t::hold_second, pair, 60.0, false, value ) && value == 40.0 &&
			       press_value( bind_kind_t::hold_second, pair, 50.0, true, value ) && value == 60.0 ) )
				return false;

			// first while held: 40 down, 60 up.
			if( !( press_value( bind_kind_t::hold_first, pair, 60.0, true, value ) && value == 40.0 &&
			       press_value( bind_kind_t::hold_first, pair, 40.0, false, value ) && value == 60.0 ) )
				return false;

			if( press_value( bind_kind_t::hold_on, pair, 40.0, true, value ) )
				return false;

			// as the Keys & mouse page names them.
			return values_label( bind_kind_t::values, pair ) == "40 / 60" &&
			       values_label( bind_kind_t::hold_second, pair ) == "60 while held, else 40" &&
			       values_label( bind_kind_t::hold_first, pair ) == "40 while held, else 60";
		}

		// does the key's press or release leave the console height at expected?
		bool key_gives( SettingsScreen& screen, const Config& config, setting_id_t height, bind_kind_t kind,
		                bool pressed, double expected ) {
			return screen.press_value( kind, { "console_height", 40.0, 60.0 }, pressed ) &&
			       config.saved( height ) == expected;
		}

		// a Settings number row's keys: a toggle and both holds, down
		// and up, change the row as typing it does; a switch row takes none.
		bool test_number_row_keys( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = client.start_rows( );
			SettingsScreen   screen( config, client.ui( ) );
			screen.set_row_menu( member_callback< &FeatureSettings::row_menu >, &rows, { } );
			const auto height = config.add( { "console_height", "client", "Console", "Console height", "",
			                                  setting_type_t::integer, 45.0, 20.0, 90.0, nullptr } );
			// a value bind walks its values.
			passed = passed && key_gives( screen, config, height, bind_kind_t::values, true, 60.0 ) &&
			         key_gives( screen, config, height, bind_kind_t::values, false, 60.0 ) &&
			         key_gives( screen, config, height, bind_kind_t::values, true, 40.0 );
			passed = passed && key_gives( screen, config, height, bind_kind_t::hold_second, true, 60.0 ) &&
			         key_gives( screen, config, height, bind_kind_t::hold_second, false, 40.0 );
			passed = passed && key_gives( screen, config, height, bind_kind_t::hold_first, true, 40.0 ) &&
			         key_gives( screen, config, height, bind_kind_t::hold_first, false, 60.0 );
			passed = passed && !screen.press_value( bind_kind_t::hold_second, { "feature_pb_ghost", 0.0, 1.0 }, true ) &&
			         !screen.press_value( bind_kind_t::values, { "no_such_row", 0.0, 1.0 }, true );

			return passed;
		}

		// what the menu's place entries read and open.
		struct place_menu_row_t {
			FeatureSettings* m_rows;
			Config*          m_config;
			setting_id_t     m_edited{ invalid_setting };
			std::int32_t     m_index{ -2 };
		};

		std::uint32_t place_offers( void* context, setting_id_t setting ) {
			return static_cast< place_menu_row_t* >( context )->m_rows->offers( setting );
		}

		bool place_words_of( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			const auto& row = *static_cast< place_menu_row_t* >( context );

			return place_item( row.m_rows->places( setting ), *row.m_config->info( setting ), index, label, size );
		}

		void place_edit( void* context, setting_id_t setting, std::int32_t index ) {
			auto& row    = *static_cast< place_menu_row_t* >( context );
			row.m_edited = setting;
			row.m_index  = index;
		}

		// the menu lists each place, and a pick opens the editor on it.
		bool menu_lists_places( RowMenu& menu, place_menu_row_t& row, setting_id_t rate ) {
			// open it from the row.
			menu.press( static_cast< std::int32_t >( rate ), 1 );
			if( !( menu.showing( ) && menu_label_is( menu, 0, "By place" ) && ( menu.*g_menu_items )[ 0 ].m_heading &&
			       menu_label_is( menu, 1, "Challenge mode: 60" ) && menu_label_is( menu, 2, "Portal Gun: 30" ) &&
			       menu_label_is( menu, 3, "Add a place\xE2\x80\xA6" ) && menu_label_is( menu, 4, "Bind" ) ) )
				return false;

			menu.pick( 2 );
			if( !( !menu.showing( ) && row.m_edited == rate && row.m_index == 1 ) )
				return false;

			menu.press( static_cast< std::int32_t >( rate ), 1 );
			menu.pick( 3 );
			if( row.m_index != -1 )
				return false;

			return true;
		}

		// a full list offers no more.
		bool menu_full_list( RowMenu& menu, FeatureSettings& rows, setting_id_t rate ) {
			if( !rows.set_places( rate, std::vector< exception_t >(
			                                max_exceptions, exception_t{ { only_in::coop, {} }, 30.0 } ) ) )
				return false;

			menu.press( static_cast< std::int32_t >( rate ), 1 );
			if( !( menu_label_is( menu, max_exceptions, "Coop: 30" ) &&
			       menu_label_is( menu, max_exceptions + 1, "Bind" ) ) )
				return false;

			return true;
		}

		// a row's menu lists its places by name and value, then Add a place;
		// either opens the place editor.
		bool test_place_menu( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = client.start_rows( );
			const auto       rate   = config.find( "feature_partner_view_fps" );

			// a rate with its own value by place.
			passed = passed && rows.set_places( rate, { exception_t{ { only_in::challenge_mode, {} }, 60.0 },
			                                            exception_t{ { only_in::anywhere, { "sp_a1_intro3" } }, 30.0 } } );

			// the menu over the rows' places.
			place_menu_row_t  row{ &rows, &config };
			RowMenu::source_t source{ };
			source.m_context    = &row;
			source.m_offers     = place_offers;
			source.m_place      = place_words_of;
			source.m_edit_place = place_edit;
			RowMenu menu;
			menu.set_source( source );

			// its entries, then a full list.
			passed = passed && menu_lists_places( menu, row, rate ) && menu_full_list( menu, rows, rate );
			menu.close( );

			return passed;
		}

		// a switch's place: where it holds, its value and its maps.
		bool editor_switch_place( PlaceEditor& editor, FeatureSettings& rows, setting_id_t ghost ) {
			const auto&      lines = editor.*g_lines;
			const MapSearch& maps  = editor.*g_found_maps;

			// a new place for a switch starts on (the row is off), picked, and
			// is added once it names somewhere.
			bool passed = editor.open( ghost, -1 ) && editor.showing( ) && editor.*g_line_count == 1 &&
			              editor.*g_picked_line == 0 && lines[ 0 ].m_draft && lines[ 0 ].m_on &&
			              rows.places( ghost ).empty( );
			editor.flip( 4 );
			editor.flip( 1 );
			passed = passed && rows.places( ghost ).size( ) == 1 &&
			         rows.places( ghost )[ 0 ].m_place.m_where == ( only_in::coop | only_in::challenge_mode ) &&
			         !lines[ 0 ].m_draft;
			editor.toggle_value( 0 );
			passed = passed && rows.places( ghost )[ 0 ].m_value == 0.0;

			// maps from the search, by name; Any map clears them.
			editor.open_maps( );
			editor.search_maps( "portal gun" );

			// the search finds the one map; tick it.
			passed = passed && maps.count( ) == 1 && text_is( maps.rows( )[ 0 ].m_name, "Portal Gun" );
			if( passed )
				editor.toggle_map( static_cast< std::size_t >( maps.rows( )[ 0 ].m_index ) );

			// the place holds the map, and its box is ticked.
			passed = passed && rows.places( ghost )[ 0 ].m_place.m_maps == std::vector< std::string >{ "sp_a1_intro3" } &&
			         maps.rows( )[ 0 ].m_checked;
			editor.any_map( );
			passed = passed && rows.places( ghost )[ 0 ].m_place.m_maps.empty( );

			// a line that names nothing stays in the editor but not in the row's list.
			editor.flip( 1 );
			editor.flip( 4 );
			passed = passed && rows.places( ghost ).empty( ) && editor.*g_line_count == 1 && lines[ 0 ].m_draft;
			editor.close( );
			passed = passed && !editor.showing( ) && editor.*g_line_count == 0;

			return passed;
		}

		// a number's places: typed, stepped, reordered and picked.
		bool editor_number_places( PlaceEditor& editor, FeatureSettings& rows, setting_id_t rate ) {
			const auto& lines = editor.*g_lines;

			// a number starts at the row's value; typed and stepped as the row is.
			if( !( editor.open( rate, -1 ) && lines[ 0 ].m_draft ) )
				return false;

			editor.flip( 5 );
			editor.set_value( 0, "250" );
			editor.set_value( 0, "lots" );
			if( !( rows.places( rate ).size( ) == 1 && rows.places( rate )[ 0 ].m_value == 250.0 ) )
				return false;

			editor.step_value( 0, { 1.0 } );
			if( !( rows.places( rate )[ 0 ].m_value > 250.0 ) )
				return false;

			// the whole list shows: a second place added, then moved up before
			// the first; picking a line opens its place, again folds it.
			editor.add( );
			if( !( editor.*g_line_count == 2 && editor.*g_picked_line == 1 ) )
				return false;

			editor.flip( 6 );
			editor.move( 1, -1 );
			if( !( editor.*g_picked_line == 0 && rows.places( rate ).size( ) == 2 &&
			       rows.places( rate )[ 0 ].m_place.m_where == only_in::practice && lines[ 0 ].m_first &&
			       lines[ 1 ].m_last && text_is( lines[ 1 ].m_place, "Full game" ) ) )
				return false;

			editor.pick( 1 );
			if( editor.*g_picked_line != 1 )
				return false;

			editor.pick( 1 );
			if( editor.*g_picked_line != -1 )
				return false;

			return true;
		}

		// opening on one place, removing it, and what opens nothing.
		bool editor_open_and_remove( PlaceEditor& editor, FeatureSettings& rows, setting_id_t rate ) {
			// opened from the menu on one place: the whole list, that one picked.
			bool passed = editor.open( rate, 1 ) && editor.*g_line_count == 2 && editor.*g_picked_line == 1;

			// Remove takes a line out; the editor stays open.
			editor.remove( 0 );
			passed = passed && editor.showing( ) && editor.*g_line_count == 1 && editor.*g_picked_line == 0 &&
			         rows.places( rate ).size( ) == 1 && rows.places( rate )[ 0 ].m_place.m_where == only_in::fullgame;

			// an index past the list, or a row with no value to set, opens nothing.
			passed = passed && !editor.open( rate, 5 ) && !editor.open( invalid_setting, -1 );

			return passed;
		}

		// the place editor: the row's whole list, each line's where, maps and
		// value going into the row's list as they change.
		bool test_place_editor( ) {
			RowsClient       client;
			Config&          config = client.config( );
			FeatureSettings& rows   = client.m_rows;
			bool             passed = client.start_rows( );
			const auto       ghost  = config.find( "feature_pb_ghost" );
			const auto       rate   = config.find( "feature_partner_view_fps" );
			passed                  = passed && config.set_integer( rate, 500 );
			PlaceEditor           editor( config );
			PlaceEditor::source_t source{ };
			source.m_context = &rows;
			source.m_places  = []( void* context, setting_id_t setting ) {
                return static_cast< FeatureSettings* >( context )->places( setting );
			};

			// the editor saves places back to the rows.
			source.m_set_places = []( void* context, setting_id_t setting,
			                          const std::vector< exception_t >& exceptions ) {
				return static_cast< FeatureSettings* >( context )->set_places( setting, exceptions );
			};

			editor.set_source( source );

			// each kind of line in turn.
			passed = passed && editor_switch_place( editor, rows, ghost ) && editor_number_places( editor, rows, rate ) &&
			         editor_open_and_remove( editor, rows, rate );

			return passed;
		}

		// Key & conditions has no button: a right press on a row opens
		// its menu, a left one doesn't, and a row without one gets none.
		bool test_row_right_click( ) {
			RowsClient        client;
			Config&           config = client.config( );
			FeatureSettings&  rows   = client.m_rows;
			bool              passed = client.start_rows( );
			SettingsScreen    screen( config, client.ui( ) );
			RowMenu::source_t source{ };
			source.m_offers = []( void* context, setting_id_t setting ) {
				return static_cast< FeatureSettings* >( context )->offers( setting );
			};

			// the screen's row menu, offering what the rows offer.
			source.m_context = &rows;
			screen.set_row_menu( member_callback< &FeatureSettings::row_menu >, &rows, source );
			const auto ghost = config.find( "feature_pb_ghost" );
			const auto plain = config.find( FeatureSettings::places_setting );

			// a left press opens nothing, nor does a row without a menu; a right press opens it.
			screen.press_row( ghost, 0 );
			passed = passed && !screen.menu( ).showing( );
			screen.press_row( plain, 1 );
			passed = passed && !screen.menu( ).showing( );
			screen.press_row( ghost, 1 );
			passed = passed && screen.menu( ).showing( ) && screen.menu( ).*g_menu_row == static_cast< std::int32_t >( ghost ) &&
			         screen.menu( ).*g_menu_count > 0;

			return passed;
		}

		// the command and back, and the switch between the two values.
		bool value_bind_command( ) {
			bind_kind_t  kind{ };
			std::string  setting;
			value_pair_t pair{ };
			if( !( setting_bind( bind_kind_t::values, value_pair( { "cl_fov", 90.0, 110.5 } ).c_str( ) ) ==
			           "p2sr_setting_switch cl_fov 90 110.5" &&
			       parse_setting_bind( "p2sr_setting_switch  cl_fov 90  110.5 ", kind, setting ) &&
			       kind == bind_kind_t::values && setting == "cl_fov 90 110.5" &&
			       parse_value_pair( setting, pair ) && pair.m_name == "cl_fov" && pair.m_first == 90.0 &&
			       pair.m_second == 110.5 && !parse_setting_bind( "p2sr_setting_switch cl_fov 90", kind, setting ) &&
			       !parse_setting_bind( "p2sr_setting_switch cl_fov 90 x", kind, setting ) &&
			       !parse_setting_bind( "p2sr_setting_switch cl_fov 90 100 110", kind, setting ) ) )
				return false;

			// from one to the other and back; from anywhere else, to the further.
			if( !( other_value( pair, 90.0 ) == 110.5 && other_value( pair, 110.5 ) == 90.0 &&
			       other_value( pair, 60.0 ) == 110.5 ) )
				return false;

			return true;
		}

		bool take_command( void* context, const char* command ) {
			*static_cast< std::string* >( context ) = command;
			return true;
		}

		// the bar takes two values in range, and what the key does with them.
		bool value_bind_bar( ) {
			// what each bind kind takes.
			std::string taken;
			ValueBind   bar;
			bar.set_capture( take_command, &taken );

			// one value isn't enough, and neither is one out of the range.
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true } );
			bar.choose_key( );
			bool passed = bar.showing( ) && taken.empty( );
			bar.set( 1, "200" );
			bar.choose_key( );
			passed = passed && bar.showing( ) && taken.empty( );
			bar.set( 1, "110" );
			bar.choose_key( );
			passed = passed && !bar.showing( ) && taken == "p2sr_setting_switch cl_fov 90 110";

			// what the key does: picked in the bar, or where the row's menu
			// opened it; a kind that isn't a number's is the toggle.
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true } );
			bar.pick( 1 );
			bar.set( 1, "110" );
			bar.choose_key( );
			passed = passed && taken == "+p2sr_setting_second cl_fov 90 110";
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true }, bind_kind_t::hold_first );
			bar.pick( 7 );
			bar.set( 1, "110" );
			bar.choose_key( );
			passed = passed && taken == "+p2sr_setting_first cl_fov 90 110";
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true }, bind_kind_t::hold_on );
			passed = passed && bar.*g_bind_kind == bind_kind_t::values;
			bar.close( );

			// closed, it takes nothing.
			taken.clear( );
			bar.open( { "cl_fov", "Field of view", 45.0, 140.0, 90.0, true } );
			bar.close( );
			bar.set( 1, "110" );
			bar.choose_key( );

			passed = passed && taken.empty( );

			return passed;
		}

		// a key's two values: the command and back, the switch between
		// them, and the bar that takes them.
		bool test_value_binds( ) {
			return value_bind_command( ) && value_bind_bar( );
		}

		constexpr test_t tests[]{
		    { "settings row toggle bind", test_toggle_bind },
		    { "settings tool rows", test_tool_rows },
		    { "settings tool note", test_tool_note },
		    { "settings practice-only rows", test_practice_only_rows },
		    { "settings row need", test_row_need },
		    { "settings row plain rows", test_plain_rows },
		    { "settings section places held", test_section_places_held },
		    { "settings row places saved", test_places_saved },
		    { "settings row menu", test_row_menu },
		    { "settings row menu moves", test_row_menu_moves },
		    { "settings row menu only favourites", test_row_menu_only_favourites },
		    { "settings row menu lists places", test_place_menu },
		    { "settings place editor", test_place_editor },
		    { "settings row bind commands", test_bind_commands },
		    { "settings row value binds", test_value_binds },
		    { "settings number bind kinds", test_number_bind_kinds },
		    { "settings number row keys", test_number_row_keys },
		    { "settings row right click", test_row_right_click },
		};
	}

	const add_tests_t add{ tests };
}
