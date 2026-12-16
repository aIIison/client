#include "load_rules.h"

#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstring>

namespace p2sr::load_rules {
	namespace {
		using custom_actions::step_kind_t;

		const char* kind_word( step_kind_t kind ) noexcept {
			return kind == step_kind_t::option ? "option" : "setting";
		}

		// a rule sets a Settings row or a game option, nothing else.
		bool parse_kind( const std::string& word, step_kind_t& kind ) noexcept {
			if( word == "setting" )
				kind = step_kind_t::setting;
			else if( word == "option" )
				kind = step_kind_t::option;
			else
				return false;

			return true;
		}

		bool same_row( const step_t& left, const step_t& right ) noexcept {
			return left.m_kind == right.m_kind && left.m_row == right.m_row;
		}

		bool valid_step( const step_t& step ) noexcept {
			return ( step.m_kind == step_kind_t::setting || step.m_kind == step_kind_t::option ) && !step.m_row.empty( );
		}

		std::string step_json( const step_t& step ) {
			return "{ \"kind\": " + json::quoted( kind_word( step.m_kind ) ) + ", \"row\": " + json::quoted( step.m_row ) + ", \"value\": " + json::quoted( step.m_value ) + " }";
		}

		bool read_step( const json::value_t& item, step_t& step ) {
			step.m_row   = json::text( item, "row" );
			step.m_value = json::text( item, "value" );
			return parse_kind( json::text( item, "kind" ), step.m_kind ) && valid_step( step );
		}

		// the maps kept: lowercase, each once, at most max_maps.
		std::vector< std::string > kept_maps( const std::vector< std::string >& maps ) {
			std::vector< std::string > kept;
			for( const std::string& map : maps ) {
				const std::string file = lowercase( trim( map ) );
				if( !file.empty( ) && kept.size( ) < LoadRules::max_maps && std::find( kept.begin( ), kept.end( ), file ) == kept.end( ) )
					kept.push_back( file );
			}

			return kept;
		}
	}

	bool targets( const rule_t& rule, const load_t& load ) noexcept {
		if( !rule.m_maps.empty( ) && std::none_of( rule.m_maps.begin( ), rule.m_maps.end( ), [ &load ]( const std::string& map ) {
			    return equal_without_case( map, load.m_map.c_str( ) );
		    } ) )
			return false;
		if( !settings::condition_holds( rule.m_where, load.m_possible ) )
			return false;

		// a category is a fullgame's: it holds only where a fullgame may be played.
		return rule.m_category.empty( ) || ( ( load.m_possible & settings::only_in::fullgame ) && equal_without_case( rule.m_category, load.m_category.c_str( ) ) );
	}

	bool allowed( row_rule_t row, const load_t& load ) noexcept {
		switch( row ) {
		case row_rule_t::free:
			return true;
		case row_rule_t::practice_only:
			return load.m_practice;
		case row_rule_t::gameplay:
			return load.m_gameplay_free;
		}

		return false;
	}

	std::vector< step_t > load_values( const std::vector< rule_t >& rules, const load_t& load, row_rule_fn_t row_rule, void* context ) {
		std::vector< step_t > values;
		for( const rule_t& rule : rules ) {
			if( !valid_step( rule.m_step ) || !targets( rule, load ) || !allowed( row_rule ? row_rule( context, rule.m_step ) : row_rule_t::free, load ) )
				continue;

			// a later rule on the same row wins, in the row's first place.
			const auto found = std::find_if( values.begin( ), values.end( ), [ &rule ]( const step_t& step ) {
				return same_row( step, rule.m_step );
			} );
			if( found != values.end( ) )
				found->m_value = rule.m_step.m_value;
			else
				values.push_back( rule.m_step );
		}

		return values;
	}

	std::string rules_text( const std::vector< rule_t >& rules ) {
		std::string out = "[";
		for( std::size_t index = 0; index < rules.size( ); ++index ) {
			const rule_t& rule = rules[ index ];
			out += index ? ", " : "";
			out += "{ \"id\": " + std::to_string( rule.m_id ) + ", \"maps\": [";
			for( std::size_t map = 0; map < rule.m_maps.size( ); ++map )
				out += ( map ? ", " : " " ) + json::quoted( rule.m_maps[ map ] );
			out += rule.m_maps.empty( ) ? "]" : " ]";
			out += ", \"only_in\": " + json::quoted( settings::condition_words( rule.m_where ) ) + ", \"category\": " + json::quoted( rule.m_category ) + ", \"step\": " + step_json( rule.m_step ) + " }";
		}

		return out + "]";
	}

