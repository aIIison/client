#include "load_rules_page.h"

#include "fullgame/fullgame.h"
#include "game_maps.h"
#include "number_steps.h"
#include "screen_input.h"
#include "settings/setting_binds.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace p2sr::load_rules {
	namespace {
		using custom_actions::step_kind_t;
		using custom_actions::step_row_t;
		using custom_actions::value_kind_t;

		constexpr std::int32_t your_rules{ 0 };

		// the maps a summary names before it counts the rest.
		constexpr std::size_t named_maps{ 3 };

		const ui_field_t list_fields[]{
		    { "id", ui_value_t::integer, offsetof( choice_row_t, m_id ), 0 },
		    { "value", ui_value_t::text, offsetof( choice_row_t, m_value ), sizeof( choice_row_t::m_value ) },
		};

		// the category a dropdown place names: 0 Any category, then the
		// Fullgame screen's order.
		std::size_t category_place( const std::string& id ) noexcept {
			for( std::size_t at = 0; !id.empty( ) && at < fullgame::category_count; ++at ) {
				if( equal_without_case( id, fullgame::categories[ at ].m_id ) )
					return at + 1;
			}
			return 0;
		}

		const ui_field_t rule_fields[]{
		    { "index", ui_value_t::integer, offsetof( rule_row_t, m_index ), 0 },
		    { "editing", ui_value_t::toggle, offsetof( rule_row_t, m_editing ), 0 },
		    { "first", ui_value_t::toggle, offsetof( rule_row_t, m_first ), 0 },
		    { "last", ui_value_t::toggle, offsetof( rule_row_t, m_last ), 0 },
		    { "title", ui_value_t::text, offsetof( rule_row_t, m_title ), sizeof( rule_row_t::m_title ) },
		    { "summary", ui_value_t::text, offsetof( rule_row_t, m_summary ), sizeof( rule_row_t::m_summary ) },
		};

		const ui_field_t pick_fields[]{
		    { "index", ui_value_t::integer, offsetof( pick_row_t, m_index ), 0 },
		    { "refused", ui_value_t::toggle, offsetof( pick_row_t, m_refused ), 0 },
		    { "label", ui_value_t::text, offsetof( pick_row_t, m_label ), sizeof( pick_row_t::m_label ) },
		    { "where", ui_value_t::text, offsetof( pick_row_t, m_where ), sizeof( pick_row_t::m_where ) },
		};

		const ui_field_t map_fields[]{
		    { "index", ui_value_t::integer, offsetof( map_row_t, m_index ), 0 },
		    { "checked", ui_value_t::toggle, offsetof( map_row_t, m_checked ), 0 },
		    { "name", ui_value_t::text, offsetof( map_row_t, m_name ), sizeof( map_row_t::m_name ) },
		    { "where", ui_value_t::text, offsetof( map_row_t, m_where ), sizeof( map_row_t::m_where ) },
		};

		bool row_event( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}

		const char* text_argument( const char* const* arguments, std::size_t count, std::size_t index = 0 ) noexcept {
			return index < count && arguments && arguments[ index ] ? arguments[ index ] : "";
		}

		LoadRulesPage& page_of( void* context ) noexcept {
			return *static_cast< LoadRulesPage* >( context );
		}

		// a rule sets a Settings row or a game option, nothing else.
		bool rule_row( const step_row_t& row ) noexcept {
			return row.m_kind == step_kind_t::setting || row.m_kind == step_kind_t::option;
		}

		// an official map's name for its file; null for another map.
		const cm_map_t* official_map( const std::string& file ) noexcept {
			const cm_map_t* maps = game_maps( );
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( equal_without_case( file, maps[ index ].m_file ) )
					return &maps[ index ];
			}

			return nullptr;
		}

		// "Chapter 1: The Courtesy Call", "Course 1: Team Building", as the
		// Fullgame screen names them, so the search finds a chapter's maps.
		std::string chapter_of( const cm_map_t& map ) {
			const bool coop = map.m_mode == cm_mode_t::coop;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode == map.m_mode && chapter.m_number == map.m_chapter )
					return std::string{ coop ? "Course " : "Chapter " } + std::to_string( chapter.m_number ) + ": " + chapter.m_name;
			}

			return coop ? "Coop" : "Single player";
		}

		std::string map_name( const std::string& file ) {
			const cm_map_t* map = official_map( file );
			return map ? map->m_name : file;
		}

		// a number's range, as Settings' rows show it: "45 to 140".
		std::string range_of( const step_row_t& row ) {
			return settings::value_text( row.m_minimum ) + row.m_unit + " to " + settings::value_text( row.m_maximum ) + row.m_unit;
		}

		const fullgame::category_t* category_of( const std::string& id ) noexcept {
			return id.empty( ) ? nullptr : fullgame::find_category( id.c_str( ), true );
		}
	}

	LoadRulesPage::~LoadRulesPage( ) {
		remove( );
	}

	bool LoadRulesPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_rules || !sources.m_rows )
			return false;

		m_sources = sources;
		m_rows.assign( LoadRules::max_rules, rule_row_t{ } );
		m_picks.assign( max_picks, pick_row_t{ } );
		m_maps.assign( game_map_count + LoadRules::max_maps, map_row_t{ } );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "rules", rule_fields, std::size( rule_fields ), m_rows.data( ), sizeof( rule_row_t ), &m_count ) &&
		             ui.bind_list( m_model, "picks", pick_fields, std::size( pick_fields ), m_picks.data( ), sizeof( pick_row_t ), &m_pick_count ) &&
		             ui.bind_list( m_model, "value_list", list_fields, std::size( list_fields ), &m_value_row, sizeof( choice_row_t ), &m_list_count ) &&
		             ui.bind_list( m_model, "category_list", list_fields, std::size( list_fields ), &m_category_row, sizeof( choice_row_t ), &m_list_count ) &&
		             ui.bind_list( m_model, "maps", map_fields, std::size( map_fields ), m_maps.data( ), sizeof( map_row_t ), &m_map_count ) &&
		             ui.bind_integer( m_model, "edit_index", &m_edit_index ) && ui.bind_integer( m_model, "confirm", &m_confirm ) && ui.bind_toggle( m_model, "picking", &m_picking ) &&
		             ui.bind_toggle( m_model, "picking_new", &m_picking_new ) && ui.bind_toggle( m_model, "choosing_maps", &m_choosing_maps ) && ui.bind_toggle( m_model, "more", &m_more ) &&
		             ui.bind_toggle( m_model, "full", &m_full ) && ui.bind_toggle( m_model, "any_map", &m_any_map ) && ui.bind_integer( m_model, "value_kind", &m_value_kind ) &&
		             ui.bind_toggle( m_model, "value_on", &m_value_on ) && ui.bind_toggle( m_model, "missing", &m_missing ) && ui.bind_toggle( m_model, "at_minimum", &m_at_minimum ) &&
		             ui.bind_toggle( m_model, "at_maximum", &m_at_maximum ) && ui.bind_text( m_model, "setting", m_setting, sizeof( m_setting ) ) &&
		             ui.bind_text( m_model, "setting_where", m_setting_where, sizeof( m_setting_where ) ) && ui.bind_text( m_model, "value", m_value, sizeof( m_value ) ) &&
		             ui.bind_text( m_model, "range", m_range, sizeof( m_range ) ) && ui.bind_text( m_model, "map_text", m_map_text, sizeof( m_map_text ) ) &&
		             ui.bind_text( m_model, "where", m_where, sizeof( m_where ) ) &&
		             ui.bind_text( m_model, "note", m_note, sizeof( m_note ) ) && ui.bind_text( m_model, "pick_query", m_query, sizeof( m_query ) ) &&
		             ui.bind_text( m_model, "map_query", m_map_query, sizeof( m_map_query ) ) && ui.bind_text( m_model, "status", m_status, sizeof( m_status ) );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "add", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).add( );
		} );
		event( "edit", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).edit( index );
		} );
		event( "move_up", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).move( index, -1 );
		} );
		event( "move_down", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).move( index, 1 );
		} );
		event( "delete", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).ask_delete( index );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).cancel_delete( );
		} );
		event( "conditions", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).open_conditions( );
		} );
		event( "value_toggle", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).toggle_value( );
		} );
		event( "value_step", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).step_value( argument_steps( arguments, count, 0 ) );
		} );
		event( "value_set", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).set_value( text_argument( arguments, count ) );
		} );
		event( "maps_open", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).open_maps( );
		} );
		event( "maps_close", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).close_maps( );
		} );
		event( "maps_search", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).search_maps( text_argument( arguments, count ) );
		} );
		event( "map_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).toggle_map( index );
		} );
		event( "any_map", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).any_map( );
		} );
		event( "pick_open", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).open_picker( );
		} );
		event( "pick_close", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).close_picker( );
		} );
		event( "pick_search", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).search( text_argument( arguments, count ) );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).pick( index );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				page_of( context ).key( key );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).close( );
		} );
		// the rows' values, as they are when the page shows.
		event( "opened", []( void* context, const char* const*, std::size_t ) {
			page_of( context ).refresh( );
		} );

		// where the rule acts: the rows' own "Only in" picker.
		settings::RowMenu::source_t menu{ };
		menu.m_context = this;
		menu.m_offers  = []( void* context, setting_id_t rule ) -> std::uint32_t {
            return page_of( context ).editing( ) == rule && rule != 0 ? settings::row_offer::conditions : 0;
		};
		menu.m_condition = []( void* context, setting_id_t rule ) {
			const rule_t* found = page_of( context ).m_sources.m_rules->find( rule );
			return found ? found->m_where : settings::only_in::anywhere;
		};
		menu.m_set_condition = []( void* context, setting_id_t rule, settings::condition_t condition ) {
			LoadRulesPage& page = page_of( context );
			const bool     done = page.m_sources.m_rules->set_where( rule, condition );
			page.publish( );
			return done;
		};
		m_menu.set_source( menu );
		bound = bound && m_menu.bind( ui, m_model );

		// the value of a choice row, and the category: the dropdown every
		// choice in Settings has.
		Dropdown::source_t lists{ };
		lists.m_context = this;
		lists.m_fill    = []( void* context, std::int32_t owner, Dropdown& dropdown ) {
            const LoadRulesPage& page = page_of( context );
            const rule_t*        rule = page.edited( );
            if( !rule )
                return false;
            if( owner == category_list ) {
                const std::size_t place = category_place( rule->m_category );
                dropdown.add( "Any category", place == 0 );
                for( std::size_t at = 0; at < fullgame::category_count; ++at )
                    dropdown.add( fullgame::categories[ at ].m_name, place == at + 1 );
                return true;
            }
            const step_row_t* row = page.row_of( rule->m_step );
            if( owner != value_list || !row || row->m_value_kind != value_kind_t::choice )
                return false;
            for( const custom_actions::row_choice_t& choice : row->m_choices )
                dropdown.add( choice.m_label.c_str( ), choice.m_id == rule->m_step.m_value );
            return true;
		};
		lists.m_pick = []( void* context, std::int32_t owner, std::size_t index ) {
			if( owner == category_list )
				page_of( context ).set_category( index );
			else
				page_of( context ).set_choice( index );
		};
		lists.m_step = []( void* context, std::int32_t owner, std::int32_t direction ) {
			LoadRulesPage& page = page_of( context );
			const rule_t*  rule = page.edited( );
			if( !rule )
				return;
			if( owner == category_list ) {
				const std::size_t place = category_place( rule->m_category );
				if( ( direction < 0 && place > 0 ) || ( direction > 0 && place < fullgame::category_count ) )
					page.set_category( direction < 0 ? place - 1 : place + 1 );
				return;
			}
			page.step_value( direction );
		};
		bound = bound && m_dropdown.bind( ui, m_model, lists );

		// the page sits in Settings' navigation and search; the search finds
		// New rule and each rule by its setting.
		if( settings::SettingsScreen* settings = sources.m_settings ) {
			bound = bound && settings->bind_navigation( m_model ) && settings->bind_search( m_model ) && settings->add_page( page_id, title, screen_id ) &&
			        settings->set_page_sections( page_id, section_count );

			settings::search_source_t search{ };
			search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
				const LoadRulesPage& page = *static_cast< LoadRulesPage* >( context );
				add( sink, { "New rule", "Set a setting when certain maps or kinds of game load, and put it back after.", title, "load rules map sar_on_load", your_rules, -1 } );
				for( std::size_t index = 0; index < page.m_count; ++index )
					add( sink, { page.m_rows[ index ].m_title, page.m_rows[ index ].m_summary, title, nullptr, your_rules, static_cast< std::int32_t >( index ) } );
			};
			search.m_show = []( void* context, std::int32_t section, std::int32_t item ) {
				LoadRulesPage&     page  = *static_cast< LoadRulesPage* >( context );
				const std::int32_t index = page.page_index( );
				if( index < 0 || !page.m_sources.m_settings->show( index, section ) )
					return false;
				if( item >= 0 && page.m_edit_index != item )
					page.edit( static_cast< std::size_t >( item ) );
				return true;
			};
			search.m_context = this;
			bound            = bound && settings->add_search_source( page_id, search );
		}

		bound = bound && ui.add_screen( screen_id, document );
		publish( );
		return bound;
	}

	void LoadRulesPage::remove( ) {
		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model   = invalid_model;
		m_count   = 0;
		m_editing = 0;
	}

	void LoadRulesPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		m_step_rows = m_sources.m_rows( m_sources.m_context );
		publish( );
	}

	const rule_t* LoadRulesPage::edited( ) const noexcept {
		return m_editing ? m_sources.m_rules->find( m_editing ) : nullptr;
	}

	const step_row_t* LoadRulesPage::row_of( const step_t& step ) const noexcept {
		return custom_actions::find_row( m_step_rows, step.m_kind, step.m_row );
	}

	bool LoadRulesPage::practice_row( const step_t& step ) const {
		return m_sources.m_row_rule && m_sources.m_row_rule( m_sources.m_context, step ) == row_rule_t::practice_only;
	}

	// "Frame rate limit: 30".
	std::string LoadRulesPage::title_of( const rule_t& rule ) const {
		const step_row_t* row = row_of( rule.m_step );
		return row ? row->m_label + ": " + custom_actions::value_label( *row, rule.m_step.m_value ) : rule.m_step.m_row + ": " + rule.m_step.m_value;
	}

	// "On Tube Ride and Long Fall · Only in Coop · Single Player: SLA".
	std::string LoadRulesPage::summary_of( const rule_t& rule ) const {
		std::string summary;
		if( rule.m_maps.empty( ) )
			summary = "On any map";
		for( std::size_t index = 0; index < rule.m_maps.size( ) && index < named_maps; ++index ) {
			const bool last = index + 1 == rule.m_maps.size( );
			summary += index == 0 ? "On " : last ? " and "
			                                     : ", ";
			summary += map_name( rule.m_maps[ index ] );
		}
		if( rule.m_maps.size( ) > named_maps )
			summary += " and " + std::to_string( rule.m_maps.size( ) - named_maps ) + " more";

		char tag[ 96 ]{ };
		settings::condition_tag( rule.m_where, tag, sizeof( tag ) );
		if( tag[ 0 ] )
			summary += std::string{ " \xC2\xB7 Only in " } + tag;
		if( const fullgame::category_t* category = category_of( rule.m_category ) )
			summary += std::string{ " \xC2\xB7 " } + category->m_name;
		else if( !rule.m_category.empty( ) )
			summary += " \xC2\xB7 " + rule.m_category;
		if( !row_of( rule.m_step ) )
			summary += " \xC2\xB7 Its setting isn't here now: the rule does nothing";
		else if( practice_row( rule.m_step ) )
			summary += " \xC2\xB7 Acts only in Practice mode";
		else if( m_sources.m_row_rule && m_sources.m_row_rule( m_sources.m_context, rule.m_step ) == row_rule_t::gameplay )
			summary += " \xC2\xB7 Acts only in Practice mode and challenge mode";

		return summary;
	}

	void LoadRulesPage::publish( ) {
		if( m_model == invalid_model )
			return;

		const std::vector< rule_t >& rules = m_sources.m_rules->rules( );
		if( !edited( ) )
			m_editing = 0;
		m_count      = 0;
		m_edit_index = -1;
		for( const rule_t& rule : rules ) {
			if( m_count >= m_rows.size( ) )
				break;

			rule_row_t& row = m_rows[ m_count ];
			row             = { };
			row.m_index     = static_cast< std::int32_t >( m_count );
			row.m_editing   = rule.m_id == m_editing;
			row.m_first     = m_count == 0;
			row.m_last      = m_count + 1 == rules.size( );
			copy_text( row.m_title, title_of( rule ) );
			copy_text( row.m_summary, summary_of( rule ) );
			if( row.m_editing )
				m_edit_index = row.m_index;
			++m_count;
		}
		if( m_confirm >= static_cast< std::int32_t >( m_count ) )
			m_confirm = -1;
		m_full = rules.size( ) >= LoadRules::max_rules;
		std::snprintf( m_status, sizeof( m_status ), rules.size( ) == 1 ? "%zu rule" : "%zu rules", rules.size( ) );
		publish_editor( );
		m_sources.m_ui->dirty_all( m_model );
	}

	void LoadRulesPage::publish_editor( ) {
		const rule_t* rule = edited( );
		if( !rule ) {
			m_choosing_maps = false;
			if( !m_picking_new )
				m_picking = false;
			return;
		}

		const step_row_t* row = row_of( rule->m_step );
		m_missing             = !row;
		m_value_kind          = static_cast< std::int32_t >( row ? row->m_value_kind : value_kind_t::number );
		m_value_on            = rule->m_step.m_value == "1";
		m_at_minimum          = false;
		m_at_maximum          = false;
		m_range[ 0 ]          = '\0';
		copy_text( m_setting, row ? row->m_label : rule->m_step.m_row );
		copy_text( m_setting_where, row ? row->m_where : std::string{ "Not here now: this rule does nothing" } );
		copy_text( m_value, row ? custom_actions::value_label( *row, rule->m_step.m_value ) : rule->m_step.m_value );
		if( row && row->m_value_kind == value_kind_t::number ) {
			double number{ };
			parse_decimal( rule->m_step.m_value, number );
			m_at_minimum = number <= row->m_minimum;
			m_at_maximum = number >= row->m_maximum;
			copy_text( m_range, range_of( *row ) );
		}

		m_any_map = rule->m_maps.empty( );
		std::string maps;
		for( std::size_t index = 0; index < rule->m_maps.size( ) && index < named_maps; ++index )
			maps += ( index ? ", " : "" ) + map_name( rule->m_maps[ index ] );
		if( rule->m_maps.size( ) > named_maps )
			maps += " and " + std::to_string( rule->m_maps.size( ) - named_maps ) + " more";
		copy_text( m_map_text, m_any_map ? std::string{ "Any map" } : maps );

		settings::condition_tag( rule->m_where, m_where, sizeof( m_where ) );
		if( !m_where[ 0 ] )
			copy_text( m_where, "Anywhere" );
		const fullgame::category_t* category = category_of( rule->m_category );
		copy_text( m_value_row.m_value, m_value );
		copy_text( m_category_row.m_value, category ? category->m_name : rule->m_category.empty( ) ? "Any category"
		                                                                                           : rule->m_category.c_str( ) );
		if( m_choosing_maps )
			publish_maps( );
		if( m_picking )
			publish_picks( );
	}

	void LoadRulesPage::publish_picks( ) {
		m_pick_count        = 0;
		m_more              = false;
		const bool run_mode = m_sources.m_run_mode && m_sources.m_run_mode( m_sources.m_context );
		for( std::size_t index = 0; index < m_step_rows.size( ); ++index ) {
			const step_row_t& row = m_step_rows[ index ];
			if( !rule_row( row ) || ( !contains_without_case( row.m_label.c_str( ), m_query ) && !contains_without_case( row.m_where.c_str( ), m_query ) ) )
				continue;
			if( m_pick_count >= m_picks.size( ) ) {
				m_more = true;
				break;
			}

			pick_row_t& pick = m_picks[ m_pick_count++ ];
			pick             = { };
			pick.m_index     = static_cast< std::int32_t >( index );
			pick.m_refused   = run_mode && practice_row( { row.m_kind, row.m_row, row.m_value } );
			copy_text( pick.m_label, row.m_label );
			copy_text( pick.m_where, row.m_where );
		}
	}

	void LoadRulesPage::publish_maps( ) {
		m_map_count        = 0;
		const rule_t* rule = edited( );
		if( !rule )
			return;

		// the official maps, then the ones the rule names that aren't.
		m_map_list.clear( );
		const cm_map_t* maps = game_maps( );
		for( std::size_t index = 0; index < game_map_count; ++index )
			m_map_list.push_back( { maps[ index ].m_file, maps[ index ].m_name, chapter_of( maps[ index ] ) } );
		for( const std::string& file : rule->m_maps ) {
			if( !official_map( file ) )
				m_map_list.push_back( { file, file, "Not an official map" } );
		}

		for( std::size_t index = 0; index < m_map_list.size( ) && m_map_count < m_maps.size( ); ++index ) {
			const map_t& map = m_map_list[ index ];
			if( !contains_without_case( map.m_name.c_str( ), m_map_query ) && !contains_without_case( map.m_file.c_str( ), m_map_query ) && !contains_without_case( map.m_where.c_str( ), m_map_query ) )
				continue;

			map_row_t& row = m_maps[ m_map_count++ ];
			row            = { };
			row.m_index    = static_cast< std::int32_t >( index );
			row.m_checked  = std::find( rule->m_maps.begin( ), rule->m_maps.end( ), map.m_file ) != rule->m_maps.end( );
			copy_text( row.m_name, map.m_name );
			copy_text( row.m_where, map.m_where );
		}
	}

	void LoadRulesPage::add( ) {
		if( m_sources.m_rules->rules( ).size( ) >= LoadRules::max_rules )
			return;

		m_editing       = 0;
		m_confirm       = -1;
		m_choosing_maps = false;
		m_menu.close( );
		open_picker( );
		m_picking_new = true;
		publish( );
	}

	bool LoadRulesPage::edit( std::size_t index ) {
		const std::vector< rule_t >& rules = m_sources.m_rules->rules( );
		if( index >= rules.size( ) )
			return false;

		m_editing       = m_editing == rules[ index ].m_id ? 0 : rules[ index ].m_id;
		m_picking       = false;
		m_picking_new   = false;
		m_choosing_maps = false;
		m_confirm       = -1;
		m_note[ 0 ]     = '\0';
		m_menu.close( );
		m_dropdown.close( );
		publish( );
		return true;
	}

	bool LoadRulesPage::move( std::size_t index, std::int32_t places ) {
		const std::vector< rule_t >& rules = m_sources.m_rules->rules( );
		if( index >= rules.size( ) )
			return false;

		const bool done = m_sources.m_rules->move( rules[ index ].m_id, places );
		m_confirm       = -1;
		publish( );
		return done;
	}

	bool LoadRulesPage::ask_delete( std::size_t index ) {
		const std::vector< rule_t >& rules = m_sources.m_rules->rules( );
		if( index >= rules.size( ) )
			return false;

		// the first press asks, the second deletes the rule.
		if( m_confirm != static_cast< std::int32_t >( index ) ) {
			m_confirm = static_cast< std::int32_t >( index );
			m_sources.m_ui->dirty( m_model, "confirm" );
			return false;
		}

		const bool done = m_sources.m_rules->erase( rules[ index ].m_id );
		m_confirm       = -1;
		publish( );
		return done;
	}

	void LoadRulesPage::cancel_delete( ) {
		m_confirm = -1;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "confirm" );
	}

	bool LoadRulesPage::open_conditions( ) {
		return m_editing && m_menu.open( m_editing );
	}

	bool LoadRulesPage::set_category( std::size_t place ) {
		const bool done = edited( ) && place <= fullgame::category_count &&
		                  m_sources.m_rules->set_category( m_editing, place == 0 ? "" : fullgame::categories[ place - 1 ].m_id );
		publish( );
		return done;
	}

	bool LoadRulesPage::set_choice( std::size_t index ) {
		const rule_t*     rule = edited( );
		const step_row_t* row  = rule ? row_of( rule->m_step ) : nullptr;
		const bool        done = row && row->m_value_kind == value_kind_t::choice && index < row->m_choices.size( ) &&
		                  m_sources.m_rules->set_value( m_editing, row->m_choices[ index ].m_id.c_str( ) );
		publish( );
		return done;
	}

	bool LoadRulesPage::toggle_value( ) {
		const rule_t*     rule = edited( );
		const step_row_t* row  = rule ? row_of( rule->m_step ) : nullptr;
		const bool        done = row && row->m_value_kind == value_kind_t::toggle && m_sources.m_rules->set_value( m_editing, rule->m_step.m_value == "1" ? "0" : "1" );
		publish( );
		return done;
	}

	bool LoadRulesPage::step_value( double steps ) {
		const rule_t*     rule = edited( );
		const step_row_t* row  = rule ? row_of( rule->m_step ) : nullptr;
		const bool        done = row && steps != 0.0 && m_sources.m_rules->set_value( m_editing, custom_actions::stepped_value( *row, rule->m_step.m_value, steps ).c_str( ) );
		publish( );
		return done;
	}

	bool LoadRulesPage::set_value( const char* text ) {
		const rule_t*     rule = edited( );
		const step_row_t* row  = rule ? row_of( rule->m_step ) : nullptr;

		// a typed number kept in the row's range, as the row keeps it.
		double      number{ };
		bool        done{ };
		std::string typed = text ? text : "";
		if( row && !row->m_unit.empty( ) && typed.size( ) >= row->m_unit.size( ) && typed.compare( typed.size( ) - row->m_unit.size( ), row->m_unit.size( ), row->m_unit ) == 0 )
			typed.resize( typed.size( ) - row->m_unit.size( ) );
		if( row && row->m_value_kind == value_kind_t::number && parse_decimal( trim( typed ), number ) ) {
			number = std::clamp( number, row->m_minimum, row->m_maximum );
			done   = m_sources.m_rules->set_value( m_editing, settings::value_text( row->m_whole ? std::round( number ) : number ).c_str( ) );
		}
		publish( );
		return done;
	}

	void LoadRulesPage::open_maps( ) {
		if( !edited( ) )
			return;

		m_choosing_maps  = true;
		m_picking        = false;
		m_map_query[ 0 ] = '\0';
		publish_maps( );
		m_sources.m_ui->dirty_all( m_model );
	}

	void LoadRulesPage::close_maps( ) {
		m_choosing_maps = false;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void LoadRulesPage::search_maps( const char* query ) {
		copy_text( m_map_query, query ? query : "" );
		publish_maps( );
		m_sources.m_ui->dirty( m_model, "maps" );
	}

	bool LoadRulesPage::toggle_map( std::size_t index ) {
		const rule_t* rule = edited( );
		if( !rule || index >= m_map_list.size( ) )
			return false;

		std::vector< std::string > maps = rule->m_maps;
		const std::string&         file = m_map_list[ index ].m_file;
		const auto                 at   = std::find( maps.begin( ), maps.end( ), file );
		if( at != maps.end( ) )
			maps.erase( at );
		else if( maps.size( ) < LoadRules::max_maps )
			maps.push_back( file );
		const bool done = m_sources.m_rules->set_maps( m_editing, maps );
		publish( );
		return done;
	}

	bool LoadRulesPage::any_map( ) {
		const bool done = m_editing && m_sources.m_rules->set_maps( m_editing, { } );
		publish( );
		return done;
	}

	void LoadRulesPage::open_picker( ) {
		m_picking       = true;
		m_picking_new   = false;
		m_choosing_maps = false;
		m_query[ 0 ]    = '\0';
		m_note[ 0 ]     = '\0';
		publish_picks( );
		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void LoadRulesPage::close_picker( ) {
		m_picking     = false;
		m_picking_new = false;
		m_note[ 0 ]   = '\0';
		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void LoadRulesPage::search( const char* query ) {
		copy_text( m_query, query ? query : "" );
		publish_picks( );
		m_sources.m_ui->dirty( m_model, "picks" );
		m_sources.m_ui->dirty( m_model, "more" );
	}

	bool LoadRulesPage::pick( std::size_t index ) {
		if( index >= m_step_rows.size( ) || !rule_row( m_step_rows[ index ] ) )
			return false;

		const step_row_t& row  = m_step_rows[ index ];
		const step_t      step = { row.m_kind, row.m_row, row.m_value };
		const bool        run  = m_sources.m_run_mode && m_sources.m_run_mode( m_sources.m_context );
		if( run && practice_row( step ) ) {
			copy_text( m_note, practice_note );
			m_sources.m_ui->dirty( m_model, "note" );
			return false;
		}

		bool done{ };
		if( m_picking_new ) {
			rule_t rule;
			rule.m_step            = step;
			const std::uint32_t id = m_sources.m_rules->add( rule );
			done                   = id != 0;
			if( done )
				m_editing = id;
		} else
			done = m_editing && m_sources.m_rules->set_step( m_editing, step );

		m_picking     = false;
		m_picking_new = false;
		m_note[ 0 ]   = '\0';
		publish( );
		return done;
	}

	bool LoadRulesPage::open( ) {
		if( m_model == invalid_model || !m_sources.m_settings )
			return false;

		const std::int32_t index = page_index( );
		return index >= 0 && m_sources.m_settings->show( index );
	}

	void LoadRulesPage::close( ) {
		m_menu.close( );
		m_dropdown.close( );
		m_picking       = false;
		m_picking_new   = false;
		m_choosing_maps = false;
		m_confirm       = -1;
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}

	void LoadRulesPage::key( std::int32_t key ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( key == ui_key::escape ) {
			if( settings && settings->search( ).searching( ) )
				settings->end_search( );
			else if( m_picking )
				close_picker( );
			else if( m_choosing_maps )
				close_maps( );
			else if( m_confirm >= 0 )
				cancel_delete( );
			else if( m_editing ) {
				m_dropdown.close( );
				m_editing = 0;
				publish( );
			} else
				close( );
			return;
		}
		if( key == ui_key::page_up || key == ui_key::page_down )
			turn( key == ui_key::page_up ? -1 : 1 );
	}

	std::int32_t LoadRulesPage::page_index( ) const noexcept {
		const settings::SettingsScreen* settings = m_sources.m_settings;
		for( std::size_t index = 0; settings && index < settings->page_count( ); ++index ) {
			if( std::strcmp( settings->pages( )[ index ].m_id, page_id ) == 0 )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void LoadRulesPage::turn( std::int32_t direction ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings )
			return;

		const std::int32_t section = settings->subsection( m_model ) + direction;
		if( section >= 0 && section < section_count ) {
			settings->set_subsection( m_model, section );
			return;
		}
		settings->turn_from( page_id, direction );
	}
}
