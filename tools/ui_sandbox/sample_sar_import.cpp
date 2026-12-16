#include "sample_sar_import.h"

#include "custom_actions/step_rows.h"
#include "settings/settings_keys.h"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace p2sr::sandbox {
	namespace {
		// the sample's cfg folder, in the system's temp folder so a sandbox
		// run never leaves files in the folder it was started from.
		std::string sample_folder( bool empty ) {
			std::error_code       error;
			std::filesystem::path temp = std::filesystem::temp_directory_path( error );
			if( error )
				temp = ".";
			return ( temp / "p2sr-sandbox" / ( empty ? "sar import empty" : "sar import" ) ).u8string( );
		}

		bool write_cfg( const std::string& folder, const char* name, const char* text ) {
			const std::filesystem::path file = std::filesystem::u8path( folder ) / name;
			std::error_code             error;
			std::filesystem::create_directories( file.parent_path( ), error );
			std::ofstream out( file, std::ios::binary );
			out << text;
			return static_cast< bool >( out );
		}

		constexpr const char* autoexec{
		    "plugin_load sar\n"
		    "sar_prevent_ehm 1\n"
		    "sar_disable_no_focus_sleep 1\n"
		    "sar_disable_viewmodel_shadows 1\n"
		    "sar_hud_velocity 1\n"
		    "sar_ghost_enable 1\n"
		    "sensitivity 2.5\n"
		    "exec binds\n"
		    "exec splits\n"
		    "sar_on_load cond \"map=sp_a2_bts6\" fps_max 60\n"
		    "sar_on_load cond \"cm\" sar_disable_weapon_sway 1\n" };

		constexpr const char* binds{
		    "alias fb_on \"mat_ambient_light_r 0.2; mat_ambient_light_g 0.2; mat_ambient_light_b 0.2; alias fb fb_off\"\n"
		    "alias fb_off \"mat_ambient_light_r 0; mat_ambient_light_g 0; mat_ambient_light_b 0; alias fb fb_on\"\n"
		    "alias fb fb_on\n"
		    "sar_alias +walk \"cl_forwardspeed 90; cl_sidespeed 90; cl_backspeed 90; nop\"\n"
		    "sar_alias -walk \"cl_forwardspeed 175; cl_sidespeed 175; cl_backspeed 175; nop\"\n"
		    "svar_set fov_wide 0\n"
		    "sar_function fov_flip \"conds ?fov_wide=0 $'cl_fov 110; svar_set fov_wide 1$' $'cl_fov 90; svar_set fov_wide 0$'\"\n"
		    "sar_function +scroll \"+jump $1\"\n"
		    "sar_function -scroll \"-jump $1\"\n"
		    "sar_alias cm_crouch cond \"cm\"\n"
		    "bind f fb\n"
		    "bind shift +walk\n"
		    "bind v fov_flip\n"
		    "bind mwheelup +scroll\n"
		    "bind mwheeldown +scroll\n"
		    "bind c \"cm_crouch +duck\"\n"
		    "bind h \"sar_hud_velocity 0\"\n" };

		constexpr const char* splits{
		    "sar_speedrun_cc_start \"Container\" map=sp_a1_intro1 action=split\n"
		    "sar_speedrun_cc_rule \"Start\" load action=force_start\n"
		    "sar_speedrun_cc_rule \"Out\" zone center=-600,4400,100 size=200,200,200 angle=0\n"
		    "sar_speedrun_cc_finish\n" };

		constexpr const char* by_hand{
		    "// run by hand before practising\n"
		    "sar_alias +crouchy \"+duck\"\n"
		    "sar_alias -crouchy \"-duck\"\n"
		    "bind x +crouchy\n" };
	}

	SampleSarImport::SampleSarImport( Ui& ui, Config& config, SampleGameOptions& options )
	    : m_ui( ui ), m_config( config ), m_options( options ) {
	}

	bool SampleSarImport::start( bool empty ) {
		m_folder = sample_folder( empty );
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
		if( !empty && !( write_cfg( m_folder, "autoexec.cfg", autoexec ) && write_cfg( m_folder, "binds.cfg", binds ) && write_cfg( m_folder, "splits.cfg", splits ) &&
		                 write_cfg( m_folder, "practice.cfg", by_hand ) ) )
			return false;

		sar_import::import_sources_t sources;
		sources.m_ui      = &m_ui;
		sources.m_context = this;
		sources.m_folder  = []( void* context ) {
            return static_cast< SampleSarImport* >( context )->m_folder;
		};
		sources.m_find = []( void* context ) {
			return sar_import::find_cfg_files( static_cast< SampleSarImport* >( context )->m_folder );
		};
		sources.m_plan = []( void* context, const std::vector< sar_import::cfg_file_t >& files ) {
			auto&                                           self = *static_cast< SampleSarImport* >( context );
			const std::vector< custom_actions::step_row_t > rows = custom_actions::step_rows( self.m_config, self.m_options.screen( ).model( ) );
			sar_import::plan_sources_t                      plan;
			plan.m_rows    = &rows;
			plan.m_binding = []( void*, std::int32_t code ) -> const char* {
				return code == settings::key_named( "E" ) ? "+use" : nullptr;
			};
			plan.m_conditional = []( void*, const char* ) {
				return true;
			};
			return sar_import::plan_setup( self.m_folder, files, plan );
		};
		sources.m_apply = []( void*, const sar_import::plan_t&, sar_import::applied_t&, std::string& error ) {
			error = "The sandbox only shows the review; the game applies it.";
			return false;
		};
		return m_screen.install( sources ) && m_screen.open( );
	}
}