	bool parse_rules( const char* text, std::vector< rule_t >& rules ) {
		rules.clear( );
		if( !text || !text[ 0 ] )
			return true;

		json::value_t root;
		if( !json::parse( text, std::strlen( text ), root ) || root.m_type != json::type_t::array )
			return false;

		for( const json::value_t& item : root.m_items ) {
			rule_t               rule;
			const std::int64_t   id    = json::integer( item, "id" );
			const bool           known = std::any_of( rules.begin( ), rules.end( ), [ id ]( const rule_t& other ) {
                return other.m_id == static_cast< std::uint32_t >( id );
            } );
			const json::value_t* step  = json::member( item, "step" );
			if( id <= 0 || id > 0xFFFFFFFF || known || !step || !read_step( *step, rule.m_step ) || rules.size( ) >= LoadRules::max_rules )
				continue;

			rule.m_id                       = static_cast< std::uint32_t >( id );
			rule.m_where                    = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );
			rule.m_category                 = json::text( item, "category" );
			const json::value_t*       maps = json::member( item, "maps" );
			std::vector< std::string > files;
			for( std::size_t index = 0; maps && maps->m_type == json::type_t::array && index < maps->m_items.size( ); ++index ) {
				if( maps->m_items[ index ].m_type == json::type_t::string )
					files.push_back( maps->m_items[ index ].m_text );
			}
			rule.m_maps = kept_maps( files );
			rules.push_back( rule );
		}

