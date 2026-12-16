#include "client.h"

#include "console.h"

#include <cstring>
#include <string>

// load rules (#1245): the rules themselves (features/load_rules), applied
// once each load is over, and again when the mode changes in a level; what they set goes back at the next load no rule fits, and
// when the game closes. The Load rules page in Settings, and p2sr_load_rule for
// development and the game test.
namespace p2sr {
	namespace {
		using load_rules::row_rule_t;

		// what the run rules let a load change: a practice_only feature's
		// row (or a setting it owns) only in Practice mode, a row that
		// affects gameplay (#1059) only where a condition may change it.
		row_rule_t row_rule( void*, const load_rules::step_t& step ) {
			if( step.m_kind != custom_actions::step_kind_t::setting )
				return row_rule_t::free;
			const char* name = step.m_row.c_str( );
			if( settings::FeatureSettings::gameplay_row( name ) )
				return row_rule_t::gameplay;

			feature_t owner = settings::FeatureSettings::owner_of( name );
			for( std::size_t index = 0; owner == feature_t::count && index < feature_count; ++index ) {
				if( std::strncmp( name, "feature_", 8 ) == 0 && std::strcmp( name + 8, feature_info( static_cast< feature_t >( index ) ).m_name ) == 0 )
					owner = static_cast< feature_t >( index );
			}

			return owner != feature_t::count && feature_info( owner ).m_run_status == run_status_t::practice_only ? row_rule_t::practice_only : row_rule_t::free;
		}
	}

	void Client::load_rules_frame( void* context, const frame_event_t& event ) {
		auto& client = *static_cast< Client* >( context );
		if( event.m_state->m_loading ) {
			client.m_load_rules_frames = 0;
			return;
		}
		if( ++client.m_load_rules_frames < load_rules_settle_frames )
			return;

		client.m_events.remove_listener< frame_event_t >( &load_rules_frame, &client );
		const char*       map = event.m_state->m_map;
		const std::size_t set = client.m_load_rules.load( client.current_load( map, true ) );
		if( set )
			console_detail( "[p2sr] load rules: %zu set on %s\n", set, map );
	}

	void Client::install_load_rules( ) {
		load_rules::targets_t targets;
		targets.m_context = this;
		targets.m_read    = []( void* context, const load_rules::step_t& step, std::string& value ) {
            auto& client = *static_cast< Client* >( context );
            return custom_actions::read_step( client.m_config, client.m_game_options.model( ), step, value );
		};
		targets.m_write = []( void* context, const load_rules::step_t& step, const char* value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::write_step( client.m_config, client.m_settings.model( ), client.m_game_options.model( ), step, value );
		};
		targets.m_store = []( void* context, const load_rules::step_t& step, const char* value ) {
			Config&    config = static_cast< Client* >( context )->m_config;
			const bool stored = sar_import::store_row( config, step, value );
			if( stored )
				config.save( );
			return stored;
		};
		targets.m_row_rule = &row_rule;
		m_load_rules.set_targets( targets );
		require( m_load_rules.install( m_config ), "load rules: the config refused their settings" );

		// a few frames after the level start: the load is over and what it
		// did to the options is undone (load_uncap gives fps_max back with a
		// console command, which runs a frame later), so nothing a load does
		// is read as the value to put back; who plays which colour is known.
		// The frame listener is there only for those frames.
		require( m_events.add_listener< level_start_event_t >(
		             []( void* context, const level_start_event_t& ) {
			             auto& client               = *static_cast< Client* >( context );
			             client.m_load_rules_frames = 0;
			             client.m_events.add_listener< frame_event_t >( &load_rules_frame, &client );
		             },
		             this ) &&
		             m_events.add_listener< level_end_event_t >(
		                 []( void* context, const level_end_event_t& ) {
			                 auto& client = *static_cast< Client* >( context );
			                 client.m_events.remove_listener< frame_event_t >( &load_rules_frame, &client );
			                 client.m_load_rules.unload( );
		                 },
		                 this ) &&
		             m_events.add_listener< mode_changed_event_t >(
		                 []( void* context, const mode_changed_event_t& ) {
			                 auto&       client = *static_cast< Client* >( context );
			                 const char* map    = client.m_game_state.m_loading ? "" : client.m_game_state.m_map;
			                 if( map[ 0 ] )
				                 client.m_load_rules.reload( client.current_load( map, true ) );
		                 },
		                 this ) &&
		             m_events.add_listener< client_shutdown_event_t >(
		                 []( void* context, const client_shutdown_event_t& ) {
			                 // while the game still writes its config.
			                 static_cast< Client* >( context )->m_load_rules.restore_all( );
		                 },
		                 this ),
		         "load rules: no room for the listeners they act at" );
	}

