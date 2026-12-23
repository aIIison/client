#include "fullgame.h"

#include "console.h"
#include "find_or_add.h"

#include <algorithm>
#include <iterator>

// what the player chose for the fullgame timer: its category, its start and a chapter run's setups.
namespace p2sr::fullgame {
	namespace {
		// the category setting's choices, labelled with the categories' names. a null id ends the list. the
		// Config reads it live, so it lives as long as the program.
		std::array< setting_choice_t, category_count > category_choices{ };

		// every category that isn't experimental, and the experimental ones when they are on.
		void offer_categories( bool experimental ) noexcept {
			std::size_t count = 0;

			for( const category_t& category : categories ) {
				if( !category.m_experimental || experimental )
					category_choices[ count++ ] = { category.m_id, category.m_name };
			}

			while( count < category_choices.size( ) )
				category_choices[ count++ ] = { };
		}

		// the start setting's choices, labelled with their names.
		constexpr std::array< setting_choice_t, start_choice_count > list_start_choices( ) noexcept {
			std::array< setting_choice_t, start_choice_count > items{ };

			for( std::size_t index = 0; index < start_choice_count; ++index )
				items[ index ] = { start_choices[ index ].m_id, start_choices[ index ].m_name };

			return items;
		}

		constexpr std::array< setting_choice_t, start_choice_count > start_choice_items = list_start_choices( );

		// what all of the timer's settings share.
		setting_info_t setting_row( const char* name, const char* label, const char* description ) noexcept {
			setting_info_t info{ };
			info.m_name        = name;
			info.m_owner       = "client";
			info.m_section     = "Fullgame";
			info.m_label       = label;
			info.m_description = description;
			info.m_type        = setting_type_t::toggle;

			return info;
		}
	}

	void Timer::add_settings( Config& config ) {
		add_category_settings( config );
		add_chapter_settings( config );

		m_listening = config.add_listener( member_callback< &Timer::on_setting >, this );
	}

	void Timer::add_category_settings( Config& config ) {
		offer_categories( false );

		// what is run.
		setting_info_t category = setting_row( category_setting, "Category",
		                                       "The category runs are timed and kept under." );
		category.m_type         = setting_type_t::choice;
		category.m_default_text = default_category;
		category.m_choices      = category_choices.data( );
		category.m_choice_count = category_choices.size( );
		m_category_setting      = find_or_add( config, category );

		// how it is split.
		const setting_info_t chapter_splits = setting_row( chapter_splits_setting, "Split per chapter",
		                                                   "Splits once per chapter instead of on every map change." );
		m_chapters_setting                  = find_or_add( config, chapter_splits );

		// what else is offered.
		const setting_info_t experimental =
		    setting_row( experimental_setting, "Experimental categories",
		                 "Adds Single Player SLA and its chapters to the categories. Menuing is timed there, and the "
		                 "client's own menu makes those times differ from the stock game's." );
		m_experimental_setting = find_or_add( config, experimental );

		// where it starts.
		setting_info_t start =
		    setting_row( start_setting, "Single player start",
		                 "How Single Player and chapter 1 runs start: a new game, or the Container Ride or Vault save "
		                 "with the time the rules give it." );
		start.m_type         = setting_type_t::choice;
		start.m_default_text = default_start;
		start.m_choices      = start_choice_items.data( );
		start.m_choice_count = start_choice_items.size( );
		m_start_setting      = find_or_add( config, start );
	}

	void Timer::add_chapter_settings( Config& config ) {
		// both are on by default, as srconfigs has them.
		setting_info_t betsrighter =
		    setting_row( betsrighter_setting, "Chapter runs start with betsrighter",
		                 "Chapters 2 to 9 start as a full game run carries on: the player takes no damage. A board "
		                 "variable on speedrun.com." );
		betsrighter.m_default = 1.0;
		m_betsrighter_setting = find_or_add( config, betsrighter );

		// only chapter 9 has this one.
		setting_info_t fly = setting_row( fly_setting, "Chapter 9 starts with crouch fly",
		                                  "Chapter 9 starts with the funnel crouch fly carried over from Repulsion "
		                                  "Polarity. A board variable on speedrun.com." );
		fly.m_default      = 1.0;
		m_fly_setting      = find_or_add( config, fly );
	}

	void Timer::on_setting( setting_id_t setting ) {
		const setting_id_t own[]{ m_category_setting, m_chapters_setting,    m_experimental_setting,
		                          m_start_setting,    m_betsrighter_setting, m_fly_setting };

		if( std::find( std::begin( own ), std::end( own ), setting ) != std::end( own ) )
			read_settings( );
	}

	void Timer::read_settings( ) {
		const Config* config = m_sources.m_config;
		if( !config )
			return;

		// the choices first: the category reads as the default while it isn't offered.
		const bool experimental = config->toggle( m_experimental_setting );
		offer_categories( experimental );

		m_chapter_splits = config->toggle( m_chapters_setting );
		set_start_choice( config->text( m_start_setting ) );
		set_category( config->text( m_category_setting ), experimental );
	}

	bool Timer::set_start_choice( const char* id ) {
		const start_choice_t* choice = find_start_choice( id );
		if( !choice )
			return false;

		// the rule changes for the next run; one going keeps its start.
		if( choice != m_start_choice ) {
			m_start_choice = choice;
			apply_rules( );
		}

		return true;
	}

	bool Timer::set_category( const char* id, bool experimental ) {
		const category_t* category = find_category( id, experimental );
		if( !category )
			return false;

		// a followed run keeps the host's category; follow_stop reads the setting again.
		if( m_following && running( ) )
			return true;

		// a run can't go on in another category.
		const bool changed = category != m_category;
		if( changed && running( ) )
			end( attempt_result_t::reset, m_ticks );

		m_category = category;
		apply_rules( );

		// the PB, its splits and the golds are the new category's from now on.
		if( changed && !m_watching )
			load_comparison( setup( ) );

		return true;
	}

	chapter_setup_t Timer::setup( ) const noexcept {
		const Config* config = m_sources.m_config;

		// without the settings both are on.
		bool betsrighter = true;
		if( config && m_betsrighter_setting != invalid_setting )
			betsrighter = config->toggle( m_betsrighter_setting );

		bool fly = true;
		if( config && m_fly_setting != invalid_setting )
			fly = config->toggle( m_fly_setting );

		return chapter_setup( *m_category, betsrighter, fly );
	}

	void Timer::give_setup( ) {
		const char* why = "the client can't change the player on this build";

		if( !m_sources.m_give_setup || !m_sources.m_give_setup( m_sources.m_give_context, setup( ), why ) )
			console_print( "[p2sr] fullgame: the chapter's setups couldn't be given: %s\n", why );
	}
}