		return true;
	}

	std::string steps_text( const std::vector< step_t >& steps ) {
		std::string out = "[";
		for( std::size_t index = 0; index < steps.size( ); ++index )
			out += ( index ? ", " : "" ) + step_json( steps[ index ] );
		return out + "]";
	}

	bool parse_steps( const char* text, std::vector< step_t >& steps ) {
		steps.clear( );
		if( !text || !text[ 0 ] )
			return true;

		json::value_t root;
		if( !json::parse( text, std::strlen( text ), root ) || root.m_type != json::type_t::array )
			return false;

		for( const json::value_t& item : root.m_items ) {
			step_t step;
			if( read_step( item, step ) )
				steps.push_back( step );
		}

		return true;
	}

	LoadRules::~LoadRules( ) {
		remove( );
	}

	bool LoadRules::install( Config& config ) {
		remove( );
		m_config  = &config;
		m_list    = config.find( list_setting );
		m_restore = config.find( restore_setting );
		if( m_list == invalid_setting )
			m_list = config.add( { list_setting, "client", "Load rules", "Load rules", "The player's load rules, from the Load rules page.", setting_type_t::text, 0.0, 0.0, 0.0, nullptr } );
		if( m_restore == invalid_setting )
			m_restore = config.add( { restore_setting, "client", "Load rules", "Load rules to put back", "The values the load rules set, to put back.", setting_type_t::text, 0.0, 0.0, 0.0, nullptr } );
		if( m_list == invalid_setting || m_restore == invalid_setting || !config.add_listener( &on_change, this ) )
			return false;

		parse_rules( config.text( m_list ), m_rules );
		++m_serial;

		// what a rule held when the game last ended: restore_all or the
		// next load puts it back.
		parse_steps( config.text( m_restore ), m_held );
		return true;
	}

	void LoadRules::remove( ) {
		if( m_config )
			m_config->remove_listener( &on_change, this );
		m_config  = nullptr;
		m_list    = invalid_setting;
		m_restore = invalid_setting;
		m_loaded  = false;
		m_rules.clear( );
		m_held.clear( );
	}

	// the saved list changed under it (a config read after install).
	void LoadRules::on_change( void* context, setting_id_t setting ) {
		auto& self = *static_cast< LoadRules* >( context );
		if( self.m_writing || setting != self.m_list )
			return;

		parse_rules( self.m_config->text( setting ), self.m_rules );
		++self.m_serial;
	}

	bool LoadRules::changed( ) {
		++m_serial;
		if( m_config ) {
			m_writing = true;
			m_config->set_text( m_list, rules_text( m_rules ).c_str( ) );
			m_writing = false;
			m_config->save( );
		}
		if( m_loaded )
			load( m_load );

		return true;
	}

	void LoadRules::save_held( ) {
		if( !m_config )
			return;

		m_writing = true;
		m_config->set_text( m_restore, steps_text( m_held ).c_str( ) );
		m_writing = false;
		m_config->save( );
	}

	const rule_t* LoadRules::find( std::uint32_t id ) const noexcept {
		for( const rule_t& rule : m_rules ) {
			if( rule.m_id == id )
				return &rule;
		}

		return nullptr;
	}

	rule_t* LoadRules::rule_of( std::uint32_t id ) noexcept {
		return const_cast< rule_t* >( static_cast< const LoadRules* >( this )->find( id ) );
	}

	std::uint32_t LoadRules::add( const rule_t& given ) {
		if( m_rules.size( ) >= max_rules || !valid_step( given.m_step ) )
			return 0;

		std::uint32_t id = 1;
		for( const rule_t& rule : m_rules )
			id = std::max< std::uint32_t >( id, rule.m_id + 1 );
		rule_t rule  = given;
		rule.m_id    = id;
		rule.m_maps  = kept_maps( given.m_maps );
		rule.m_where = given.m_where & settings::only_in::every;
		m_rules.push_back( rule );
		changed( );
		return id;
	}

	bool LoadRules::erase( std::uint32_t id ) {
		if( !find( id ) )
			return false;

		m_rules.erase( std::remove_if( m_rules.begin( ), m_rules.end( ), [ id ]( const rule_t& rule ) {
			               return rule.m_id == id;
		               } ),
		               m_rules.end( ) );
		return changed( );
	}

	bool LoadRules::move( std::uint32_t id, std::int32_t places ) {
		const auto found = std::find_if( m_rules.begin( ), m_rules.end( ), [ id ]( const rule_t& rule ) {
			return rule.m_id == id;
		} );
		if( found == m_rules.end( ) || places == 0 )
			return false;

		const auto from = static_cast< std::int32_t >( found - m_rules.begin( ) );
		const auto to   = std::clamp< std::int32_t >( from + places, 0, static_cast< std::int32_t >( m_rules.size( ) ) - 1 );
		if( to == from )
			return false;

		const rule_t rule = *found;
		m_rules.erase( found );
		m_rules.insert( m_rules.begin( ) + to, rule );
		return changed( );
	}

	bool LoadRules::set_maps( std::uint32_t id, const std::vector< std::string >& maps ) {
		rule_t* rule = rule_of( id );
		if( !rule )
			return false;

		rule->m_maps = kept_maps( maps );
		return changed( );
	}

	bool LoadRules::set_where( std::uint32_t id, settings::condition_t where ) {
		rule_t* rule = rule_of( id );
		if( !rule )
			return false;

		rule->m_where = where & settings::only_in::every;
		return changed( );
	}

	bool LoadRules::set_category( std::uint32_t id, const char* category ) {
		rule_t* rule = rule_of( id );
		if( !rule )
			return false;

		rule->m_category = category ? category : "";
		return changed( );
	}

	bool LoadRules::set_step( std::uint32_t id, const step_t& step ) {
		rule_t* rule = rule_of( id );
		if( !rule || !valid_step( step ) )
			return false;

		rule->m_step = step;
		return changed( );
	}

	bool LoadRules::set_value( std::uint32_t id, const char* value ) {
		rule_t* rule = rule_of( id );
		if( !rule || !value )
			return false;

		rule->m_step.m_value = value;
		return changed( );
	}

	void LoadRules::put_back( const step_t& step ) {
		const char* value = step.m_value.c_str( );
		if( !( m_targets.m_write && m_targets.m_write( m_targets.m_context, step, value ) ) && m_targets.m_store )
			m_targets.m_store( m_targets.m_context, step, value );
	}

	std::size_t LoadRules::load( const load_t& load ) {
		m_load   = load;
		m_loaded = true;

		const std::vector< step_t > values  = load_values( m_rules, load, m_targets.m_row_rule, m_targets.m_context );
		const std::size_t           before  = m_held.size( );
		bool                        changed = false;

		// the rows no rule sets now go back, the last one set first.
		for( std::size_t index = m_held.size( ); index-- > 0; ) {
			const step_t held = m_held[ index ];
			if( std::any_of( values.begin( ), values.end( ), [ &held ]( const step_t& value ) { return same_row( value, held ); } ) )
				continue;
			put_back( held );
			m_held.erase( m_held.begin( ) + static_cast< std::ptrdiff_t >( index ) );
			changed = true;
		}

		std::size_t set = 0;
		for( const step_t& value : values ) {
			const bool held = std::any_of( m_held.begin( ), m_held.end( ), [ &value ]( const step_t& step ) { return same_row( step, value ); } );
			step_t     from = value;
			if( !held && !( m_targets.m_read && m_targets.m_read( m_targets.m_context, value, from.m_value ) ) )
				continue;
			if( !m_targets.m_write || !m_targets.m_write( m_targets.m_context, value, value.m_value.c_str( ) ) )
				continue;

			// the value from before the first rule set it is the one kept.
			if( !held ) {
				m_held.push_back( from );
				changed = true;
			}
			++set;
		}
		if( changed || m_held.size( ) != before )
			save_held( );

		return set;
	}

	std::size_t LoadRules::reload( const load_t& load ) {
		return m_loaded ? this->load( load ) : 0;
	}

	void LoadRules::restore_all( ) {
		if( m_held.empty( ) )
			return;

		for( auto held = m_held.rbegin( ); held != m_held.rend( ); ++held )
			put_back( *held );
		m_held.clear( );
		save_held( );
	}
}
