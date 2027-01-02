// the Sandbox after its start: the frames, the changes made for a picture or a clip, and the end.
#include "sandbox_common.h"

#include "../../tests/private_member.h"
#include "os.h"
#include "text.h"
#include "ui_backend.h"
#include "version.h"
#include "window.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::tests {
	namespace {
		std::string Client::* g_user_data{ };
	}

	template struct private_member_t< g_user_data, &Client::m_user_data >;
}

namespace p2sr::sandbox {
	namespace {
		// in the system's temp folder, or the current one without it: a sandbox run never leaves files in the folder it
		// was started from.
		std::string user_data_folder( ) {
			std::error_code             error;
			const std::filesystem::path temp = std::filesystem::temp_directory_path( error );

			return ( ( error ? "." : temp ) / "p2sr-sandbox" / "user data" ).u8string( );
		}
	}

	run_mode::badge_t sample_badge( const std::string& state, run_mode_t mode ) {
		feature_values_t values{ };
		feature_flags_t  available{ };
		available.fill( true );

		if( state == "fixes" || state == "both" )
			values[ static_cast< std::size_t >( row_named( "no_viewmodel_shadow" ) ) ] = 1;

		run_mode::game_setup_t game{ };
		game.m_plugins           = state == "plugins";
		game.m_cheats            = state == "cheats";
		game.m_development_build = state == "devbuild";

		// a start with instant savestates, and one without them that
		// Practice mode offers them to.
		game.m_instant_savestates = state == "instant";
		game.m_restart_possible   = game.m_instant_savestates || state == "instant-practice";

		return run_mode::make_badge( mode, values, available, state == "mods" || state == "both", state == "modpacks",
		                             game );
	}

	void show_commands( Client& client, tests::FakeGame& game ) {
		std::string lines;
		for( const std::string& line : std::exchange( game.m_commands, { } ) )
			lines += ( lines.empty( ) ? "" : "; " ) + line;

		if( lines.empty( ) )
			return;

		std::printf( "the game would run: %s\n", lines.c_str( ) );
		client.ui( ).toast( ( "The game would run: " + lines ).c_str( ), toast_t::success );
	}

	Sandbox::Sandbox( const options_t& options )
	    : m_options( options ), m_hud( m_client, m_game ), m_player( m_ui, m_config ),
	      m_menu( m_ui, m_config, m_settings ), m_modpacks( m_client, m_game ),
	      m_mods( m_client ), m_cm( m_client, m_game ),
	      m_fullgame_menu( m_client, m_game ), m_practice( m_client, m_game ), m_partner( m_ui ), m_demos( m_client, m_game ), m_workshop( m_client, m_game ),
	      m_game_options( m_client, m_game ), m_custom_actions( m_client, m_game_options ), m_viewsnaps( m_client, m_game ),
	      m_sar_import( m_client, m_game ), m_triggers( m_client, m_game ), m_pause( m_client, m_game ),
	      m_coop_lobby( m_ui ), m_console( m_client, m_game ), m_chat( m_ui ), m_cm_finish( m_client, m_game ),
	      m_workshop_finish( m_client, m_game, m_workshop ) {
		m_client.*tests::g_user_data = user_data_folder( );
		m_client.features( )         = default_features( );
		std::printf( "ui_sandbox %s: %s\n", version( ), options.m_document.c_str( ) );
	}

	// --hud-element and --stylesheet, over whatever screen is open.
	void Sandbox::add_extras( ) {
		// --hud-element without --hud: the documents stand in a column.
		for( std::size_t index = 0; !m_options.m_hud && index < m_options.m_hud_elements.size( ); ++index ) {
			const std::string id = "sandbox_element_" + std::to_string( index );
			m_ui.add_hud_element( id.c_str( ), m_options.m_hud_elements[ index ].c_str( ) );
			m_ui.set_hud_element_position( id.c_str( ), 0.4f, 0.25f + 0.25f * static_cast< float >( index ) );
		}

		if( !m_options.m_stylesheet.empty( ) )
			m_ui.add_stylesheet( "sandbox", m_options.m_stylesheet.c_str( ) );
	}

