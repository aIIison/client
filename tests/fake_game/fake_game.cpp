#include "fake_game.h"

#include "../private_member.h"
#include "bridge/engine_bridge.h"
#include "cfg_text.h"
#include "fake_recorder.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

// every function of EngineBridge that talks to the game, for a program that links this file in place of the real ones
// (p2sr_game_lib). an answer comes from the test's FakeGame; the ones no test has asked for yet say that no game is there.
// the blocks are the real bridge's files.
namespace p2sr::tests {
	namespace {
		std::vector< FakeGame* > games;

		// what a command that the client sends now comes from.
		command_asker_t CommandWatch::* g_asker{ };

		// bind "F" "+jump", or unbind "F".
		void run_bind( std::map< std::int32_t, std::string >& keys, const std::string& line ) {
			for( const cfg_command_t& command : split_cfg( line ) ) {
				const std::vector< std::string >& words = command.m_words;

				if( words.size( ) == 3 && words[ 0 ] == "bind" )
					keys[ settings::key_named( words[ 1 ].c_str( ) ) ] = words[ 2 ];
				else if( words.size( ) == 2 && words[ 0 ] == "unbind" )
					keys.erase( settings::key_named( words[ 1 ].c_str( ) ) );
			}
		}
	}

	template struct private_member_t< g_asker, &CommandWatch::m_source >;

	FakeGame::~FakeGame( ) {
		games.erase( std::remove( games.begin( ), games.end( ), this ), games.end( ) );
	}

	FakeGame::FakeGame( EngineBridge& bridge, game_state_t& state ) : m_state{ state }, m_bridge{ bridge } {
		games.push_back( this );
	}

	FakeGame* FakeGame::of( const EngineBridge& bridge ) noexcept {
		for( FakeGame* const game : games ) {
			if( &game->m_bridge == &bridge )
				return game;
		}

		return nullptr;
	}

	void FakeGame::enter( const char* map ) {
		leave( );
		copy_text( m_state.m_map, map );
	}

	void FakeGame::leave( ) {
		m_state = { };
	}

	void FakeGame::run_commands( ) {
		// what hears of a variable may send new lines: they wait for the next time.
		for( const std::string& line : std::exchange( m_commands, { } ) )
			run_line( line );
	}

	void FakeGame::run_line( const std::string& line ) {
		run_bind( m_keys, line );

		const std::size_t space = line.find( ' ' );
		const std::string name  = line.substr( 0, space );
		if( space == std::string::npos || m_variables.count( name ) == 0 )
			return;

		std::string value = line.substr( space + 1 );
		value.erase( std::remove( value.begin( ), value.end( ), '"' ), value.end( ) );
		set_variable( name.c_str( ), value.c_str( ) );
	}

	const sdk::ConVar* FakeGame::variable( const char* name ) {
		// as the engine finds one: without case.
		const auto found = std::find_if( m_variables.begin( ), m_variables.end( ), [ & ]( const auto& variable ) {
			return equal_without_case( variable.first, name );
		} );

		if( found == m_variables.end( ) )
			return nullptr;

		const sdk::ConVar empty{ { found->first.c_str( ), "", 0 }, nullptr, nullptr, "", nullptr, 0, 0.0f, 0 };
		sdk::ConVar&      variable = m_engine_variables.emplace( found->first, empty ).first->second;

		// it has the text that the test or the console set last.
		std::string& text       = found->second;
		variable.m_pszString    = text.data( );
		variable.m_StringLength = static_cast< int >( text.size( ) ) + 1;
		variable.m_fValue       = std::strtof( text.c_str( ), nullptr );
		variable.m_nValue       = std::atoi( text.c_str( ) );

		const auto initial         = m_defaults.find( found->first );
		variable.m_pszDefaultValue = initial == m_defaults.end( ) ? text.c_str( ) : initial->second.c_str( );

		return &variable;
	}

	void FakeGame::set_variable( const char* name, const char* value ) {
		m_variables[ name ]            = value;
		const sdk::ConVar* const found = variable( name );

		if( m_variable_listener )
			m_variable_listener( m_variable_context, found );
	}
}

namespace p2sr {
	using tests::FakeGame;
	using tests::FakeRecorder;

