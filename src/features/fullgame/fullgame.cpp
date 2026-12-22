#include "fullgame.h"

#include "clock.h"
#include "console.h"
#include "cm_maps.h"
#include "game_maps.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::fullgame {
	namespace {
		// the category setting's choices, labelled with the categories' names:
		// every category that isn't experimental, then the experimental ones
		// while fullgame_experimental is on (a null id ends the list,
		// core/config.h). The Config reads it live, so it lives as long as
		// the program.
		std::array< setting_choice_t, category_count > category_choices{ };

		void offer_categories( bool experimental ) noexcept {
			std::size_t count = 0;
			for( const category_t& category : categories )
				if( !category.m_experimental || experimental )
					category_choices[ count++ ] = { category.m_id, category.m_name };
			while( count < category_choices.size( ) )
				category_choices[ count++ ] = { };
		}

		// the start setting's choices, labelled with their names.
		constexpr auto start_choice_items = []( ) {
			std::array< setting_choice_t, start_choice_count > items{ };
			for( std::size_t index = 0; index < start_choice_count; ++index )
				items[ index ] = { start_choices[ index ].m_id, start_choices[ index ].m_name };
			return items;
		}( );

		// the end rule a map has in this category, or -1.
		std::int32_t end_rule_on( const category_t& category, const char* map ) noexcept {
			for( std::size_t index = 0; index < category.m_end_count; ++index ) {
				if( std::strcmp( category.m_ends[ index ].m_map, map ) == 0 )
					return static_cast< std::int32_t >( index );
			}

			return -1;
		}
	}

	const category_t* find_category( const char* id, bool experimental ) noexcept {
		for( const category_t& category : categories ) {
			if( equal_without_case( category.m_id, id ) )
				return !category.m_experimental || experimental ? &category : nullptr;
		}

		return nullptr;
	}

	const start_choice_t* find_start_choice( const char* id ) noexcept {
		for( const start_choice_t& choice : start_choices ) {
			if( equal_without_case( choice.m_id, id ) )
				return &choice;
		}

		return nullptr;
	}

	const rule_t& start_rule( const category_t& category, const start_choice_t& choice ) noexcept {
		return category.m_start_choice ? choice.m_rule : category.m_start;
	}

	std::int32_t start_ticks( const category_t& category, const start_choice_t& choice ) noexcept {
		return category.m_start_choice ? choice.m_ticks : category.m_start_ticks;
	}

	start_plan_t start_plan( const category_t& category, const start_choice_t& choice ) noexcept {
		const char* save = category.m_start_choice ? choice.m_save : nullptr;
		return { save ? nullptr : category.m_first_map, save, category.m_session };
	}

	bool load_line( const char* save, char* out, std::size_t size ) noexcept {
		if( !save || !save[ 0 ] || !out || size == 0 || std::strpbrk( save, ";\"\r\n" ) )
			return false;

		const int written = std::snprintf( out, size, "sv_bonus_challenge 0; load %s", save );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	void store_category( const category_t& category, char* out, std::size_t size,
	                     const chapter_setup_t& setup ) noexcept {
		if( out && size > 0 )
			std::snprintf( out, size, "fullgame:%s%s%s", category.m_id, setup.m_betsrighter ? "_bets" : "",
			               setup.m_fly ? "_fly" : "" );
	}

	chapter_setup_t Timer::setup( ) const noexcept {
		const Config* config = m_sources.m_config;
		const bool    bets   = !config || m_betsrighter_setting == invalid_setting ||
		                  config->toggle( m_betsrighter_setting );
		const bool fly = !config || m_fly_setting == invalid_setting || config->toggle( m_fly_setting );
		return chapter_setup( *m_category, bets, fly );
	}

	chapter_setup_t chapter_setup( const category_t& category, bool betsrighter, bool fly ) noexcept {
		// a chapter category starts on its chapter's first map; a full game
		// starts in chapter 1, and coop has neither.
		const std::uint8_t chapter = category.m_coop ? 0 : map_chapter( category.m_first_map );
		return { betsrighter && chapter >= 2 && chapter <= 9, fly && chapter == 9 };
	}

	std::uint8_t map_chapter( const char* map ) noexcept {
		if( const cm_map_t* chamber = find_cm_map( map ) )
			return chamber->m_chapter;
		const transition_map_t* transition = find_transition_map( map );

		return transition ? transition->m_chapter : 0;
	}

	void map_split_name( const char* map, char* out, std::size_t size ) noexcept {
		const cm_map_t*         chamber    = find_cm_map( map );
		const transition_map_t* transition = chamber ? nullptr : find_transition_map( map );
		copy_text( out, size, chamber ? chamber->m_name : transition ? transition->m_name : map );
	}

	void chapter_split_name( std::uint8_t chapter, bool coop, const char* first_map, char* out,
	                         std::size_t size ) noexcept {
		const char* name = cm_chapter_name( coop ? cm_mode_t::coop : cm_mode_t::single_player, chapter );
		if( name )
			copy_text( out, size, name );
		else
			map_split_name( first_map, out, size );
	}

	void unique_split_name( const timer::live_split_t* splits, std::size_t count, const char* name, char* out,
	                        std::size_t size ) noexcept {
		const auto taken = [ & ]( const char* candidate ) {
			for( std::size_t index = 0; index < count; ++index ) {
				if( std::strncmp( splits[ index ].m_split.m_name, candidate, max_store_split_name ) == 0 )
					return true;
			}
			return false;
		};

		copy_text( out, size, name );
		for( int number = 2; taken( out ) && number <= static_cast< int >( max_store_splits ) + 1; ++number )
			std::snprintf( out, size, "%s (%d)", name, number );
	}

	triggers::trigger_set_t rule_set( const rule_t& rule ) {
		triggers::trigger_set_t set;
		set.m_name           = "fullgame";
		set.m_maps           = { rule.m_map };
		set.m_default_action = triggers::action_t::start;

		triggers::rule_t matched;
		matched.m_name = "rule";
		if( rule.m_kind == rule_kind_t::entity ) {
			matched.m_kind          = triggers::rule_kind_t::entity;
			matched.m_target_name   = rule.m_target_name ? rule.m_target_name : "";
			matched.m_input_name    = rule.m_input_name ? rule.m_input_name : "";
			matched.m_has_parameter = rule.m_parameter != nullptr;
			if( rule.m_parameter )
				matched.m_parameter = rule.m_parameter;
		} else {
			matched.m_kind = rule.m_kind == rule_kind_t::load ? triggers::rule_kind_t::load
			                                                  : triggers::rule_kind_t::end;
		}
		set.m_rules.push_back( matched );

		return set;
	}

	// ---- Timer ------------------------------------------------------------------

	Timer::~Timer( ) {
		remove( );
	}

	bool Timer::install( const fullgame_sources_t& sources ) {
		if( !sources.m_events )
			return false;

		remove( );
		m_sources = sources;
		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		// a matched rule reaches the timer through the matcher's start call.
		// a coop guest's rules don't run (as in SAR): its run is the host's.
		const auto matched = []( void* context, std::int32_t tick ) {
			auto& matcher = *static_cast< rule_matcher_t* >( context );
			if( matcher.m_timer->m_guest )
				return;
			// a coop course's load rule fires at the level's resume instead (on_coop_resume).
			if( matcher.m_start && matcher.m_timer->start_at_resume( ) )
				return;
			if( matcher.m_start )
				matcher.m_timer->start( tick );
			else
				matcher.m_timer->end_rule( matcher.m_end, tick );
		};
		m_start_matcher.m_timer = m_end_matcher.m_timer = this;
		m_start_matcher.m_start                         = true;
		triggers::listener_t start_listener{ };
		start_listener.m_start   = matched;
		start_listener.m_context = &m_start_matcher;
		triggers::listener_t end_listener{ };
		end_listener.m_start   = matched;
		end_listener.m_context = &m_end_matcher;

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< map_loaded_event_t >(
                               []( void* context, const map_loaded_event_t& event ) {
                                   static_cast< Timer* >( context )->on_map_loaded( event.m_map );
                               },
                               this ) &&
		                   events.add_listener< level_start_event_t >(
		                       []( void* context, const level_start_event_t& event ) {
			                       static_cast< Timer* >( context )->on_level_start( event.m_tick );
		                       },
		                       this ) &&
		                   events.add_listener< player_spawn_event_t >(
		                       []( void* context, const player_spawn_event_t& event ) {
			                       static_cast< Timer* >( context )->on_player_spawn( event.m_player );
		                       },
		                       this ) &&
		                   events.add_listener< level_end_event_t >(
		                       []( void* context, const level_end_event_t& event ) {
			                       static_cast< Timer* >( context )->on_level_end( event.m_tick );
		                       },
		                       this ) &&
		                   events.add_listener< demo_start_event_t >(
		                       []( void* context, const demo_start_event_t& event ) {
			                       static_cast< Timer* >( context )->on_demo_start( event.m_tick );
		                       },
		                       this ) &&
		                   events.add_listener< coop_level_resume_event_t >(
		                       []( void* context, const coop_level_resume_event_t& event ) {
			                       static_cast< Timer* >( context )->on_coop_resume( event.m_tick );
		                       },
		                       this ) &&
		                   events.add_listener< coop_level_transition_event_t >(
		                       []( void* context, const coop_level_transition_event_t& event ) {
			                       static_cast< Timer* >( context )->on_coop_transition( event.m_tick );
		                       },
		                       this ) &&
		                   events.add_listener< mode_changed_event_t >(
		                       []( void* context, const mode_changed_event_t& event ) {
			                       static_cast< Timer* >( context )->on_mode( event.m_mode );
		                       },
		                       this ) &&
		                   events.add_listener< frame_event_t >(
		                       []( void* context, const frame_event_t& event ) {
			                       static_cast< Timer* >( context )->on_frame( *event.m_state, event.m_frame_time );
		                       },
		                       this ) &&
		                   m_start_matcher.m_matcher.install( events, start_listener ) &&
		                   m_end_matcher.m_matcher.install( events, end_listener );
		if( !added ) {
			remove( );
			return false;
		}

		if( Config* config = m_sources.m_config ) {
			const auto setting = [ & ]( const setting_info_t& info ) {
				const setting_id_t existing = config->find( info.m_name );
				return existing != invalid_setting ? existing : config->add( info );
			};
			offer_categories( false );
			m_category_setting =
			    setting( { category_setting, "client", "Fullgame", "Category",
			               "The category runs are timed and kept under.", setting_type_t::choice, 0.0, 0.0, 0.0,
			               default_category, category_choices.data( ), category_choices.size( ) } );
			m_chapters_setting = setting( { chapter_splits_setting, "client", "Fullgame", "Split per chapter",
			                                "Splits once per chapter instead of on every map change.",
			                                setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			m_experimental_setting =
			    setting( { experimental_setting, "client", "Fullgame", "Experimental categories",
			               "Adds Single Player SLA and its chapters to the categories. Menuing is timed there, and the "
			               "client's own menu makes those times differ from the stock game's.",
			               setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
			m_start_setting = setting( { start_setting, "client", "Fullgame", "Single player start",
			                             "How Single Player and chapter 1 runs start: a new game, or the Container "
			                             "Ride or Vault save with the time the rules give it.",
			                             setting_type_t::choice, 0.0, 0.0, 0.0, default_start,
			                             start_choice_items.data( ), start_choice_items.size( ) } );
			// on by default, as srconfigs has them.
			m_betsrighter_setting =
			    setting( { betsrighter_setting, "client", "Fullgame", "Chapter runs start with betsrighter",
			               "Chapters 2 to 9 start as a full game run carries on: the player takes no damage. A board "
			               "variable on speedrun.com.",
			               setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			m_fly_setting = setting( { fly_setting, "client", "Fullgame", "Chapter 9 starts with crouch fly",
			                           "Chapter 9 starts with the funnel crouch fly carried over from Repulsion "
			                           "Polarity. A board variable on speedrun.com.",
			                           setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			m_listening   = config->add_listener( &on_setting, this );
		}
		read_settings( );

		return true;
	}

	void Timer::remove( ) {
		m_start_matcher.m_matcher.remove( );
		m_end_matcher.m_matcher.remove( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( &on_setting, this );
		m_listening    = false;
		m_sources      = { };
		m_state        = timer::timer_state_t::idle;
		m_ticks        = 0;
		m_following    = false;
		m_follow_set   = false;
		m_counting     = false;
		m_end_pending  = false;
		m_resumed      = false;
		m_transitioned = false;
		m_watching     = false;
		m_watch_poll   = nullptr;
	}

	void Timer::on_setting( void* context, setting_id_t setting ) {
		auto* timer = static_cast< Timer* >( context );
		if( setting == timer->m_category_setting || setting == timer->m_chapters_setting ||
		    setting == timer->m_experimental_setting || setting == timer->m_start_setting ||
		    setting == timer->m_betsrighter_setting || setting == timer->m_fly_setting )
			timer->read_settings( );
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

	bool Timer::reset_run( ) {
		if( m_state != timer::timer_state_t::running || m_following )
			return false;

		end( attempt_result_t::reset, m_ticks );
		return true;
	}

	bool Timer::set_category( const char* id, bool experimental ) {
		const category_t* category = find_category( id, experimental );
		if( !category )
			return false;

		// a followed run keeps the host's category; follow_stop reads the
		// setting again.
		if( m_following && m_state == timer::timer_state_t::running )
			return true;
		if( category != m_category && m_state == timer::timer_state_t::running )
			end( attempt_result_t::reset, m_ticks );
		// the comparison (PB splits, golds, the sum of best) is the new
		// category's from now on, not the last run's category's.
		const bool changed = category != m_category;
		m_category         = category;
		apply_rules( );
		if( changed && !m_watching )
			load_comparison( setup( ) );
		return true;
	}

	const char* Timer::problem( ) const noexcept {
		if( m_guest && !m_following )
			return "a coop guest's rules don't run, so runs start and end only when a host on the client sends its run "
			       "(coop link)";
		if( m_sources.m_events && !m_sources.m_events->available( event_t::entity_input ) && !m_following )
			return "entity inputs unavailable, so runs can't start or end (a coop guest doesn't see them) unless a "
			       "host on the client sends its run (coop link)";

		return nullptr;
	}

	// the matchers hold the rules of the map that is loaded; loading a set
	// may allocate, which is fine once per map.
	void Timer::apply_rules( ) {
		const category_t& category = *m_category;
		const rule_t&     start    = start_rule( category, *m_start_choice );
		if( m_map[ 0 ] && std::strcmp( start.m_map, m_map ) == 0 )
			m_start_matcher.m_matcher.set( rule_set( start ), m_coop, nullptr );
		else
			m_start_matcher.m_matcher.clear( );

		// a map end rule is the timer's own (on_level_end): the matcher
		// can't tell a map change from a death's reload.
		const std::int32_t end = m_map[ 0 ] ? end_rule_on( category, m_map ) : -1;
		if( end >= 0 && category.m_ends[ static_cast< std::size_t >( end ) ].m_kind != rule_kind_t::end ) {
			m_end_matcher.m_end = static_cast< std::size_t >( end );
			m_end_matcher.m_matcher.set( rule_set( category.m_ends[ m_end_matcher.m_end ] ), m_coop, nullptr );
		} else {
			m_end_matcher.m_matcher.clear( );
		}
	}

	void Timer::on_map_loaded( const char* map ) {
		// coming back to the same map (a death, a save load) is no map change.
		const bool changed = std::strcmp( m_map, map ? map : "" ) != 0;
		copy_text( m_map, map );
		apply_rules( );

		// a chapter's first map with no run going: the run that starts here
		// gets its setups once the player spawns in it. never mid-run.
		m_setup_pending = m_state != timer::timer_state_t::running && !m_following && m_map[ 0 ] &&
		                  std::strcmp( m_map, m_category->m_first_map ) == 0 && setup( ).any( );

		// the map an end rule waited on ended with a change to another map.
		const bool ended = m_end_pending && changed && m_map[ 0 ];
		m_end_pending    = false;
		if( ended && m_state == timer::timer_state_t::running && !m_following ) {
			end_fired( m_end_pending_index, m_end_pending_ticks );
			if( m_state != timer::timer_state_t::running )
				return;
		}

		if( m_state != timer::timer_state_t::running || !m_map[ 0 ] || !changed || m_following )
			return;

		// a run never comes back to its first map from another one: that is a
		// new game, so the run ends as a reset and the start rule begins the
		// next one.
		const std::int32_t at = m_level_ticks + extra_ticks( );
		if( std::strcmp( m_map, m_category->m_first_map ) == 0 ) {
			end( attempt_result_t::reset, at );
			return;
		}

		map_split( m_map, at );
	}

	// the autosplitter: a new map ends the split, or a new chapter does.
	void Timer::map_split( const char* map, std::int32_t ticks ) {
		if( m_chapter_splits ) {
			const std::uint8_t chapter = map_chapter( map );
			if( chapter == 0 || chapter == m_segment_chapter )
				return;

			segment_split( ticks );
			m_segment_chapter = chapter;
		} else {
			segment_split( ticks );
		}
		copy_text( m_segment_map, map );
	}

	// the player's spawn comes a tick after the level starts and sets its
	// damage mode afresh, so the setups go after it.
	void Timer::on_player_spawn( std::int32_t player ) {
		if( !m_setup_pending || player != 0 )
			return;

		m_setup_pending = false;
		give_setup( );
	}

	void Timer::on_level_start( std::int32_t tick ) {

		// a followed run counts from the host's count for this level when it
		// came during the load, else from here on the guest's own until it does.
		if( m_following && m_state == timer::timer_state_t::running ) {
			const bool host = m_follow_set && std::strcmp( m_follow_map, m_map ) == 0;
			follow_count( host ? m_follow_ticks : m_ticks, host ? m_follow_tick : tick );
		}

		// a run that a rule started before the level did counts from its
		// rule. a coop level by the rules counts from its resume instead,
		// which can come before or after this.
		if( !m_in_level && !coop_rules( ) ) {
			m_level_base = tick;
			m_in_level   = true;
		}
		m_load_tail = true;
	}

	void Timer::on_level_end( std::int32_t tick ) {
		// the next level gets its own resume and transition. a coop level
		// left without its transition (a restart, a disconnect) stops
		// counting here, as any level does.
		m_resumed      = false;
		m_transitioned = false;

		// a followed run stops counting until the next level; the host's
		// count for the level that ended is done with.
		if( m_following && m_state == timer::timer_state_t::running ) {
			if( m_in_level && m_counting )
				m_ticks = followed_ticks( tick );
			m_counting = false;
			if( std::strcmp( m_follow_map, m_map ) == 0 )
				m_follow_set = false;
			m_in_level = false;
			return;
		}

		if( m_state == timer::timer_state_t::running && m_in_level ) {
			m_level_ticks += elapsed( tick );
			m_ticks = m_level_ticks + extra_ticks( );
			// what the run counted paused on Wakeup, for verifiers.
			if( m_wakeup_paused_seconds > 0.0 && std::strcmp( m_map, wakeup_map ) == 0 )
				console_print( "[p2sr] fullgame: %d paused ticks on sp_a1_wakeup are timed (the run's time %d ticks)\n",
				               static_cast< int >( wakeup_paused_ticks( ) ), static_cast< int >( m_ticks ) );
		}
		m_in_level = false;

		// a map end rule's map ended: the run ends here once the next map
		// turns out to be another one (on_map_loaded).
		const std::int32_t end =
		    m_state == timer::timer_state_t::running && m_map[ 0 ] && !m_guest ? end_rule_on( *m_category, m_map ) : -1;
		if( end >= 0 && m_category->m_ends[ static_cast< std::size_t >( end ) ].m_kind == rule_kind_t::end ) {
			m_end_pending       = true;
			m_end_pending_index = static_cast< std::size_t >( end );
			m_end_pending_ticks = m_ticks;
		}
	}

	void Timer::on_demo_start( std::int32_t tick ) {
		// the rules time a run by its demos, and a recording that begins with
		// the level has its first tick a few ticks after the level start (the
		// recorder waits for a full update): those ticks are in no demo, so
		// the level counts from the demo's first tick. a followed run is the
		// host's time, and a coop level by the rules counts from its resume.
		if( m_state == timer::timer_state_t::running && !m_following && !coop_rules( ) && m_in_level &&
		    tick > m_level_base )
			m_level_base = tick;
	}

	void Timer::on_coop_resume( std::int32_t tick ) {
		const bool first = !m_resumed;
		m_resumed        = true;
		if( first )
			m_resume_tick = tick;

		// a followed level held for its resume counts from here on, unless the host's resume came first.
		if( m_following ) {
			if( first && m_state == timer::timer_state_t::running && m_in_level && !m_transitioned )
				follow_count( m_count_ticks, m_count_tick );
			return;
		}
		if( m_transitioned || !coop_rules( ) )
			return;

		// a course's load rule starts the run here (start counts from its tick).
		if( m_state != timer::timer_state_t::running ) {
			if( start_at_resume( ) && std::strcmp( start_rule( *m_category, *m_start_choice ).m_map, m_map ) == 0 )
				start( tick );
			return;
		}

		if( !m_in_level ) {
			m_level_base = tick;
			m_in_level   = true;
		}
	}

	void Timer::on_coop_transition( std::int32_t tick ) {
		m_transitioned = true;

		// a followed run holds the time until the host's split.
		if( m_following ) {
			if( m_state == timer::timer_state_t::running && m_in_level && m_counting )
				m_ticks = followed_ticks( tick );
			m_counting = false;
			return;
		}
		if( !coop_rules( ) )
			return;

		if( m_state == timer::timer_state_t::running && m_in_level ) {
			m_level_ticks += elapsed( tick );
			m_ticks = m_level_ticks + extra_ticks( );
		}
		m_in_level = false;
	}

	bool Timer::coop_events( ) const noexcept {
		const Events* events = m_sources.m_events;
		return events && events->available( event_t::coop_level_resume ) &&
		       events->available( event_t::coop_level_transition );
	}

	bool Timer::coop_rules( ) const noexcept {
		return m_category->m_coop && !m_challenge_mode && !m_guest && !m_following && coop_events( );
	}

	// the coop course categories start on their first map's load, which the
	// rules take as the level's resume.
	bool Timer::start_at_resume( ) const noexcept {
		return coop_rules( ) && start_rule( *m_category, *m_start_choice ).m_kind == rule_kind_t::load;
	}

	void Timer::on_mode( run_mode_t mode ) {
		// a run that touched practice mode is never a PB.
		m_practice_mode = mode == run_mode_t::practice;
		if( m_state == timer::timer_state_t::running )
			m_practice = m_practice || m_practice_mode;
	}

	void Timer::on_frame( const game_state_t& state, float frame_time ) {
		if( state.m_interval_per_tick > 0.0f )
			m_interval = state.m_interval_per_tick;
		m_challenge_mode = state.m_challenge_mode;
		m_coop           = state.m_coop_role != coop_role_t::none;
		m_guest          = state.m_coop_role == coop_role_t::guest;
		if( m_watching ) {
			follow_watch( state );
			return;
		}
		if( m_state != timer::timer_state_t::running )
			return;

		// the badge while a map is played; loads are left out, as run mode
		// leaves them out of what a run had (Solo Co-op's sv_cheats can't
		// be told apart between maps).
		if( m_sources.m_not_legal && state.m_map[ 0 ] && !state.m_loading )
			m_not_legal |= m_sources.m_not_legal( m_sources.m_not_legal_context );

		// a followed run is the host's time: only in-level ticks from its
		// count, whatever the guest's own loads and settings.
		if( m_following ) {
			if( m_in_level && m_counting )
				m_ticks = followed_ticks( state.m_tick );
			return;
		}

		// ticks within a level; between levels, nothing unless loads count
		// (load_removal off) or the category times the menu. the frame after
		// a level start still spans the end of the load.
		const bool menu    = !state.m_map[ 0 ] && !state.m_loading;
		const bool between = !m_in_level || m_load_tail;
		if( between && ( !m_load_removal || ( menu && m_category->m_menu_timed ) ) && frame_time > 0.0f )
			m_extra_seconds += frame_time;
		// paused on sp_a1_wakeup in a single player run: the rules time it.
		// paused ticks don't move the game's tick, so the frame
		// time counts, as for a load; anywhere else a pause adds nothing.
		else if( !between && state.m_paused && !state.m_loading && !m_category->m_coop && frame_time > 0.0f &&
		         std::strcmp( state.m_map, wakeup_map ) == 0 ) {
			m_extra_seconds += frame_time;
			m_wakeup_paused_seconds += frame_time;
		}
		m_load_tail = false;

		// the live time holds still rather than step back when a level's
		// count moves to its demo's first tick (on_demo_start).
		m_ticks = std::max( m_ticks, m_level_ticks + ( m_in_level ? elapsed( state.m_tick ) : 0 ) + extra_ticks( ) );
	}

	std::int32_t Timer::elapsed( std::int32_t tick ) const noexcept {
		return tick > m_level_base ? tick - m_level_base : 0;
	}

	std::int32_t Timer::extra_ticks( ) const noexcept {
		return m_interval > 0.0f ? static_cast< std::int32_t >(
		                               std::llround( m_extra_seconds / static_cast< double >( m_interval ) ) )
		                         : 0;
	}

	std::int32_t Timer::wakeup_paused_ticks( ) const noexcept {
		return m_interval > 0.0f ? static_cast< std::int32_t >(
		                               std::llround( m_wakeup_paused_seconds / static_cast< double >( m_interval ) ) )
		                         : 0;
	}

	std::int32_t Timer::followed_ticks( std::int32_t tick ) const noexcept {
		return m_count_ticks + ( tick > m_count_tick ? tick - m_count_tick : 0 );
	}

	// the guest's own resume may never come when the game can't fire it.
	bool Timer::follow_holds( ) const noexcept {
		return m_following && m_category->m_coop && !m_challenge_mode && coop_events( );
	}

	// a host count from before the level's resume (its level start) counts
	// from the resume, where the host's time stood still until.
	void Timer::follow_count( std::int32_t ticks, std::int32_t tick ) {
		const bool hold = follow_holds( );
		m_count_ticks   = ticks;
		m_count_tick    = hold && m_resumed ? std::max( tick, m_resume_tick ) : tick;
		m_counting      = !hold || m_resumed;
		if( !m_counting )
			m_ticks = ticks;
	}

	void Timer::start( std::int32_t tick ) {
		// a start rule only starts a run that isn't going (SAR's START): a
		// death or a save reload on the first map fires it again. starting
		// over is the reset key's, and coming back to the first map from
		// another one ends the run (on_map_loaded). a followed run starts
		// and ends with the host's.
		if( m_state == timer::timer_state_t::running || m_watching || !m_enabled.load( std::memory_order_relaxed ) )
			return;

		m_following   = false;
		m_follow_set  = false;
		m_counting    = false;
		m_end_pending = false;

		// the rules time a save start, and chapter 6, from a fixed time. the
		// setups chosen now are the run's variant.
		const std::int32_t at   = start_ticks( *m_category, *m_start_choice );
		m_run_setup             = setup( );
		m_state                 = timer::timer_state_t::running;
		m_ticks                 = at;
		m_level_ticks           = at;
		m_extra_seconds         = 0.0;
		m_wakeup_paused_seconds = 0.0;
		m_in_level              = !coop_rules( ) ||
		             ( m_resumed && !m_transitioned );  // a coop level before its resume counts from it
		m_level_base  = tick;
		m_load_tail   = false;
		m_split_count = 0;
		m_ends_fired  = 0;
		m_started_at  = m_sources.m_unix_time ? m_sources.m_unix_time( ) : 0;
		m_practice    = m_practice_mode;
		m_not_legal   = 0;
		m_run_coop    = m_coop;
		copy_text( m_segment_map, m_map );
		m_segment_chapter = map_chapter( m_map );

		load_comparison( m_run_setup );

		if( m_sources.m_events ) {
			char key[ max_store_category ];
			store_category( *m_category, key, sizeof( key ), m_run_setup );
			m_sources.m_events->dispatch(
			    timer_start_event_t{ timer_kind_t::fullgame, m_category->m_first_map, key, tick } );
		}
	}

	// the comparison comes from the store's cache: read once as a run
	// starts, never per tick.
	void Timer::load_comparison( const chapter_setup_t& setup ) {
		m_pb_ticks       = no_time;
		m_pb_split_count = 0;
		m_gold_count     = 0;
		if( Store* store = m_sources.m_store ) {
			char key[ max_store_category ];
			store_category( *m_category, key, sizeof( key ), setup );
			chamber_stats_t stats{ };
			if( store->chamber( m_category->m_first_map, key, stats ) )
				m_pb_ticks = stats.m_pb_ticks;
			m_pb_split_count = store->pb_splits( m_category->m_first_map, key, m_pb_splits.data( ),
			                                     m_pb_splits.size( ) );
			m_gold_count     = store->gold_splits( m_category->m_first_map, key, m_golds.data( ), m_golds.size( ) );
		}
	}

	bool Timer::watch( watched_poll_fn_t poll, void* context, const watch_bounds_t& bounds ) {
		if( !installed( ) || !poll || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		if( m_state == timer::timer_state_t::running ) {
			m_following = false;
			end( attempt_result_t::reset, m_ticks );
		}
		m_state         = timer::timer_state_t::idle;
		m_watching      = true;
		m_watch_poll    = poll;
		m_watch_context = context;
		m_watch_bounds  = bounds;
		m_ticks         = 0;
		load_comparison( setup( ) );

		// every demo's split, from a replay through them all and the end's.
		m_watch_splits.assign( bounds.m_times.size( ), no_time );
		replay_watch( bounds.m_times.size( ) );
		const std::size_t splits = m_split_count;
		if( m_watch_end != no_time )
			segment_split( bounds.m_start_ticks + m_watch_end );
		if( m_split_count > splits )
			m_watch_splits[ static_cast< std::size_t >( bounds.m_end_demo ) ] =
			    m_splits[ m_split_count - 1 ].m_split.m_ticks;
		m_watch_map[ 0 ] = '\0';
		m_watch_end      = no_time;
		m_watch_ended    = false;
		m_watch_demo     = static_cast< std::size_t >( -1 );  // so demo 0 comes next
		m_split_count    = 0;
		return true;
	}

	void Timer::stop_watching( ) {
		if( !m_watching )
			return;

		m_watching    = false;
		m_watch_poll  = nullptr;
		m_ticks       = 0;
		m_split_count = 0;
	}

	// the watched run while a demo shows: a new map splits where its demo
	// begins, as the live run splits on a map change,
	// and its end splits and holds the final time, as the live run's end
	// rule does. a seek back before the end takes the final split back.
	void Timer::follow_watch( const game_state_t& state ) {
		watched_t run{ };
		if( !m_watch_poll( m_watch_context, run ) ) {
			stop_watching( );
			return;
		}
		if( !state.m_demo_playback || state.m_loading || !state.m_map[ 0 ] )
			return;

		// a jump to any demo but the next: the splits before it.
		if( run.m_demo != m_watch_demo && run.m_demo != m_watch_demo + 1 )
			replay_watch( run.m_demo );
		m_watch_demo = run.m_demo;

		// the run's time where the demo begins (carried) and now (ticks).
		const watch_bounds_t& bounds  = m_watch_bounds;
		const std::int32_t    at      = bounds.m_start_ticks;  // the run's time at the list's tick 0
		std::int32_t          carried = 0;
		std::int32_t          ticks   = run.m_tick;
		if( run.m_demo < bounds.m_times.size( ) ) {
			const demo_time_t& time = bounds.m_times[ run.m_demo ];
			carried                 = time.m_before;
			ticks                   = carried + std::clamp( run.m_tick - time.m_skip, 0, time.m_ticks );
		}
		if( bounds.m_end_demo >= 0 && run.m_demo == static_cast< std::size_t >( bounds.m_end_demo ) )
			m_watch_end = carried + bounds.m_end_tick;
		const bool ended = m_watch_end != no_time && ticks >= m_watch_end - timer::watch_end_ticks;

		if( std::strcmp( m_watch_map, state.m_map ) != 0 )
			watch_map( state.m_map, at + carried, !ended );
		if( ended != m_watch_ended ) {
			m_watch_ended = ended;
			if( ended )
				segment_split( at + m_watch_end );
			else if( m_split_count > 0 )
				--m_split_count;
		}
		m_ticks = at + ( ended ? m_watch_end : ticks );
	}

	// the watched run moves on to map: its first map starts the first
	// segment, a later one splits at ticks when split says.
	void Timer::watch_map( const char* map, std::int32_t ticks, bool split ) {
		if( !m_watch_map[ 0 ] ) {
			copy_text( m_segment_map, map );
			m_segment_chapter = map_chapter( map );
		} else if( split ) {
			map_split( map, ticks );
		}
		copy_text( m_watch_map, map );
	}

	// the watched run's splits up to demo's start, from the demos' maps, as
	// they split when played in order, and its end when demo is past it.
	// each split's time goes to the demo it ends in (watched_split).
	void Timer::replay_watch( std::size_t demo ) {
		const watch_bounds_t& bounds = m_watch_bounds;
		const std::size_t     end    = bounds.m_end_demo >= 0 ? static_cast< std::size_t >( bounds.m_end_demo )
		                                                      : bounds.m_times.size( );
		m_split_count                = 0;
		m_watch_map[ 0 ]             = '\0';
		m_watch_ended                = false;
		m_watch_end = demo > end && end < bounds.m_times.size( ) ? bounds.m_times[ end ].m_before + bounds.m_end_tick
		                                                         : no_time;
		for( std::size_t at = 0; at <= demo && at <= end && at < bounds.m_times.size( ); ++at ) {
			const demo_time_t& time = bounds.m_times[ at ];
			if( time.m_map.empty( ) || time.m_map == m_watch_map )
				continue;
			const std::size_t splits = m_split_count;
			watch_map( time.m_map.c_str( ), bounds.m_start_ticks + time.m_before, true );
			if( m_split_count > splits && at - 1 < m_watch_splits.size( ) )
				m_watch_splits[ at - 1 ] = m_splits[ m_split_count - 1 ].m_split.m_ticks;
		}
	}

	void Timer::give_setup( ) {
		const chapter_setup_t wanted = setup( );
		const char*           why    = "the client can't change the player on this build";
		if( !m_sources.m_give_setup || !m_sources.m_give_setup( m_sources.m_give_context, wanted, why ) )
			console_print( "[p2sr] fullgame: the chapter's setups couldn't be given: %s\n", why );
	}

	void Timer::end_rule( std::size_t index, std::int32_t tick ) {
		if( m_state == timer::timer_state_t::running )
			end_fired( index, m_level_ticks + ( m_in_level ? elapsed( tick ) : 0 ) + extra_ticks( ) );
	}

	// end rule index fired with the run at ticks.
	void Timer::end_fired( std::size_t index, std::int32_t ticks ) {
		if( m_state != timer::timer_state_t::running || index >= m_category->m_end_count || m_following )
			return;

		m_ends_fired |= 1u << index;
		const std::uint32_t every = ( 1u << m_category->m_end_count ) - 1;
		if( m_category->m_every_end && m_ends_fired != every )
			return;

		segment_split( ticks );
		end( attempt_result_t::finished, ticks );
	}

	bool Timer::follow_start( const char* category, std::int32_t tick ) {
		const category_t* found = find_category( category, true );
		if( !installed( ) || !found || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// a new run of the host's resets the one going, followed or not.
		if( m_state == timer::timer_state_t::running ) {
			m_following = false;
			end( attempt_result_t::reset, m_ticks );
		}
		if( found != m_category ) {
			m_category = found;
			apply_rules( );
		}

		// start( ) takes the run to begin in a level, as a rule fires in
		// one; the guest may still be loading.
		const bool in_level = m_in_level;
		start( tick );
		if( m_state != timer::timer_state_t::running )
			return false;

		// the category's start time at the start tick, on the map the host
		// started on. the host's run counts from there: a coop course starts
		// at the host's resume, any other run after it.
		m_in_level  = in_level;
		m_following = true;
		if( m_in_level ) {
			m_resumed     = true;
			m_resume_tick = tick;
		}
		return follow_level( m_level_ticks, tick, m_category->m_first_map );
	}

	bool Timer::follow_level( std::int32_t ticks, std::int32_t tick, const char* map ) {
		if( m_state != timer::timer_state_t::running || !m_following )
			return false;

		m_follow_set   = true;
		m_follow_ticks = ticks;
		m_follow_tick  = tick;
		copy_text( m_follow_map, map );
		if( m_in_level && !m_transitioned && std::strcmp( m_follow_map, m_map ) == 0 )
			follow_count( ticks, tick );

		return true;
	}

	bool Timer::follow_resume( std::int32_t ticks, std::int32_t tick, const char* map ) {
		if( m_state != timer::timer_state_t::running || !m_following )
			return false;

		// the host's resume is the level's, whenever the guest's own comes.
		if( m_in_level && !m_transitioned && std::strcmp( map, m_map ) == 0 ) {
			m_resumed     = true;
			m_resume_tick = tick;
		}
		return follow_level( ticks, tick, map );
	}

	bool Timer::follow_split( const char* name, std::int32_t ticks ) {
		if( m_state != timer::timer_state_t::running || !m_following || !name || !name[ 0 ] )
			return false;

		split( name, ticks );

		// between levels the time stands at the host's.
		if( !m_counting )
			m_ticks = ticks;

		return true;
	}

	bool Timer::follow_stop( std::int32_t ticks, bool finished ) {
		if( m_state != timer::timer_state_t::running || !m_following )
			return false;

		m_counting = false;
		end( finished ? attempt_result_t::finished : attempt_result_t::reset, ticks );
		read_settings( );
		return true;
	}

	// the split that ends the current segment: its map's name, or its chapter's.
	void Timer::segment_split( std::int32_t ticks ) {
		char name[ max_store_split_name ];
		if( m_chapter_splits )
			chapter_split_name( m_segment_chapter, m_category->m_coop, m_segment_map, name, sizeof( name ) );
		else
			map_split_name( m_segment_map, name, sizeof( name ) );
		split( name, ticks );
	}

	void Timer::split( const char* name, std::int32_t ticks ) {
		if( m_split_count >= m_splits.size( ) )
			return;

		timer::live_split_t& live = m_splits[ m_split_count ];
		live                      = { };
		unique_split_name( m_splits.data( ), m_split_count, name, live.m_split.m_name, sizeof( live.m_split.m_name ) );
		live.m_split.m_ticks = ticks;
		live.m_segment       = m_split_count == 0 ? ticks : ticks - m_splits[ m_split_count - 1 ].m_split.m_ticks;

		const split_t* pb   = timer::find_split( m_pb_splits.data( ), m_pb_split_count, live.m_split.m_name );
		const split_t* gold = timer::find_split( m_golds.data( ), m_gold_count, live.m_split.m_name );
		live.m_pb_delta     = pb ? timer::delta( ticks, pb->m_ticks ) : no_time;
		live.m_gold         = gold ? gold->m_ticks : no_time;
		live.m_new_gold     = timer::is_gold( live.m_segment, live.m_gold );
		++m_split_count;

		// fullgame splits come from map or chapter changes, never from split
		// triggers. a watched run's are never sent.
		if( m_sources.m_events && !m_watching )
			m_sources.m_events->dispatch( timer_split_event_t{ timer_kind_t::fullgame, live.m_split.m_name,
			                                                   static_cast< std::int32_t >( m_split_count - 1 ), ticks,
			                                                   live.m_segment, false } );
	}

	std::int32_t Timer::sum_of_best( ) const noexcept {
		// the PB's splits are the route; a first run's own once it finished.
		const std::size_t counted = counts( ) ? m_split_count : 0;
		if( m_pb_split_count > 0 )
			return timer::sum_of_best( m_pb_splits.data( ), m_pb_split_count, m_golds.data( ), m_gold_count,
			                           m_splits.data( ), counted );

		return m_state == timer::timer_state_t::finished
		           ? timer::finished_sum_of_best( m_golds.data( ), m_gold_count, m_splits.data( ), counted )
		           : no_time;
	}

	void Timer::end( attempt_result_t result, std::int32_t ticks ) {
		m_ticks = ticks;
		m_state = result == attempt_result_t::finished ? timer::timer_state_t::finished : timer::timer_state_t::idle;

		// a run the setup kept from counting is never stored: not as a PB,
		// a gold or an attempt, the same as a cm attempt.
		if( Store* store = m_sources.m_store; store && m_not_legal == 0 ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, m_category->m_first_map );
			store_category( *m_category, attempt.m_category, sizeof( attempt.m_category ), m_run_setup );
			attempt.m_result     = result;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = m_started_at;
			attempt.m_coop       = m_run_coop;
			attempt.m_practice   = m_practice;

			std::array< split_t, max_store_splits > splits{ };
			for( std::size_t index = 0; index < m_split_count; ++index )
				splits[ index ] = m_splits[ index ].m_split;
			store->record_attempt( attempt, splits.data( ), m_split_count );
		}

		if( Events* events = m_sources.m_events ) {
			if( result == attempt_result_t::finished )
				events->dispatch(
				    timer_finish_event_t{ timer_kind_t::fullgame, ticks, m_interval,
				                          static_cast< double >( ticks ) * static_cast< double >( m_interval ) } );
			else
				events->dispatch( timer_reset_event_t{ timer_kind_t::fullgame, ticks } );
		}

		if( result == attempt_result_t::reset )
			m_ticks = 0;
	}

	void Timer::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		const char* const states[]{ "idle", "running", "finished" };
		char              time[ 16 ];
		timer::format_time( m_ticks, time, sizeof( time ), m_interval );
		char last[ 112 ]{ };
		if( m_split_count > 0 ) {
			const timer::live_split_t& split = m_splits[ m_split_count - 1 ];
			char                       at[ 16 ];
			timer::format_time( split.m_split.m_ticks, at, sizeof( at ), m_interval );
			std::snprintf( last, sizeof( last ), ", last %s at %s (%d ticks)", split.m_split.m_name, at,
			               static_cast< int >( split.m_split.m_ticks ) );
		}

		char starts[ 80 ]{ };
		if( m_category->m_start_choice )
			std::snprintf( starts, sizeof( starts ), ", start %s", m_start_choice->m_name );
		// a chapter run's setups: the run's while one goes, else the next one's.
		const chapter_setup_t shown = m_state == timer::timer_state_t::running ? m_run_setup : setup( );
		if( shown.any( ) )
			std::snprintf( starts, sizeof( starts ), ", setups%s%s", shown.m_betsrighter ? " betsrighter" : "",
			               shown.m_fly ? " crouch fly" : "" );

		char paused[ 48 ]{ };
		if( m_wakeup_paused_seconds > 0.0 )
			std::snprintf( paused, sizeof( paused ), ", %d paused ticks on Wakeup",
			               static_cast< int >( wakeup_paused_ticks( ) ) );

		char line[ 448 ];
		std::snprintf( line, sizeof( line ),
		               "[p2sr]   fullgame: %s (%s)%s, %s, %s (%d ticks), %u splits%s, split per %s, loads %s%s",
		               m_category->m_name, m_category->m_id, starts,
		               m_watching ? "watching a run's demos" : states[ static_cast< std::size_t >( m_state ) ], time,
		               static_cast< int >( m_ticks ), static_cast< unsigned >( m_split_count ), last,
		               m_chapter_splits ? "chapter" : "map", m_load_removal ? "removed" : "counted", paused );
		print( context, line );
		if( const char* why = problem( ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr]   fullgame: %s", why );
			print( context, line );
		}
		// a followed run's counts are the host's.
		if( m_category->m_coop && !m_following && !coop_events( ) )
			print( context, "[p2sr]   fullgame: coop times aren't exact to the rules: the coop level resume and "
			                "transition events are unavailable, so each level counts from its start to its end, "
			                "transition videos included" );
	}
}
