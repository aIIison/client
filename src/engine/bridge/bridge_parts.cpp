#include "engine_bridge.h"

#include <utility>

// what the bridge hands out: its parts, and what the client gives them.

namespace p2sr {

	SearchPaths& EngineBridge::search_paths( ) {
		return m_search_paths;
	}

	bool EngineBridge::mounted_content( mounted_content_t& content ) const {
		return m_search_paths.mounted( content );
	}

	StartHold& EngineBridge::start_hold( ) noexcept {
		return m_start_hold;
	}

	DebugCommands& EngineBridge::debug( ) noexcept {
		return m_debug;
	}

	sdk::ICvar* EngineBridge::cvar( ) const noexcept {
		return m_interfaces.cvar( );
	}

	ConsoleLog* EngineBridge::console_log( ) noexcept {
		return m_console_capture.installed( ) ? m_console_capture.log( ) : nullptr;
	}

	void EngineBridge::set_console_filter( std::vector< console_rule_t > rules ) {
		m_console_capture.set_filter( std::move( rules ) );
	}

	// -- the demo that is recorded --

	const char* EngineBridge::demo_problem( ) const noexcept {
		return m_demo_problem;
	}

	bool EngineBridge::demo_takes_data( ) const {
		return !m_hooks_removed && m_demo_recorder_data.ready( );
	}

	bool EngineBridge::write_demo_data( const void* data, std::size_t size ) {
		return !m_hooks_removed && m_demo_recorder_data.write( data, size );
	}

	bool EngineBridge::visit_demo_variables( DemoRecorderData::variable_fn_t visit, void* context ) const {
		return !m_hooks_removed && m_demo_recorder_data.visit_variables( visit, context );
	}

	void EngineBridge::set_demo_variable_listener( DemoRecorderData::variable_fn_t listener, void* context ) {
		if( m_demo_recorder_data.installed( ) && !m_hooks_removed )
			m_demo_recorder_data.set_variable_listener( listener, context );
	}

	void EngineBridge::set_demo_file_listener( const DemoRecorderData::file_listener_t& listener ) noexcept {
		m_demo_recorder_data.set_file_listener( listener );
	}

	DemoPlayer* EngineBridge::demo_player( ) noexcept {
		return m_demo_player.installed( ) && !m_hooks_removed ? &m_demo_player : nullptr;
	}

	std::uint32_t EngineBridge::idle_ticks( ) const noexcept {
		return m_idle_ticks;
	}

	bool EngineBridge::savestate_saved( std::size_t slot ) const noexcept {
		return savestates::saved( slot, m_level.map( ) );
	}

	bool EngineBridge::instant_savestates( ) const noexcept {
		return m_savestates.available( );
	}

	const char* EngineBridge::instant_savestates_problem( ) const noexcept {
		return m_savestates.problem( );
	}

	Rush& EngineBridge::rush( ) noexcept {
		return m_rush;
	}

	std::uint32_t EngineBridge::demo_ends( ) noexcept {
		const DemoPlayer* player = demo_player( );
		return player ? player->ends( ) : 0;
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

	void EngineBridge::set_kept_variables( std::vector< const char* > names ) {
		m_kept_variables = std::move( names );
	}

	WorldDraw& EngineBridge::world_draw( ) noexcept {
		return m_world_draw;
	}

	void EngineBridge::set_screen_lines( ScreenLines* lines ) noexcept {
		m_screen_lines = lines;
	}

	void EngineBridge::set_scene_draw( SceneDepth::draw_fn_t draw, void* context ) noexcept {
		m_scene_depth.set_draw( draw, context );
	}

	void EngineBridge::set_scene_backdrop( ModelBackdrop* backdrop ) noexcept {
		m_player_fade.set_backdrop( backdrop );
	}

	void EngineBridge::keep_config_out_of_cloud( ) noexcept {
		m_keep_config_out_of_cloud = true;
	}

	mods::ModConsole& EngineBridge::mod_console( ) noexcept {
		return m_mod_console;
	}

	void EngineBridge::drop_savestate( const char* why ) {
		m_restarts = false;
		m_savestates.drop( why );
	}

	bool EngineBridge::request_restart( std::size_t slot, savestate_done_fn_t done, void* context ) {
		m_restarts = request_savestate( savestate_op_t::load, slot, done, context );
		return m_restarts;
	}

	bool EngineBridge::visit_console_commands( console_command_visit_fn_t visit, void* context ) const {
		return p2sr::visit_console_commands( m_interfaces.cvar( ), visit, context );
	}

	bool EngineBridge::visit_command_arguments( const char* line, console_argument_visit_fn_t visit, void* context ) const {
		return !m_hooks_removed && p2sr::visit_command_arguments( m_interfaces.cvar( ), line, visit, context );
	}

}