	// --toasts: a full stack, one of each kind but success, its middle one two lines long; one: a single line;
	// long: the two-line one alone, the plugin block's.
	void Sandbox::show_start_toasts( ) {
		constexpr const char* long_toast = "Blocked the server plugin sar: P2SR Client doesn't load other plugins";

		// one toast, a long one, or a stack of three.
		if( m_options.m_toasts == "one" )
			m_ui.toast( "Demo saved as portal_carousel_212.dem", toast_t::info );
		else if( m_options.m_toasts == "long" )
			m_ui.toast( long_toast, toast_t::warning );
		else if( m_options.m_toasts == "stack" ) {
			m_ui.toast( "Demo saved as portal_carousel_212.dem", toast_t::info );
			m_ui.toast( long_toast, toast_t::warning );
			m_ui.toast( "Couldn't load the mod \"fancy_hud\"", toast_t::error );
		}
	}

	bool Sandbox::show_settings( const std::string& name, std::int32_t subsection ) {
		// is it a page of the list, by its id or label?
		const settings::SettingsModel& model = m_settings.model( );

		for( std::size_t page = 0; page < model.page_count( ); ++page ) {
			if( !equal_without_case( name, model.pages( )[ page ].m_id ) &&
			    !equal_without_case( name, model.pages( )[ page ].m_label ) )
				continue;

			// show it, as clicking it in the navigation does.
			if( !m_settings.show_list_page( page ) || subsection <= 1 || *model.section_count( ) == 0 )
				return model.page( ) == static_cast< std::int32_t >( page );

			// then its sub-section, counted from 1.
			const std::size_t wanted = std::min< std::size_t >( static_cast< std::size_t >( subsection - 1 ),
			                                                    *model.section_count( ) - 1 );

			return m_settings.select_section( model.sections( )[ wanted ].m_label );
		}

		// or one of the pages the game adds.
		for( std::size_t page = 0; page < m_settings.page_count( ); ++page ) {
			if( equal_without_case( name, m_settings.pages( )[ page ].m_id ) ||
			    equal_without_case( name, m_settings.pages( )[ page ].m_label ) )
				return m_settings.show( static_cast< std::int32_t >( page ), subsection - 1 );
		}

		// otherwise one of the list's sections.
		return m_settings.select_section( name.c_str( ) );
	}

	void Sandbox::resize( D3DPRESENT_PARAMETERS& parameters, std::int32_t width, std::int32_t height ) {
		if( width <= 0 || height <= 0 )
			return;

		UiBackend::instance( ).device_lost( );
		parameters.BackBufferWidth  = static_cast< UINT >( width );
		parameters.BackBufferHeight = static_cast< UINT >( height );
		m_device->Reset( &parameters );
	}

