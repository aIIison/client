#include "sample_load_rules.h"

#include "game_options/game_options_screen.h"

#include <cstring>

namespace p2sr::sandbox {
	namespace {
		using custom_actions::step_kind_t;
		using load_rules::row_rule_t;
		using load_rules::rule_t;
		using load_rules::step_t;

		rule_t sample_rule( std::vector< std::string > maps, settings::condition_t where, const char* category, step_kind_t kind, const char* row, const char* value ) {
			rule_t rule;
			rule.m_maps     = std::move( maps );
			rule.m_where    = where;
			rule.m_category = category;
			rule.m_step     = { kind, row, value };
			return rule;
		}

		// the sample's practice_only rows: the Practice section's tools and tuning.
		row_rule_t sample_row_rule( void*, const step_t& step ) {
			return std::strncmp( step.m_row.c_str( ), "tool_", 5 ) == 0 || std::strncmp( step.m_row.c_str( ), "practice_", 9 ) == 0 ? row_rule_t::practice_only : row_rule_t::free;
		}
	}

	SampleLoadRules::SampleLoadRules( Ui& ui, Config& config, settings::SettingsScreen& settings, SampleGameOptions& options )
	    : m_ui( ui ), m_config( config ), m_settings( settings ), m_options( options ) {
	}

	bool SampleLoadRules::start( const std::string& state ) {
		using namespace settings::only_in;
		if( !m_rules.install( m_config ) )
			return false;

		// a frame cap on the two long falls, a dot crosshair in coop, a
		// quieter challenge mode, a SLA run's chapter splits and a timescale
		// for the practice of one chamber.
		const bool added = m_rules.add( sample_rule( { "sp_a2_bts6", "sp_a3_00" }, anywhere, "", step_kind_t::option, "fps_max", "30" ) ) &&
		                   m_rules.add( sample_rule( { }, coop, "", step_kind_t::setting, "crosshair_style", "dot" ) ) &&
		                   m_rules.add( sample_rule( { }, challenge_mode, "", step_kind_t::option, "volume", "20" ) ) &&
		                   m_rules.add( sample_rule( { }, anywhere, "sp_sla", step_kind_t::setting, "fullgame_chapter_splits", "1" ) ) &&
		                   m_rules.add( sample_rule( { "sp_a2_bridge_intro", "sp_a2_laser_stairs", "sp_a2_catapult_intro", "sp_a2_trust_fling" }, anywhere, "", step_kind_t::setting, "practice_timescale", "0.5" ) );

		load_rules::page_sources_t sources{ };
		sources.m_ui       = &m_ui;
		sources.m_settings = &m_settings;
		sources.m_rules    = &m_rules;
		sources.m_context  = this;
		sources.m_rows     = []( void* context ) {
            auto&                           self  = *static_cast< SampleLoadRules* >( context );
            game_options::GameOptionsModel& model = self.m_options.screen( ).model( );
            model.refresh( );
            return custom_actions::step_rows( self.m_config, model );
		};
		sources.m_row_rule = &sample_row_rule;
		sources.m_run_mode = []( void* ) {
			return true;
		};
		if( !added || !m_page.install( sources ) )
			return false;

		m_page.refresh( );
		if( state == "settings" )
			return true;
		if( !m_page.open( ) )
			return false;

		if( state == "editor" || state == "maps" )
			m_page.edit( 0 );
		// a choice's value, and the category, in their dropdowns.
		if( state == "choice" ) {
			m_page.edit( 1 );
			m_page.dropdown( ).open( load_rules::LoadRulesPage::value_list );
		}
		if( state == "category" ) {
			m_page.edit( 3 );
			m_page.dropdown( ).open( load_rules::LoadRulesPage::category_list );
		}
		if( state == "maps" ) {
			m_page.open_maps( );
			m_page.search_maps( "chapter 5" );
		}
		// New rule, the search narrowed, a Practice mode only row refused.
		if( state == "new" ) {
			m_page.add( );
			m_page.search( "scale" );
			for( std::size_t index = 0; index < m_page.pick_count( ); ++index ) {
				if( m_page.picks( )[ index ].m_refused ) {
					m_page.pick( static_cast< std::size_t >( m_page.picks( )[ index ].m_index ) );
					break;
				}
			}
		}
		return true;
	}
}