	namespace {
		// what records in this bridge's game; null when nothing can.
		FakeRecorder* recorder_of( const EngineBridge& bridge ) noexcept {
			const FakeGame* const game = FakeGame::of( bridge );
			return game ? game->m_recorder : nullptr;
		}
	}

	namespace {
		// the player in that slot, null while nobody is there.
		player_state_t* fake_player( const EngineBridge& bridge, std::int32_t slot ) noexcept {
			FakeGame* const game = FakeGame::of( bridge );
			if( !game || slot < 0 || slot > 1 || !game->m_players[ slot ].m_known )
				return nullptr;

			return &game->m_players[ slot ];
		}

		// a coop line that reached the partner's client.
		bool send_coop_line( const EngineBridge& bridge, coop_role_t sender, const char* line ) {
			FakeGame* const game = FakeGame::of( bridge );
			if( !game || game->m_state.m_coop_role != sender || game->m_partner != coop_partner_t::p2sr || !coop_line_safe( line ) )
				return false;

			game->m_coop_lines.emplace_back( line );
			return true;
		}
	}

	// -- its start and end: engine_bridge.cpp, bridge_install.cpp, bridge_report.cpp --

	EngineBridge* EngineBridge::m_instance{ };

	EngineBridge::~EngineBridge( ) {
		remove( );
	}

	// one at a time, as the real one: the development commands act on it. no game comes, so nothing of it is ever heard;
	// a mode change is the client's own.
	bool EngineBridge::install( Events& events, game_state_t& state, status_fn_t, void* ) {
		if( m_instance )
			return m_instance == this;

		m_instance   = this;
		m_events     = &events;
		m_game_state = &state;

		for( std::size_t index = 0; index < event_count; ++index ) {
			if( static_cast< event_t >( index ) != event_t::mode_changed )
				events.set_available( static_cast< event_t >( index ), false );
		}

		return true;
	}

	void EngineBridge::remove( ) {
		if( m_instance == this )
			m_instance = nullptr;
	}

	void EngineBridge::print_status( print_fn_t, void* ) const {
	}

	void EngineBridge::report( Report& ) const {
	}

	void EngineBridge::set_frame_trace( FrameMetrics*, trace_fn_t, void* ) noexcept {
	}

	void EngineBridge::set_frame_recorded( void ( * )( ) ) noexcept {
	}

	std::int32_t EngineBridge::current_tick( ) const noexcept {
		return 0;
	}

	float EngineBridge::seconds_taken( ) const noexcept {
		return 0.0f;
	}

	sdk::CBasePlayer* EngineBridge::player_entity( std::int32_t ) const noexcept {
		return nullptr;
	}

	std::uint64_t EngineBridge::steam_account_id( ) const noexcept {
		return 0;
	}

	std::uint64_t EngineBridge::local_steam_id( ) const noexcept {
		return 0;
	}

	bool EngineBridge::start_challenge_mode( const char* ) {
		return false;
	}

	bool EngineBridge::play_ui_sound( const char*, float ) {
		return false;
	}

	std::size_t EngineBridge::release_buttons( ) {
		return 0;
	}

	bool EngineBridge::server_plugin( std::uintptr_t ) noexcept {
		return false;
	}

	bool EngineBridge::server_plugins_loaded( ) const {
		const FakeGame* const game = FakeGame::of( *this );
		return game && game->m_server_plugins;
	}

	const char* EngineBridge::key_binding( std::int32_t code ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return nullptr;

		const auto key = game->m_keys.find( code );
		return key == game->m_keys.end( ) ? nullptr : key->second.c_str( );
	}

	const char* EngineBridge::alias_value( std::string_view name ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return nullptr;

		const auto alias = game->m_aliases.find( name );
		return alias == game->m_aliases.end( ) ? nullptr : alias->second.c_str( );
	}

	bool EngineBridge::video_mode( std::int32_t& width, std::int32_t& height, bool& windowed,
	                               bool& borderless ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_video_mode )
			return false;

		width      = game->m_video_mode->m_width;
		height     = game->m_video_mode->m_height;
		windowed   = game->m_video_mode->m_windowed;
		borderless = game->m_video_mode->m_borderless;