	void Sandbox::open_dropdown( ) {
		// the first choice row in Settings.
		const settings::SettingsModel& model = m_settings.model( );
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			const settings::row_t& row = model.rows( )[ index ];
			if( row.m_kind == static_cast< std::int32_t >( settings::row_kind_t::setting ) &&
			    row.m_type == static_cast< std::int32_t >( setting_type_t::choice ) ) {
				m_settings.dropdown( ).open( row.m_id );
				return;
			}
		}
	}

	void Sandbox::start_mid( ) {
		// the one change --mid names.
		if( m_options.m_mid == "dropdown" )
			open_dropdown( );
		else if( m_options.m_mid == "toast" )
			m_ui.toast( "Saved: Portal Carousel 25.45, a new personal best", toast_t::success );
		else if( m_options.m_mid == "close" )
			m_settings.close( );
		else if( m_options.m_mid == "section" )
			m_settings.select_section( m_options.m_mid_section.c_str( ) );
		else if( m_options.m_mid == "menu" )
			m_settings.press_row( m_config.find( m_options.m_mid_menu.c_str( ) ), 1,
			                      static_cast< float >( m_options.m_mid_x ) );
		else if( m_options.m_mid == "row" ) {
			// the line under the rows says what that row does.
			const setting_id_t row = m_config.find( m_options.m_mid_row.c_str( ) );
			m_settings.focus_page_row( row, true );
			m_settings.hover_row( row );
		}
		else if( m_options.m_mid == "practice" )
			m_session.switch_to_practice( );
		else if( m_options.m_mid == "keys" )
			press_keys( );
		else if( m_options.m_mid == "hover" ) {
			os::input_event_t move{ };
			move.m_kind = os::input_kind_t::mouse_move;
			move.m_x    = m_options.m_mid_x;
			move.m_y    = m_options.m_mid_y;
			UiBackend::instance( ).push_input( move );
		}
	}

	// --mid keys: each key pressed and let go, through the window's input as a player's.
	void Sandbox::press_keys( ) {
		// the key names --mid keys takes.
		const std::pair< const char*, os::key_t > names[]{
		    { "up", os::key_t::up },
		    { "down", os::key_t::down },
		    { "left", os::key_t::left },
		    { "right", os::key_t::right },
		    { "home", os::key_t::home },
		    { "end", os::key_t::end },
		    { "pageup", os::key_t::page_up },
		    { "pagedown", os::key_t::page_down },
		    { "delete", os::key_t::delete_key },
		    { "enter", os::key_t::enter },
		    { "escape", os::key_t::escape },
		    { "space", os::key_t::space },
		    { "f2", os::key_t::f2 },
		    { "s", os::key_t::s },
		    { "m", os::key_t::m },
		};

		// the list is comma separated.
		std::size_t start = 0;

		while( start <= m_options.m_mid_keys.size( ) ) {
			std::size_t end        = m_options.m_mid_keys.find( ',', start );
			end                    = end == std::string::npos ? m_options.m_mid_keys.size( ) : end;
			const std::string name = m_options.m_mid_keys.substr( start, end - start );

			// a name the table doesn't have is skipped.
			for( const auto& [ known, key ] : names ) {
				// a press is a key down and a key up.
				if( name != known )
					continue;

				os::input_event_t press{ };
				press.m_kind = os::input_kind_t::key_down;
				press.m_key  = key;
				UiBackend::instance( ).push_input( press );
				press.m_kind = os::input_kind_t::key_up;
				UiBackend::instance( ).push_input( press );
			}

			// past the comma.
			start = end + 1;
		}
	}

	void Sandbox::paint_game_frame( std::int32_t width, std::int32_t height ) {
		// nothing to see but the UI over it: something bright and uneven.
		// coloured bands and a bright panel, like a test chamber's lit walls.
		constexpr D3DCOLOR colours[]{ D3DCOLOR_XRGB( 196, 120, 40 ), D3DCOLOR_XRGB( 60, 130, 200 ),
		                              D3DCOLOR_XRGB( 230, 230, 225 ), D3DCOLOR_XRGB( 40, 160, 90 ),
		                              D3DCOLOR_XRGB( 30, 32, 36 ) };

		constexpr std::int32_t bands = 10;
		for( std::int32_t band = 0; band < bands; ++band ) {
			const D3DRECT rect{ band * width / bands, 0, ( band + 1 ) * width / bands, height };
			m_device->Clear( 1, &rect, D3DCLEAR_TARGET, colours[ band % 5 ], 1.0f, 0 );
		}

		const D3DRECT panel{ width / 2, height / 4, width * 3 / 4, height * 3 / 4 };
		m_device->Clear( 1, &panel, D3DCLEAR_TARGET, D3DCOLOR_XRGB( 250, 250, 250 ), 1.0f, 0 );
	}

	bool Sandbox::frame( const D3DPRESENT_PARAMETERS& parameters ) {
		// the sandbox's game thread is this loop: the screens' events raised
		// by the last frame run first, as the client runs them.
		const auto frame_from = std::chrono::steady_clock::now( );
		UiBackend::instance( ).run_events( );
		const auto events_to = std::chrono::steady_clock::now( );

		// a recording's time moves with its frames, anything else's with the clock.
		const bool recording = m_options.steps( );
		double     seconds{ };

		if( recording )
			seconds = static_cast< double >( m_frames ) / m_options.m_record_fps;

		else
			seconds = std::chrono::duration< double >( std::chrono::steady_clock::now( ) - m_start ).count( );

		// count the frame and show both in the sample model.
		m_record_seconds = seconds;
		++m_frames;
		std::snprintf( m_time, sizeof( m_time ), "%.2f", seconds );
		m_ui.dirty( m_model, "time" );
		m_ui.dirty( m_model, "frames" );

		apply_late_flags( );

		m_device->Clear( 0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB( 42, 46, 51 ), 1.0f, 0 );

		// --pause, --in-map and --console: a stand-in for the game's frame, so the game behind the pause menu, behind
		// Settings and a finished attempt's panel, and below the console's bar, can be seen.
		const bool panels = m_options.m_console || m_options.m_cm_finish || m_options.m_workshop_finish || m_options.m_chat;

		if( m_options.m_pause || m_options.m_in_map || panels )
			paint_game_frame( static_cast< std::int32_t >( parameters.BackBufferWidth ),
			                  static_cast< std::int32_t >( parameters.BackBufferHeight ) );

		// --hud and --pause: the frame (the update and the UI's draw) is timed.
		const auto drawn_from = std::chrono::steady_clock::now( );

		tick_screens( parameters, seconds );

		if( recording )
			record_input( );

		UiBackend::instance( ).frame( static_cast< std::int32_t >( parameters.BackBufferWidth ),
		                              static_cast< std::int32_t >( parameters.BackBufferHeight ) );

		// --frame-times: what the game thread's events and the UI's frame
		// cost, so a timeline's typing shows what each key costs.
		if( m_options.m_frame_times && recording && m_frames > m_options.m_warmup ) {
			const auto frame_cost  = std::chrono::steady_clock::now( ) - frame_from;
			const auto events_cost = events_to - frame_from;
			std::printf( "frame %d: %.3f ms (events %.3f ms)\n",
			             static_cast< int >( m_frames - 1 - m_options.m_warmup ),
			             std::chrono::duration< double, std::milli >( frame_cost ).count( ),
			             std::chrono::duration< double, std::milli >( events_cost ).count( ) );
		}

		if( ( m_options.m_hud || m_options.m_pause ) && m_frames > 5 ) {
			m_hud_us +=
			    std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now( ) - drawn_from ).count( );
			++m_hud_frames;
		}

		// fonts and images load on the first frames; half a second (the
		// default --wait) covers them even on a software Vulkan driver.
		bool running = m_options.m_record.empty( ) || record_frame( parameters );

		if( m_options.m_jumps )
			running = m_jump_check.frame( m_options.m_timeline.empty( ) ) && running;

		if( m_options.m_jumps && !running )
			std::printf( "jumps: %d\n", static_cast< int >( m_jump_check.jumps( ) ) );

		running = capture( seconds ) && running;

		m_device->Present( nullptr, nullptr, nullptr, nullptr );

		return running;
	}

	// the flags that act once the page has shown and read its values, and the probes.
	void Sandbox::apply_late_flags( ) {
		if( m_options.m_unstyle && m_frames == 5 )
			m_ui.remove_stylesheet( "sandbox" );

		if( m_options.m_dropdown && m_frames == 5 )
			open_dropdown( );

		if( !m_options.m_colour.empty( ) && m_frames == 5 )
			m_settings.colours( ).open( static_cast< std::int32_t >( m_config.find( m_options.m_colour.c_str( ) ) ) );

		// --probe: one probe every few frames once the screen shows, and
		// the report of the one before.
		if( m_frames % 5 != 0 || m_frames < 10 )
			return;

		print_probe( );

		if( m_probed < m_options.m_probes.size( ) ) {
			UiBackend::instance( ).request_probe( m_options.m_probes[ m_probed ].first.c_str( ),
			                                      m_options.m_probes[ m_probed ].second.c_str( ) );
			++m_probed;
		}
	}

	// what the client does each frame for the screen that's open.
	void Sandbox::tick_screens( const D3DPRESENT_PARAMETERS& parameters, double seconds ) {
		// only the screens that move on their own need a tick.
		if( m_options.m_hud )
			m_hud.tick( );

		if( m_options.m_loading )
			m_loading.tick( seconds );

		// the ones that need the size or the clock.
		if( m_options.m_triggers )
			m_triggers.tick( static_cast< std::int32_t >( parameters.BackBufferWidth ),
			                 static_cast< std::int32_t >( parameters.BackBufferHeight ), seconds );

		if( m_options.m_pause )
			m_pause.frame( );

		if( m_options.m_cm )
			m_cm.frame( );

		if( m_options.m_fullgame_menu )
			m_fullgame_menu.frame( );

		if( m_options.m_practice )
			m_practice.frame( );

		if( m_options.m_demos )
			m_demos.frame( );

		if( !m_options.m_workshop.empty( ) )
			m_workshop.frame( );

		if( m_options.m_cm_finish )
			m_cm_finish.frame( );

		if( m_options.m_workshop_finish )
			m_workshop_finish.frame( );

		if( m_options.m_coop_lobby )
			m_coop_lobby.frame( );

		if( m_options.m_console )
			m_console.frame( );

		if( m_options.m_chat )
			m_chat.frame( );

		if( m_options.m_settings )
			m_modpacks.frame( );

		m_game_options.frame( );

		// the menu's animation takes the time since the last frame.
		if( m_options.m_menu )
			m_menu.frame( static_cast< float >( seconds - m_last_frame ) );

		m_player.frame( static_cast< float >( seconds - m_last_frame ) );
		m_last_frame = seconds;
	}

	// --mid, --switch and --screenshot; false once the picture is saved.
	bool Sandbox::capture( double seconds ) {
		// --mid: the change a few frames before the picture, so the picture catches its transition (0.12 s) on the way.
		// an opened row menu, a Session settings row and its Switch to Practice first settle, scroll or fade in.
		double mid_lead = 0.05;

		if( m_options.m_mid == "row" )
			mid_lead = 1.5;

		else if( m_options.m_mid == "practice" )
			mid_lead = 1.0;

		else if( m_options.m_mid == "menu" )
			mid_lead = 0.3;

		const bool mid_due = seconds > m_options.m_wait - mid_lead && m_frames >= 10;

		if( !m_options.m_mid.empty( ) && m_mid_at < 0.0 && mid_due ) {
			start_mid( );
			m_mid_at = seconds;
		}

		// is it time for the picture?
		if( m_options.m_screenshot.empty( ) || seconds <= m_options.m_wait || m_frames < 10 )
			return true;

		// --switch: the page opens two frames before the picture, well
		// inside a fade, so a fade would show in it.
		if( m_options.m_switch_page > -2 && m_switch_frame == 0 ) {
			m_settings.show( m_options.m_switch_page );
			m_switch_frame = m_frames;
		}

		if( m_switch_frame != 0 && m_frames < m_switch_frame + 2 )
			return true;

		if( !m_options.m_mid.empty( ) && ( m_mid_at < 0.0 || seconds <= m_mid_at + mid_lead ) )
			return true;

		if( m_mid_at >= 0.0 )
			std::printf( "--mid %s: %.0f ms before the picture\n", m_options.m_mid.c_str( ),
			             ( seconds - m_mid_at ) * 1000.0 );

		const bool saved = save_back_buffer( m_device, m_options.m_screenshot.c_str( ) );
		std::printf( saved ? "saved %s\n" : "couldn't save %s\n", m_options.m_screenshot.c_str( ) );

		return false;
	}

	void Sandbox::record_input( ) {
		const std::int32_t index = m_frames - 1 - m_options.m_warmup;
		if( index < 0 )
			return;

		const auto probe = []( void*, const std::string& screen, const std::string& action ) {
			UiBackend::instance( ).request_probe( screen.c_str( ), action.c_str( ) );
		};

		m_timeline.step( index, &resolve_target, probe, this, m_timeline_events );

		for( const os::input_event_t& event : m_timeline_events )
			UiBackend::instance( ).push_input( event );
	}

	bool Sandbox::record_frame( const D3DPRESENT_PARAMETERS& parameters ) {
		// the warm-up frames aren't saved.
		const std::int32_t index = m_frames - 1 - m_options.m_warmup;
		if( index < 0 )
			return true;

		// the mouse cursor is drawn into the recording only.
		if( m_cursor_shown && m_timeline.pointer_x( ) >= 0.0f )
			m_cursor.draw( m_device, m_timeline.pointer_x( ), m_timeline.pointer_y( ), m_timeline.pointer_down( ),
			               static_cast< std::int32_t >( parameters.BackBufferHeight ) );

		char name[ 16 ];
		std::snprintf( name, sizeof( name ), "/%05d.bmp", static_cast< int >( index ) );

		if( !save_back_buffer( m_device, ( m_options.m_record + name ).c_str( ) ) ) {
			std::printf( "couldn't save %s%s\n", m_options.m_record.c_str( ), name );
			return false;
		}

		// false ends the run once the last frame is saved.
		if( index + 1 < m_options.m_record_frames )
			return true;

		std::printf( "recorded %d frames at %d fps into %s\n", static_cast< int >( m_options.m_record_frames ),
		             static_cast< int >( m_options.m_record_fps ), m_options.m_record.c_str( ) );

		return false;
	}

	bool Sandbox::resolve_target( void* context, const std::string& screen, const std::string& name, float& x,
	                              float& y ) {
		auto& sandbox = *static_cast< Sandbox* >( context );

		if( screen == "hud" )
			return sandbox.m_hud.element_centre( name, x, y );

		// `action#n`: the nth element with that action, from 1 (a list's rows share theirs).
		const std::size_t mark = name.rfind( '#' );
		const int         nth  = mark != std::string::npos ? std::atoi( name.c_str( ) + mark + 1 ) : 1;

		return nth >= 1 && UiBackend::instance( ).clickable_centre( screen.c_str( ), name.substr( 0, mark ).c_str( ),
		                                                            static_cast< std::size_t >( nth - 1 ), x, y );
	}

	void Sandbox::print_probe( ) {
		std::string report;

		if( UiBackend::instance( ).probe_report( report ) )
			std::printf( "%s", report.c_str( ) );
	}

	void Sandbox::stop( ) {
		UiBackend& backend = UiBackend::instance( );

		// the frame time averages, then the probe and the warnings.
		if( m_options.m_hud && m_hud_frames > 0 )
			std::printf( "hud frame: %.1f us average over %llu frames (HUD update and UI draw)\n",
			             m_hud_us / static_cast< double >( m_hud_frames ),
			             static_cast< unsigned long long >( m_hud_frames ) );

		// only the runs that measure it print it.
		if( m_options.m_pause && m_hud_frames > 0 )
			std::printf( "pause frame: %.1f us average over %llu frames (UI update and draw)\n",
			             m_hud_us / static_cast< double >( m_hud_frames ),
			             static_cast< unsigned long long >( m_hud_frames ) );

		print_probe( );
		std::printf( "ui warnings: %u\n", backend.warnings( ) );

		// as when the game quits: the UI lets go of the device first. each object there holds a reference on it, and
		// after that only the one of its maker is left.
		backend.release_device( );
		m_cursor.release( );
		m_device->AddRef( );
		const unsigned long left = m_device->Release( );
		m_kept_device            = left != 1;

		if( m_kept_device )
			std::printf( "the UI kept something on the device: %lu references instead of 1\n", left );

		backend.detach( );
	}

	namespace {
		std::size_t list_invites( void*, lobby_invite_t* out, std::size_t capacity ) {
			if( capacity == 0 )
				return 0;

			out[ 0 ] = { 76561198000000001ull, 9000, "Ally" };

			return 1;
		}

		bool join_invite( void*, std::uint64_t lobby ) {
			std::printf( "the game would join the friend's session %llu now\n",
			             static_cast< unsigned long long >( lobby ) );

			return false;
		}
	}

	void sample_invite( coop_lobby::InviteCard& card ) {
		coop_lobby::InviteCard::sources_t sources{ };
		sources.m_invites = &list_invites;
		sources.m_join    = &join_invite;
		card.set_sources( sources );
		card.refresh( );
	}

	void play_map( Events& events, game_state_t& state, std::uint64_t& frame, const char* map, std::int32_t from,
	               std::int32_t to ) {
		// the map loads and the level starts.
		std::snprintf( state.m_map, sizeof( state.m_map ), "%s", map );
		events.dispatch( map_loaded_event_t{ map } );
		events.dispatch( level_start_event_t{ map, from } );

		if( from > 0 )
			events.dispatch( entity_input_event_t{ "camera_intro", "point_viewcontrol", "TeleportToView", "", from } );

		// then it is played to the end.
		state.m_tick = to;
		events.dispatch( frame_event_t{ ++frame, 1.0f / 60.0f, &state } );
		events.dispatch( level_end_event_t{ map, to } );
	}

	bool say( Ui& ui, const char* format, const char* name ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), format, name );
		ui.toast( text, toast_t::success );

		return true;
	}
}