	void Client::install_load_rules_page( ) {
		load_rules::page_sources_t page{ };
		page.m_ui       = &m_ui;
		page.m_settings = &m_settings;
		page.m_rules    = &m_load_rules;
		page.m_context  = this;
		page.m_rows     = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            client.m_game_options.model( ).refresh( );
            return custom_actions::step_rows( client.m_config, client.m_game_options.model( ) );
		};
		page.m_row_rule = &row_rule;
		page.m_run_mode = []( void* context ) {
			return static_cast< const Client* >( context )->m_mode == run_mode_t::run;
		};
		require( m_load_rules_page.install( page ), "the Load rules page couldn't start: the UI refused its document or data" );
	}

	// p2sr_load_rule list | clear | add <map|*> <setting|option> <row> <value>:
	// the rules from the console, for development and the game test
	// (tests/game/load_rules.ps1); players use Settings > Load rules.
	void Client::load_rule_command( const sdk::CCommand& command ) {
		const std::string verb = command.ArgC( ) > 1 ? command.Arg( 1 ) : "list";
		if( verb == "add" && command.ArgC( ) == 6 ) {
			load_rules::rule_t rule;
			if( std::strcmp( command.Arg( 2 ), "*" ) != 0 )
				rule.m_maps.push_back( command.Arg( 2 ) );
			rule.m_step.m_kind     = std::strcmp( command.Arg( 3 ), "option" ) == 0 ? custom_actions::step_kind_t::option : custom_actions::step_kind_t::setting;
			rule.m_step.m_row      = command.Arg( 4 );
			rule.m_step.m_value    = command.Arg( 5 );
			const std::uint32_t id = m_load_rules.add( rule );
			if( id )
				console_print( "[p2sr] load rules: added rule %u\n", id );
			else
				console_print( "[p2sr] load rules: the list is full or the rule names no row\n" );
			return;
		}
		if( verb == "clear" ) {
			while( !m_load_rules.rules( ).empty( ) )
				m_load_rules.erase( m_load_rules.rules( ).front( ).m_id );
			console_print( "[p2sr] load rules: cleared\n" );
			return;
		}
		if( verb != "list" ) {
			console_print( "[p2sr] load rules: p2sr_load_rule list | clear | add <map|*> <setting|option> <row> <value>\n" );
			return;
		}

		for( const load_rules::rule_t& rule : m_load_rules.rules( ) ) {
			std::string maps;
			for( const std::string& map : rule.m_maps )
				maps += ( maps.empty( ) ? "" : "," ) + map;
			console_print( "[p2sr] load rules: %u %s %s=%s only_in=%s category=%s\n", rule.m_id, maps.empty( ) ? "*" : maps.c_str( ), rule.m_step.m_row.c_str( ), rule.m_step.m_value.c_str( ),
			               settings::condition_words( rule.m_where ).c_str( ), rule.m_category.empty( ) ? "*" : rule.m_category.c_str( ) );
		}
		for( const load_rules::step_t& held : m_load_rules.held( ) )
			console_print( "[p2sr] load rules: holding %s, back to %s\n", held.m_row.c_str( ), held.m_value.c_str( ) );
	}
}
