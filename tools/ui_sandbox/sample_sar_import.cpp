#include "sample_sar_import.h"

#include "custom_actions/step_rows.h"
#include "settings/settings_keys.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		namespace fs = std::filesystem;

		// the sample's cfg folder, in the system's temp folder so a sandbox
		// run never leaves files in the folder it was started from.
		std::string sample_folder( bool empty ) {
			std::error_code error;
			fs::path        temp = fs::temp_directory_path( error );

			if( error )
				temp = ".";

			return ( temp / "p2sr-sandbox" / ( empty ? "sar import empty" : "sar import" ) ).u8string( );
		}

		bool write_cfg( const std::string& folder, const char* name, const char* text ) {
			const fs::path  file = fs::u8path( folder ) / name;
			std::error_code error;
			fs::create_directories( file.parent_path( ), error );
			std::ofstream out( file, std::ios::binary );
			out << text;

			return static_cast< bool >( out );
		}

		// srconfigs as the tests have it (tests/fixtures/sar_import/srconfigs),
		// copied next to the hand-made files; false when the sandbox was
		// built somewhere the checkout isn't.
		bool copy_srconfigs( const std::string& folder ) {
			const fs::path from = fs::path{ __FILE__ }.parent_path( ).parent_path( ).parent_path( ) / "tests" /
			                      "fixtures" / "sar_import" / "srconfigs";
			std::error_code error;
			fs::copy( from / "srconfigs", fs::u8path( folder ) / "srconfigs",
			          fs::copy_options::recursive | fs::copy_options::overwrite_existing, error );

			if( error )
				return false;

			fs::copy_file( from / "extra.cfg", fs::u8path( folder ) / "extra.cfg", fs::copy_options::overwrite_existing,
			               error );

			return !error;
		}

		constexpr const char* autoexec{ "// my setup: srconfigs, then my own settings, binds and splits\n"
		                                "exec srconfigs/srconfigs\n"
		                                "plugin_load sar\n"
		                                "sar_prevent_ehm 1\n"
		                                "sar_disable_no_focus_sleep 1\n"
		                                "sar_disable_viewmodel_shadows 1\n"
		                                "sar_hud_velocity 1\n"
		                                "sar_ghost_enable 1\n"
		                                "sensitivity 2.5\n"
		                                "fps_max 300\n"
		                                "exec hud\n"
		                                "exec binds\n"
		                                "exec splits\n"
		                                "sar_on_load cond \"map=sp_a2_bts6\" fps_max 60\n"
		                                "sar_on_load cond \"map=sp_a4_finale4\" fps_max 120\n"
		                                "sar_on_load cond \"cm\" sar_disable_weapon_sway 1\n" };

		constexpr const char* hud{ "sar_hud_bg 1\n"
		                           "sar_hud_font_index 68\n"
		                           "sar_hud_x 5\n"
		                           "sar_hud_y 5\n"
		                           "sar_hud_spacing 5\n"
		                           "sar_hud_angles 1\n"
		                           "sar_hud_position 2\n"
		                           "sar_hud_demo 1\n"
		                           "sar_hud_jump 1\n"
		                           "sar_hud_portals 1\n"
		                           "sar_hud_groundspeed 1\n"
		                           "sar_ihud 1\n"
		                           "sar_crosshair_mode 1\n"
		                           "sar_quickhud_mode 1\n" };

		constexpr const char* binds{
		    "alias fb_on \"mat_ambient_light_r 0.2; mat_ambient_light_g 0.2; mat_ambient_light_b 0.2; alias fb "
		    "fb_off\"\n"
		    "alias fb_off \"mat_ambient_light_r 0; mat_ambient_light_g 0; mat_ambient_light_b 0; alias fb fb_on\"\n"
		    "alias fb fb_on\n"
		    "svar_set fov_wide 0\n"
		    "sar_function fov_flip \"conds ?fov_wide=0 $'cl_fov 110; svar_set fov_wide 1$' $'cl_fov 90; svar_set "
		    "fov_wide 0$'\"\n"
		    "bind f fb\n"
		    "bind v fov_flip\n"
		    "bind h \"sar_hud_velocity 0\"\n"
		    "bind q \"say hello\"\n"
		    "bind e +use\n"
		    "exec keys/movement\n" };

		constexpr const char* movement{
		    "sar_alias +walk \"cl_forwardspeed 90; cl_sidespeed 90; cl_backspeed 90; nop\"\n"
		    "sar_alias -walk \"cl_forwardspeed 175; cl_sidespeed 175; cl_backspeed 175; nop\"\n"
		    "sar_alias cm_crouch cond \"cm\"\n"
		    "bind shift +walk\n"
		    "bind c \"cm_crouch +duck\"\n"
		    "exec keys/scroll\n" };

		constexpr const char* scroll{ "sar_function +scroll \"+jump $1\"\n"
		                              "sar_function -scroll \"-jump $1\"\n"
		                              "bind mwheelup +scroll\n"
		                              "bind mwheeldown +scroll\n" };

		constexpr const char* splits{
		    "sar_speedrun_cc_start \"Container\" map=sp_a1_intro1 action=split\n"
		    "sar_speedrun_cc_rule \"Start\" load action=force_start\n"
		    "sar_speedrun_cc_rule \"Out\" zone center=-600,4400,100 size=200,200,200 angle=0\n"
		    "sar_speedrun_cc_finish\n"
		    "sar_speedrun_cc_start \"Wakeup\" map=sp_a1_wakeup action=split\n"
		    "sar_speedrun_cc_rule \"Elevator\" zone center=6000,4000,300 size=200,200,200 angle=0\n"
		    "sar_speedrun_cc_finish\n" };

		constexpr const char* by_hand{ "// run by hand before practising\n"
		                               "sar_alias +crouchy \"+duck\"\n"
		                               "sar_alias -crouchy \"-duck\"\n"
		                               "bind x +crouchy\n" };

		constexpr const char* routes{ "// run by hand for routing\n"
		                              "sar_function saveload \"save $1; load $1\"\n"
		                              "bind f5 \"saveload route\"\n"
		                              "sv_cheats 1\n" };
	}

	SampleSarImport::SampleSarImport( Ui& ui, Config& config, SampleGameOptions& options )
	    : m_ui( ui ), m_config( config ), m_options( options ) {
	}

	bool SampleSarImport::start( const std::string& state, const std::string& query ) {
		const bool empty = state == "empty";
		m_folder         = sample_folder( empty );
		std::error_code error;
		fs::create_directories( fs::u8path( m_folder ), error );

		if( !empty &&
		    !( write_cfg( m_folder, "autoexec.cfg", autoexec ) && write_cfg( m_folder, "hud.cfg", hud ) &&
		       write_cfg( m_folder, "binds.cfg", binds ) && write_cfg( m_folder, "keys/movement.cfg", movement ) &&
		       write_cfg( m_folder, "keys/scroll.cfg", scroll ) && write_cfg( m_folder, "splits.cfg", splits ) &&
		       write_cfg( m_folder, "practice.cfg", by_hand ) && write_cfg( m_folder, "routes.cfg", routes ) ) )
			return false;

		if( !empty && !copy_srconfigs( m_folder ) )
			std::printf( "srconfigs isn't next to the sandbox's sources; the review shows the hand-made files only\n" );

		sar_import::import_sources_t sources;
		sources.m_ui      = &m_ui;
		sources.m_context = this;
		sources.m_folder  = []( void* context ) { return static_cast< SampleSarImport* >( context )->m_folder; };
		sources.m_find    = []( void* context ) {
            return sar_import::find_cfg_files( static_cast< SampleSarImport* >( context )->m_folder );
		};

		sources.m_plan = []( void* context, const std::vector< sar_import::cfg_file_t >& files ) {
			auto&                                           self = *static_cast< SampleSarImport* >( context );
			const std::vector< custom_actions::step_row_t > rows =
			    custom_actions::step_rows( self.m_config, self.m_options.screen( ).model( ) );
			sar_import::plan_sources_t plan;
			plan.m_rows    = &rows;
			plan.m_binding = []( void*, std::int32_t code ) -> const char* {
				return code == settings::key_named( "E" ) ? "+use" : nullptr;
			};

			plan.m_placeable = []( void*, const char* ) { return true; };
			return sar_import::plan_setup( self.m_folder, files, plan );
		};

		sources.m_apply = []( void*, const sar_import::plan_t&, sar_import::applied_t&, std::string& error ) {
			error = "The sandbox only shows the review; the game applies it.";
			return false;
		};

		if( !m_screen.install( sources ) || !m_screen.open( ) )
			return false;

		using sar_import::section_t;

		if( state == "expanded" ) {
			// every file open, every section too.
			for( std::size_t index = 0; index < m_screen.total( section_t::files ); ++index ) {
				const sar_import::review_line_t* line = m_screen.line( section_t::files, index );
				if( line && line->m_branch && !line->m_open )
					m_screen.fold_line( section_t::files, static_cast< std::int32_t >( index ) );
			}

			if( !m_screen.section( section_t::skipped ).m_open )
				m_screen.fold_section( section_t::skipped );
		}
		else if( state == "off" ) {
			// a key, two settings and a custom action (its key follows it),
			// under the files folded away.
			m_screen.fold_section( section_t::files );
			m_screen.toggle_line( section_t::binds, 0 );
			m_screen.toggle_line( section_t::settings, 1 );
			m_screen.toggle_line( section_t::settings, 2 );
			m_screen.toggle_line( section_t::actions, 0 );
		}
		else if( state == "search" ) {
			m_screen.search( query.c_str( ) );
		}

		return true;
	}
}