		return true;
	}

	bool EngineBridge::console_visible( ) const noexcept {
		return false;
	}

	// -- the console: bridge_console.cpp --

	sdk::ICvar* EngineBridge::cvar( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_cvar : nullptr;
	}

	bool EngineBridge::run_command( const char* command ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_takes_commands )
			return false;

		CommandWatch::asked( command );
		game->m_commands.emplace_back( command );
		game->m_asker = command_watch( ).*tests::g_asker;

		if( game->m_runs_at_once )
			game->run_line( command );

		return true;
	}

	bool EngineBridge::add_command( const char*, const char*, ConsoleCommandRegistry::callback_fn_t,
	                                ConsoleCommandRegistry::completion_fn_t, int ) {
		return false;
	}

	bool EngineBridge::add_word_command( const char*, const char*, const char*, ConsoleCommandRegistry::callback_fn_t ) {
		return false;
	}

	bool EngineBridge::add_old_command( const char*, const char*, ConsoleCommandRegistry::callback_fn_t ) {
		return false;
	}

	const sdk::ConVar* EngineBridge::find_variable( const char* name ) const {
		FakeGame* const game = FakeGame::of( *this );
		return game ? game->variable( name ) : nullptr;
	}

	const char* EngineBridge::console_variable( const char* name ) const {
		const sdk::ConVar* const variable = find_variable( name );
		return variable ? variable->GetString( ) : nullptr;
	}

	bool EngineBridge::keep_from_detail_levels( const char* ) {
		return false;
	}

	void EngineBridge::set_variable_listener( variable_fn_t listener, void* context ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return;

		game->m_variable_listener = listener;
		game->m_variable_context  = context;
	}

	bool EngineBridge::clear_cheats_flagged( ) {
		return false;
	}

	ConsoleLog* EngineBridge::console_log( ) noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_log : nullptr;
	}

	void EngineBridge::set_console_filter( std::vector< console_rule_t > ) {
	}

	bool EngineBridge::visit_console_commands( console_command_visit_fn_t visit, void* context ) const {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		for( const tests::console_entry_t& entry : game->m_entries )
			visit( context, entry.m_name, entry.m_help, entry.m_flags );

		return true;
	}

	bool EngineBridge::visit_command_arguments( const char* line, console_argument_visit_fn_t visit,
	                                            void* context ) const {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		// does the command have a completion of its own?
		const std::string command{ line, std::string_view{ line }.find( ' ' ) + 1 };
		bool              completes{ };

		for( const std::string& whole : game->m_argument_lines ) {
			completes = completes || starts_without_case( whole.c_str( ), command.c_str( ) );

			if( starts_without_case( whole.c_str( ), line ) )
				visit( context, whole.c_str( ) );
		}

		return completes;
	}

	// -- demos, files and savestates: bridge_demos.cpp --

	bool EngineBridge::start_recording( const char* name ) {
		FakeRecorder* const recorder = recorder_of( *this );
		return recorder && recorder->start( name );
	}

	void EngineBridge::stop_recording( ) {
		if( FakeRecorder* const recorder = recorder_of( *this ) )
			recorder->stop( );
	}

	bool EngineBridge::recording( ) const noexcept {
		const FakeRecorder* const recorder = recorder_of( *this );
		return recorder && recorder->m_recording;
	}

	bool EngineBridge::play_demo( const char* path ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game || game->m_demo_problem )
			return false;

		game->m_played.emplace_back( path );
		return true;
	}

	DemoPlayer* EngineBridge::demo_player( ) noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_demo_player : nullptr;
	}

	std::uint32_t EngineBridge::demo_ends( ) noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_demo_ends : 0;
	}

	const char* EngineBridge::demo_problem( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_demo_problem : nullptr;
	}

	bool EngineBridge::demo_takes_data( ) const {
		const FakeRecorder* const recorder = recorder_of( *this );
		return recorder && recorder->takes_data( );
	}

	bool EngineBridge::write_demo_data( const void* data, std::size_t size ) {
		FakeRecorder* const recorder = recorder_of( *this );
		return recorder && recorder->write( data, size );
	}

	bool EngineBridge::visit_demo_variables( DemoRecorderData::variable_fn_t visit, void* context ) const {
		const FakeRecorder* const recorder = recorder_of( *this );
		return recorder && recorder->visit_variables( visit, context );
	}

	void EngineBridge::set_demo_variable_listener( DemoRecorderData::variable_fn_t listener, void* context ) {
		FakeRecorder* const recorder = recorder_of( *this );
		if( !recorder )
			return;

		recorder->m_listener         = listener;
		recorder->m_listener_context = context;
	}

	void EngineBridge::set_demo_file_listener( const DemoRecorderData::file_listener_t& listener ) noexcept {
		if( FakeRecorder* const recorder = recorder_of( *this ) )
			recorder->m_files = listener;
	}

	bool EngineBridge::allow_writes_to( const char* ) {
		return false;
	}

	bool EngineBridge::redirect_saves( const char* ) {
		return false;
	}

	AssetMounts* EngineBridge::asset_mounts( ) {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_asset_mounts : nullptr;
	}

	bool EngineBridge::instant_savestates( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game && game->m_has_savestates;
	}

	bool EngineBridge::request_savestate( savestate_op_t operation, std::size_t slot, savestate_done_fn_t done,
	                                      void* context ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_has_savestates || game->m_savestate )
			return false;

		game->m_savestate = { operation, slot, done, context };
		return true;
	}

	void EngineBridge::drop_savestate( const char* why ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_savestate )
			return;

		const FakeGame::savestate_request_t dropped = *game->m_savestate;
		game->m_savestate.reset( );
		dropped.m_done( dropped.m_context, { dropped.m_op, dropped.m_slot, false, 0.0, 0, why } );
	}

	bool EngineBridge::request_restart( std::size_t, savestate_done_fn_t, void* ) {
		return false;
	}

	bool EngineBridge::savestate_saved( std::size_t ) const noexcept {
		return false;
	}

	const char* EngineBridge::instant_savestates_problem( ) const noexcept {
		return m_savestates.problem( );
	}

	// -- its parts, which are the real ones: bridge_parts.cpp --

	SearchPaths& EngineBridge::search_paths( ) {
		return m_search_paths;
	}

	bool EngineBridge::mounted_content( mounted_content_t& content ) const {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_mounted )
			return false;

		content = *game->m_mounted;
		return true;
	}

	StartHold& EngineBridge::start_hold( ) noexcept {
		return m_start_hold;
	}

	DebugCommands& EngineBridge::debug( ) noexcept {
		return m_debug;
	}

	Rush& EngineBridge::rush( ) noexcept {
		return m_rush;
	}

	KeyReleases& EngineBridge::key_releases( ) noexcept {
		return m_key_releases;
	}

	Captions& EngineBridge::captions( ) noexcept {
		return m_captions;
	}

	ScriptCompiler& EngineBridge::script_compiler( ) noexcept {
		return m_script_compiler;
	}

	GameplayWatch& EngineBridge::gameplay( ) noexcept {
		return m_gameplay;
	}

	CommandWatch& EngineBridge::command_watch( ) noexcept {
		return m_command_watch;
	}

	GameConfig& EngineBridge::game_config( ) noexcept {
		return m_game_config;
	}

	WorldDraw& EngineBridge::world_draw( ) noexcept {
		return m_world_draw;
	}

	mods::ModConsole& EngineBridge::mod_console( ) noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( game && game->m_mod_console )
			return *game->m_mod_console;

		return m_mod_console;
	}

	// -- what the client gives it, for the drawing and the game's config: bridge_parts.cpp --

	void EngineBridge::set_screen_lines( ScreenLines* ) noexcept {
	}

	void EngineBridge::set_scene_draw( SceneDepth::draw_fn_t, void* ) noexcept {
	}

	void EngineBridge::set_scene_backdrop( ModelBackdrop* ) noexcept {
	}

	void EngineBridge::set_kept_variables( std::vector< const char* > ) {
	}

	void EngineBridge::keep_config_out_of_cloud( ) noexcept {
	}

	// -- the level and its run: bridge_server.cpp, bridge_entities.cpp --

	std::uint32_t EngineBridge::idle_ticks( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_idle_ticks : 0;
	}

	const char* EngineBridge::level_began( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_level_began : "unknown";
	}

	bool EngineBridge::level_from_save( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return !game || game->m_from_save;
	}

	bool EngineBridge::fresh_level( ) const noexcept {
		return false;
	}

	void EngineBridge::set_run_start( std::int32_t tick ) noexcept {
		m_run_start.want( tick );
	}

	std::int32_t EngineBridge::run_start( ) const noexcept {
		return m_run_start.wanted( );
	}

	bool EngineBridge::run_start_waits( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game && game->m_run_waits;
	}

	void EngineBridge::challenge_at_level_init( const char*, bool ) noexcept {
	}

	void EngineBridge::set_community_coop( bool ) noexcept {
	}

	bool EngineBridge::marks_unsaved( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game && game->m_marks_unsaved;
	}

	bool EngineBridge::set_finished_courses( std::int32_t ) {
		return false;
	}

	std::int32_t EngineBridge::finished_courses( ) const noexcept {
		return FinishedCourses::off;
	}

	// -- the server's players and entities: bridge_server.cpp, bridge_entities.cpp --

	player_state_t EngineBridge::server_player( std::int32_t slot ) const noexcept {
		const player_state_t* const player = fake_player( *this, slot );
		return player ? *player : player_state_t{ };
	}

	bool EngineBridge::teleport( std::int32_t slot, const vector_t* position, const vector_t* angles,
	                             const vector_t* velocity ) {
		player_state_t* const player = fake_player( *this, slot );
		if( !player )
			return false;

		if( position )
			player->m_position = *position;

		if( angles )
			player->m_angles = *angles;

		if( velocity )
			player->m_velocity = *velocity;

		return true;
	}

	bool EngineBridge::place_player( std::int32_t slot, const vector_t& position, const vector_t& ) {
		return teleport( slot, &position, nullptr, nullptr );
	}

	bool EngineBridge::player_held( std::int32_t ) const noexcept {
		return false;
	}

	bool EngineBridge::players_collide( ) const noexcept {
		return true;
	}

	bool EngineBridge::set_command_source( std::int32_t slot, command_source_fn_t, void* context ) noexcept {
		if( !fake_player( *this, slot ) )
			return false;

		FakeGame::of( *this )->m_drivers[ slot ] = context;
		return true;
	}

	bool EngineBridge::set_player_damage( std::int32_t slot, std::uint8_t damage ) {
		if( !fake_player( *this, slot ) )
			return false;

		FakeGame::of( *this )->m_fields[ { slot + 1, "m_takedamage" } ] = damage;
		return true;
	}

	bool EngineBridge::set_player_jumped( std::int32_t ) {
		return false;
	}

	bool EngineBridge::end_player_crouch( std::int32_t ) {
		return false;
	}

	bool EngineBridge::set_player_crouch_time( std::int32_t, std::int32_t ) {
		return false;
	}

	bool EngineBridge::give_chapter_setup( bool betsrighter, bool fly, const char*& why ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_takes_chapter_setups ) {
			why = "no player on this game's server";
			return false;
		}

		game->m_chapter_setups.push_back( { betsrighter, fly } );
		return true;
	}

	bool EngineBridge::set_server_global( const char*, std::int32_t ) {
		return false;
	}

	bool EngineBridge::server_entity( std::int32_t, server_entity_t& ) const noexcept {
		return false;
	}

	bool EngineBridge::server_has( const char* class_name ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game && game->m_classes.count( class_name ) != 0;
	}

	bool EngineBridge::server_entity_field( std::int32_t entity, const char* name, std::int64_t& value ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		const auto field = game->m_fields.find( { entity, name } );
		if( field == game->m_fields.end( ) )
			return false;

		value = field->second;
		return true;
	}

	bool EngineBridge::move_entity( std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
		return false;
	}

	bool EngineBridge::map_entities( map_entities_t& entities, const char*& reason ) const {
		const FakeGame* const game = FakeGame::of( *this );
		reason                     = "no map runs on the server";
		entities                   = { };

		if( !game || !game->m_map_entities )
			return false;

		reason   = "";
		entities = *game->m_map_entities;

		return true;
	}

	bool EngineBridge::floor_button( std::int32_t entity, floor_button_t& button ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		++game->m_button_reads;

		const auto found = game->m_buttons.find( entity );
		if( found == game->m_buttons.end( ) )
			return false;

		button = found->second;
		return true;
	}

	bool EngineBridge::tap_floor_button( std::int32_t entity, std::int32_t player ) {
		FakeGame* const game = FakeGame::of( *this );
		if( !game || game->m_buttons.count( entity ) == 0 )
			return false;

		game->m_taps.push_back( { entity, player } );
		return true;
	}

	bool EngineBridge::paint_at( const vector_t&, std::int32_t& ) const noexcept {
		return false;
	}

	bool EngineBridge::sweep( const vector_t&, const vector_t&, const vector_t&, const vector_t&, const std::int32_t*,
	                          std::size_t, std::int32_t, sweep_t& ) const noexcept {
		return false;
	}

	bool EngineBridge::sweep_past( const vector_t&, const vector_t&, const vector_t&, const vector_t&,
	                               const std::int32_t*, std::size_t, sweep_t& ) const noexcept {
		return false;
	}

	// -- each player's view: bridge_views.cpp --

	bool EngineBridge::view( view_matrix_t& matrix, float& width, float& height ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_view )
			return false;

		matrix = game->m_view->m_matrix;
		width  = game->m_view->m_width;
		height = game->m_view->m_height;

		return true;
	}

	bool EngineBridge::set_view_angles( std::int32_t slot, const vector_t& ) noexcept {
		return fake_player( *this, slot ) != nullptr;
	}

	bool EngineBridge::client_view( std::int32_t, vector_t& ) noexcept {
		return false;
	}

	bool EngineBridge::sent_eye_angles( std::int32_t, vector_t& ) noexcept {
		return false;
	}

	bool EngineBridge::drawn_view( std::int32_t, vector_t&, vector_t& ) const noexcept {
		return false;
	}

	bool EngineBridge::player_view_offset( vector_t& offset ) noexcept {
		FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		++game->m_eye_reads;

		if( !game->m_eye_offset )
			return false;

		offset = *game->m_eye_offset;
		return true;
	}

	bool EngineBridge::crosshair_drawn( std::int32_t slot, bool& shown ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		shown = game->m_crosshair_drawn[ slot ];
		return true;
	}

	bool EngineBridge::split_view_centre( std::int32_t slot, std::int32_t& x, std::int32_t& y ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game || !game->m_view_shown[ slot ] )
			return false;

		x = game->m_view_centre[ slot ][ 0 ];
		y = game->m_view_centre[ slot ][ 1 ];

		return true;
	}

	// -- coop: coop_bridge.cpp --

	robot_t EngineBridge::robot( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_robot : robot_t::none;
	}

	coop_partner_t EngineBridge::coop_partner( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return coop_partner_t::none;

		++game->m_partner_asks;
		return game->m_partner;
	}

	std::int32_t EngineBridge::coop_partner_protocol( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_partner_protocol : 0;
	}

	std::int32_t EngineBridge::controlled_slot( ) const noexcept {
		const FakeGame* const game = FakeGame::of( *this );
		return game ? game->m_controlled : 0;
	}

	bool EngineBridge::portal_gun( std::int32_t slot, portal_gun_t& out ) const noexcept {
		FakeGame* const game = FakeGame::of( *this );
		out                  = { };

		if( !game )
			return false;

		++game->m_gun_reads[ slot ];
		out = game->m_portal_gun[ slot ];

		return true;
	}

	bool EngineBridge::set_player_fade( std::int32_t, bool ) noexcept {
		return false;
	}

	bool EngineBridge::show_ghost_model( const player_pose_t* ) {
		return false;
	}

	bool EngineBridge::name_second_player( const char* ) {
		return false;
	}

	void EngineBridge::add_held_name( player_cvars_t& ) const {
	}

	coop_connection_t EngineBridge::coop_connection( ) const {
		FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return { };

		++game->m_connection_reads;
		return game->m_connection;
	}

	bool EngineBridge::connection_warning( ) const {
		FakeGame* const game = FakeGame::of( *this );
		if( !game )
			return false;

		++game->m_warning_reads;
		return game->m_connection_warning;
	}

	bool EngineBridge::send_coop_sync( const char* line ) {
		return send_coop_line( *this, coop_role_t::host, line );
	}

	bool EngineBridge::send_coop_ask( const char* line ) {
		return send_coop_line( *this, coop_role_t::guest, line );
	}

	bool EngineBridge::set_coop_setting( const char*, const char* ) {
		return false;
	}

	const char* EngineBridge::coop_partner_setting( const char* ) const {
		return "";
	}
}
