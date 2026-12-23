#include "sar_apply.h"

#include "cfg_text.h"
#include "clock.h"
#include "files.h"
#include "json.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace p2sr::sar_import {
	namespace {
		namespace fs = std::filesystem;
		using custom_actions::step_kind_t;
		using custom_actions::step_t;

		// what the snapshot keeps.
		struct bind_before_t {
			std::int32_t m_code{ };
			std::string  m_before;
		};

		struct setting_before_t {
			step_t m_step;  // the row, with its value from before
		};

		// a row's values by place, as row_places.h writes them.
		struct places_before_t {
			std::string m_setting;
			std::string m_before;
		};

		struct trigger_before_t {
			std::string m_map;
			bool        m_existed{ };
			std::string m_before;
		};

		struct snapshot_t {
			std::vector< bind_before_t >    m_binds;
			std::vector< setting_before_t > m_settings;
			std::vector< places_before_t >  m_places;
			std::vector< std::uint32_t >    m_actions;
			std::vector< trigger_before_t > m_triggers;
			std::vector< kept_bind_t >      m_keep;
			std::int64_t                    m_time{ };
		};

		constexpr std::int64_t snapshot_version{ 1 };

		const char* kind_word( step_kind_t kind ) noexcept {
			return kind == step_kind_t::option ? "option" : "setting";
		}

		std::string snapshot_text( const snapshot_t& snapshot ) {
			// one list after another, each entry on a line of its own.
			std::string out = "{\n  \"version\": " + std::to_string( snapshot_version ) + ",\n  \"binds\": [";

			for( std::size_t index = 0; index < snapshot.m_binds.size( ); ++index )
				out += std::string{ index ? "," : "" } +
				       "\n    { \"code\": " + std::to_string( snapshot.m_binds[ index ].m_code ) +
				       ", \"before\": " + json::quoted( snapshot.m_binds[ index ].m_before ) + " }";

			out += "\n  ],\n  \"settings\": [";

			for( std::size_t index = 0; index < snapshot.m_settings.size( ); ++index ) {
				const step_t& step = snapshot.m_settings[ index ].m_step;
				out += std::string{ index ? "," : "" } + "\n    { \"kind\": \"" + kind_word( step.m_kind ) +
				       "\", \"row\": " + json::quoted( step.m_row ) + ", \"before\": " + json::quoted( step.m_value ) +
				       " }";
			}

			out += "\n  ],\n  \"places\": [";

			for( std::size_t index = 0; index < snapshot.m_places.size( ); ++index )
				out += std::string{ index ? "," : "" } +
				       "\n    { \"setting\": " + json::quoted( snapshot.m_places[ index ].m_setting ) +
				       ", \"before\": " + json::quoted( snapshot.m_places[ index ].m_before ) + " }";

			out += "\n  ],\n  \"actions\": [";

			for( std::size_t index = 0; index < snapshot.m_actions.size( ); ++index )
				out += std::string{ index ? ", " : " " } + std::to_string( snapshot.m_actions[ index ] );

			out += " ],\n  \"triggers\": [";

			for( std::size_t index = 0; index < snapshot.m_triggers.size( ); ++index ) {
				const trigger_before_t& file = snapshot.m_triggers[ index ];
				out += std::string{ index ? "," : "" } + "\n    { \"map\": " + json::quoted( file.m_map ) +
				       ", \"before\": " + ( file.m_existed ? json::quoted( file.m_before ) : std::string{ "null" } ) +
				       " }";
			}

			out += "\n  ],\n  \"keep\": [";

			for( std::size_t index = 0; index < snapshot.m_keep.size( ); ++index ) {
				const kept_bind_t& keep = snapshot.m_keep[ index ];
				out += std::string{ index ? "," : "" } + "\n    { \"code\": " + std::to_string( keep.m_code ) +
				       ", \"file\": " + json::quoted( keep.m_file_bind ) +
				       ", \"bind\": " + json::quoted( keep.m_bind ) + " }";
			}

			out += "\n  ],\n  \"time\": " + std::to_string( snapshot.m_time ) + "\n}\n";

			return out;
		}

		// the items of an object's array; null without one.
		const std::vector< json::value_t >* array_items( const json::value_t& object, const char* key ) {
			const json::value_t* array = json::member( object, key );
			return array && array->m_type == json::type_t::array ? &array->m_items : nullptr;
		}

		// a list of action ids; anything that isn't one is left out.
		void read_ids( const json::value_t& object, const char* key, std::vector< std::uint32_t >& out ) {
			const std::vector< json::value_t >* list = array_items( object, key );

			for( std::size_t index = 0; list && index < list->size( ); ++index ) {
				const json::value_t& item = ( *list )[ index ];
				if( item.m_type == json::type_t::number && item.m_integral && item.m_integer > 0 )
					out.push_back( static_cast< std::uint32_t >( item.m_integer ) );
			}
		}

		bool read_snapshot( const std::string& user_data, snapshot_t& snapshot, std::string& error ) {
			std::string text;

			// is there a snapshot, and one this version reads?
			if( !read_file( undo_path( user_data ), text ) ) {
				error = "There is no import to undo.";
				return false;
			}

			json::value_t root;

			if( !json::parse( text.data( ), text.size( ), root ) || root.m_type != json::type_t::object ||
			    json::integer( root, "version" ) != snapshot_version ) {
				error = undo_path( user_data ) + " can't be read.";
				return false;
			}

			snapshot = { };

			// binds and rows.
			if( const auto* binds = array_items( root, "binds" ) ) {
				for( const json::value_t& item : *binds )
					snapshot.m_binds.push_back( { static_cast< std::int32_t >( json::integer( item, "code" ) ),
					                              json::text( item, "before" ) } );
			}

			if( const auto* rows = array_items( root, "settings" ) ) {
				for( const json::value_t& item : *rows ) {
					const step_kind_t kind = json::text( item, "kind" ) == "option" ? step_kind_t::option
					                                                                : step_kind_t::setting;
					snapshot.m_settings.push_back(
					    { { kind, json::text( item, "row" ), json::text( item, "before" ) } } );
				}
			}

			// values by place and the custom actions.
			if( const auto* places = array_items( root, "places" ) ) {
				for( const json::value_t& item : *places )
					snapshot.m_places.push_back( { json::text( item, "setting" ), json::text( item, "before" ) } );
			}

			read_ids( root, "actions", snapshot.m_actions );

			// trigger files: null stands for one that didn't exist.
			if( const auto* files = array_items( root, "triggers" ) ) {
				for( const json::value_t& item : *files ) {
					const json::value_t* before = json::member( item, "before" );
					snapshot.m_triggers.push_back( { json::text( item, "map" ),
					                                 before && before->m_type == json::type_t::string,
					                                 before ? before->m_text : std::string{} } );
				}
			}

			// the binds to keep, and when it was applied.
			if( const auto* keep = array_items( root, "keep" ) ) {
				for( const json::value_t& item : *keep )
					snapshot.m_keep.push_back( { static_cast< std::int32_t >( json::integer( item, "code" ) ),
					                             json::text( item, "file" ), json::text( item, "bind" ) } );
			}

			snapshot.m_time = json::integer( root, "time" );

			return true;
		}

		// a bind's commands as words, so "fb" and " fb ;" read the same.
		std::string plain_bind( const std::string& bind ) {
			std::string out;

			for( const cfg_command_t& command : split_cfg( bind ) )
				out += ( out.empty( ) ? "" : "; " ) + join_cfg_words( command.m_words );

			return out;
		}

		bool write_snapshot( const std::string& user_data, const snapshot_t& snapshot, std::string& error ) {
			const std::string path = undo_path( user_data );
			std::error_code   folder_error;
			fs::create_directories( fs::u8path( path ).parent_path( ), folder_error );

			if( !write_file( path, snapshot_text( snapshot ) ) ) {
				error = path + " couldn't be written, so nothing was imported.";
				return false;
			}

			return true;
		}

		// the maps a set's file goes to, each once.
		std::vector< std::string > set_maps( const triggers::trigger_set_t& set ) {
			std::vector< std::string > maps;

			for( const std::string& map : set.m_maps ) {
				bool known = false;

				for( const std::string& seen : maps )
					known = known || seen == map;

				if( !known && !map.empty( ) && map.find( '*' ) == std::string::npos )
					maps.push_back( map );
			}

			return maps;
		}
	}

	bool store_row( Config& config, const step_t& step, const char* value ) {
		// only a setting row can be stored.
		const setting_id_t    setting = step.m_kind == step_kind_t::setting ? config.find( step.m_row.c_str( ) )
		                                                                    : invalid_setting;
		const setting_info_t* info    = config.info( setting );
		double                number{ };

		if( !info || !value )
			return false;

		// text goes in as it is.
		if( info->m_type == setting_type_t::text || info->m_type == setting_type_t::choice )
			return config.set_text( setting, value );

		// everything else is a number, kept in the row's range.
		if( !parse_decimal( value, number ) )
			return false;

		number = std::clamp( number, info->m_minimum, info->m_maximum );

		switch( info->m_type ) {
		case setting_type_t::toggle:
			return config.set_toggle( setting, number != 0.0 );
		case setting_type_t::integer:
			return config.set_integer( setting, static_cast< std::int32_t >( std::lround( number ) ) );
		case setting_type_t::decimal:
			return config.set_decimal( setting, static_cast< float >( number ) );
		default:
			return false;
		}
	}

	std::string line_id( const bind_change_t& change ) {
		return "bind:" + std::to_string( change.m_code );
	}

	std::string line_id( const setting_change_t& change ) {
		return "setting:" + change.m_label + "@" + change.m_from;
	}

	std::string line_id( const action_plan_t& action ) {
		return "action:" + action.m_action.m_name;
	}

	std::string line_id( const triggers::trigger_set_t& set ) {
		return "triggers:" + set.m_name;
	}

	std::string line_id( const place_change_t& change ) {
		return "place:" + change.m_label + "/" + settings::place_label( change.m_place ) + "@" + change.m_from;
	}

	namespace {
		template < typename line_t >
		void drop_left_out( std::vector< line_t >& lines, const std::set< std::string >& left_out ) {
			const auto left = [ & ]( const line_t& line ) { return left_out.count( line_id( line ) ) != 0; };
			lines.erase( std::remove_if( lines.begin( ), lines.end( ), left ), lines.end( ) );
		}
	}

	plan_t chosen_plan( const plan_t& plan, const std::set< std::string >& left_out ) {
		// the actions first, noting where each one ends up.
		plan_t chosen = plan;
		chosen.m_actions.clear( );
		std::vector< std::int32_t > place( plan.m_actions.size( ), -1 );

		for( std::size_t index = 0; index < plan.m_actions.size( ); ++index ) {
			if( left_out.count( line_id( plan.m_actions[ index ] ) ) )
				continue;

			place[ index ] = static_cast< std::int32_t >( chosen.m_actions.size( ) );
			chosen.m_actions.push_back( plan.m_actions[ index ] );
		}

		// then the keys, without those whose action went.
		chosen.m_binds.clear( );

		for( const bind_change_t& change : plan.m_binds ) {
			const bool action = change.m_action >= 0 && static_cast< std::size_t >( change.m_action ) < place.size( );
			if( left_out.count( line_id( change ) ) ||
			    ( action && place[ static_cast< std::size_t >( change.m_action ) ] < 0 ) )
				continue;

			chosen.m_binds.push_back( change );

			if( action )
				chosen.m_binds.back( ).m_action = place[ static_cast< std::size_t >( change.m_action ) ];
		}

		// and the other lists.
		drop_left_out( chosen.m_settings, left_out );
		drop_left_out( chosen.m_triggers, left_out );
		drop_left_out( chosen.m_places, left_out );

		return chosen;
	}

	std::string undo_path( const std::string& user_data ) {
		return ( fs::u8path( user_data ) / "sar_import" / "undo.json" ).u8string( );
	}

	bool can_undo( const std::string& user_data ) {
		std::error_code error;
		return !user_data.empty( ) && fs::is_regular_file( fs::u8path( undo_path( user_data ) ), error );
	}

	namespace {
		// ---- what the snapshot remembers before anything changes ----

		void remember_row( const step_t& step, const apply_targets_t& targets, snapshot_t& snapshot ) {
			for( const setting_before_t& row : snapshot.m_settings ) {
				if( row.m_step.m_kind == step.m_kind && row.m_step.m_row == step.m_row )
					return;
			}

			// the value from before the first change stays.
			step_t before = step;
			if( targets.m_read && targets.m_read( targets.m_context, step, before.m_value ) )
				snapshot.m_settings.push_back( { before } );
		}

		void remember_binds( const plan_t& plan, const apply_targets_t& targets, snapshot_t& snapshot ) {
			for( const bind_change_t& change : plan.m_binds ) {
				bool known = false;

				for( const bind_before_t& bind : snapshot.m_binds )
					known = known || bind.m_code == change.m_code;

				const char* before = targets.m_binding ? targets.m_binding( targets.m_context, change.m_code )
				                                       : nullptr;

				if( !known )
					snapshot.m_binds.push_back( { change.m_code, before ? before : "" } );
			}
		}

		// a row's places as they were, and its value when a place turns it off elsewhere.
		void remember_places( const plan_t& plan, const apply_targets_t& targets, snapshot_t& snapshot ) {
			if( !targets.m_places )
				return;

			for( const place_change_t& change : plan.m_places ) {
				const std::string& row   = change.m_step.m_row;
				bool               known = false;

				for( const places_before_t& places : snapshot.m_places )
					known = known || places.m_setting == row;

				if( !known )
					snapshot.m_places.push_back(
					    { row,
					      settings::places_text( { { row, targets.m_places( targets.m_context, row.c_str( ) ) } } ) } );

				if( change.m_normal_off )
					remember_row( change.m_step, targets, snapshot );
			}
		}

		void remember_triggers( const plan_t& plan, const apply_targets_t& targets, snapshot_t& snapshot ) {
			for( const triggers::trigger_set_t& set : plan.m_triggers ) {
				for( const std::string& map : set_maps( set ) ) {
					bool known = false;

					for( const trigger_before_t& file : snapshot.m_triggers )
						known = known || file.m_map == map;

					if( known )
						continue;

					// what the map's trigger file holds now.
					trigger_before_t file{ map, false, {} };
					file.m_existed = read_file( triggers::user_path( targets.m_user_data.c_str( ), map.c_str( ) ),
					                            file.m_before );
					snapshot.m_triggers.push_back( file );
				}
			}
		}

		// ---- what Apply changes ----

		// the actions first: the binds name their ids. 0 for one that was refused.
		void add_actions( const plan_t& plan, const apply_targets_t& targets, std::vector< std::uint32_t >& ids,
		                  snapshot_t& snapshot, applied_t& result ) {
			ids.assign( plan.m_actions.size( ), 0 );

			if( !targets.m_actions )
				return;

			for( std::size_t index = 0; index < plan.m_actions.size( ); ++index ) {
				const custom_actions::action_t& action = plan.m_actions[ index ].m_action;

				// add it under a name nobody has.
				const std::string name = targets.m_actions->free_name( action.m_name.c_str( ) );

				const std::uint32_t id = targets.m_actions->add( name.c_str( ) );
				if( !id ) {
					result.m_failed.push_back( "Custom action " + action.m_name + ": the list is full." );
					continue;
				}

				// then its mode, condition and steps.
				ids[ index ] = id;
				snapshot.m_actions.push_back( id );
				targets.m_actions->set_mode( id, action.m_mode );
				targets.m_actions->set_condition( id, action.m_condition );

				for( const step_t& step : action.m_steps ) {
					const char* why = nullptr;
					if( !targets.m_actions->add_step( id, step, &why ) )
						result.m_failed.push_back( "Custom action " + action.m_name + ": " +
						                           ( why ? why : "a step was refused." ) );
				}

				++result.m_actions;
			}
		}

		// the id of the custom action a key runs; 0 for a key without one, or one that couldn't be added.
		std::uint32_t action_id( const bind_change_t& change, const std::vector< std::uint32_t >& ids ) noexcept {
			const auto index = static_cast< std::size_t >( change.m_action );
			return change.m_action >= 0 && index < ids.size( ) ? ids[ index ] : 0;
		}

		// the keys a cfg binds again: the newest import's bind is kept.
		void keep_file_binds( const plan_t& plan, const std::vector< std::uint32_t >& ids, snapshot_t& snapshot ) {
			for( const bind_change_t& change : plan.m_binds ) {
				snapshot.m_keep.erase(
				    std::remove_if( snapshot.m_keep.begin( ), snapshot.m_keep.end( ),
				                    [ & ]( const kept_bind_t& keep ) { return keep.m_code == change.m_code; } ),
				    snapshot.m_keep.end( ) );

				// a key from a cfg is kept, unless its action failed.
				const std::uint32_t id    = action_id( change, ids );
				const bool          added = change.m_action < 0 || id;

				if( !change.m_file.empty( ) && added )
					snapshot.m_keep.push_back( { change.m_code, change.m_before, bind_text( change, id ) } );
			}
		}

		void write_binds( const plan_t& plan, const apply_targets_t& targets, const std::vector< std::uint32_t >& ids,
		                  applied_t& result ) {
			for( const bind_change_t& change : plan.m_binds ) {
				const std::uint32_t id = action_id( change, ids );

				if( change.m_action >= 0 && !id ) {
					result.m_failed.push_back( "A key's custom action couldn't be added, so its bind stays." );
					continue;
				}

				if( targets.m_bind &&
				    targets.m_bind( targets.m_context, change.m_code, bind_text( change, id ).c_str( ) ) )
					++result.m_binds;
				else
					result.m_failed.push_back( "A bind was refused: " + bind_text( change, id ) );
			}
		}

		// a row that follows another is stored when it can't be set: the other may be off.
		bool write_setting( const setting_change_t& change, const apply_targets_t& targets ) {
			const char* value = change.m_step.m_value.c_str( );

			if( targets.m_write && targets.m_write( targets.m_context, change.m_step, value ) )
				return true;

			return change.m_follows && targets.m_store && targets.m_store( targets.m_context, change.m_step, value );
		}

		void write_settings( const plan_t& plan, const apply_targets_t& targets, applied_t& result ) {
			for( const setting_change_t& change : plan.m_settings ) {
				if( write_setting( change, targets ) )
					++result.m_settings;
				else
					result.m_failed.push_back( change.m_label + " refused " + change.m_after_label + "." );
			}
		}

		bool holds( const std::vector< settings::exception_t >& exceptions, const settings::place_t& place,
		            double value ) {
			for( const settings::exception_t& exception : exceptions ) {
				if( exception.m_place.m_where == place.m_where && exception.m_place.m_maps == place.m_maps &&
				    exception.m_value == value )
					return true;
			}

			return false;
		}

		// the sar_on_load rules for certain places, after each row's own; a
		// switch on only there goes off elsewhere.
		void write_places( const plan_t& plan, const apply_targets_t& targets, applied_t& result ) {
			if( !targets.m_places || !targets.m_set_places )
				return;

			for( const place_change_t& change : plan.m_places ) {
				// the row's places now.
				const char*                          row        = change.m_step.m_row.c_str( );
				std::vector< settings::exception_t > exceptions = targets.m_places( targets.m_context, row );
				double                               value{ };

				// off everywhere else.
				if( change.m_normal_off && targets.m_write )
					targets.m_write( targets.m_context, { change.m_step.m_kind, change.m_step.m_row, "0" }, "0" );

				// an import again finds its own already there.
				bool added = parse_decimal( change.m_step.m_value, value ) &&
				             holds( exceptions, change.m_place, value );
				if( !added && exceptions.size( ) < settings::max_exceptions &&
				    parse_decimal( change.m_step.m_value, value ) ) {
					exceptions.push_back( { change.m_place, value } );
					added = targets.m_set_places( targets.m_context, row, exceptions );
				}

				if( added )
					++result.m_places;
				else
					result.m_failed.push_back( change.m_label + ": " + settings::place_label( change.m_place ) +
					                           " couldn't be added." );
			}
		}

		void write_triggers( const plan_t& plan, const apply_targets_t& targets, applied_t& result ) {
			for( const triggers::trigger_set_t& set : plan.m_triggers ) {
				const std::string text = triggers::write_set( set );

				for( const std::string& map : set_maps( set ) ) {
					const std::string path = triggers::user_path( targets.m_user_data.c_str( ), map.c_str( ) );
					std::error_code   folder_error;
					fs::create_directories( fs::u8path( path ).parent_path( ), folder_error );

					if( write_file( path, text ) )
						++result.m_triggers;
					else
						result.m_failed.push_back( path + " couldn't be written." );
				}
			}
		}
	}

	bool apply_plan( const plan_t& plan, const apply_targets_t& targets, applied_t& result, std::string& error ) {
		result = { };
		error.clear( );

		// an earlier import's snapshot keeps its values: Undo goes back to
		// before the first.
		snapshot_t snapshot;

		if( can_undo( targets.m_user_data ) && !read_snapshot( targets.m_user_data, snapshot, error ) )
			return false;

		// everything Apply is about to change is noted first.
		remember_binds( plan, targets, snapshot );

		for( const setting_change_t& change : plan.m_settings )
			remember_row( change.m_step, targets, snapshot );

		remember_places( plan, targets, snapshot );
		remember_triggers( plan, targets, snapshot );

		// the actions, whose ids the binds name.
		std::vector< std::uint32_t > ids;
		add_actions( plan, targets, ids, snapshot, result );
		keep_file_binds( plan, ids, snapshot );

		// the notes go to disk before anything else changes.
		snapshot.m_time = unix_time( );

		if( !write_snapshot( targets.m_user_data, snapshot, error ) ) {
			for( const std::uint32_t id : ids ) {
				// without a snapshot nothing may stay.
				if( id )
					targets.m_actions->erase( id );
			}

			return false;
		}

		// then the changes.
		write_binds( plan, targets, ids, result );
		write_settings( plan, targets, result );
		write_places( plan, targets, result );
		write_triggers( plan, targets, result );

		return true;
	}

	import_state_t import_state( const std::string& user_data ) {
		import_state_t state;
		snapshot_t     snapshot;
		std::string    error;

		// no snapshot, nothing to undo.
		if( !can_undo( user_data ) )
			return state;

		state.m_undo = true;

		if( read_snapshot( user_data, snapshot, error ) ) {
			state.m_time = snapshot.m_time;
			state.m_keep = std::move( snapshot.m_keep );
		}

		return state;
	}

	std::size_t keep_binds( const std::vector< kept_bind_t >& keep, const apply_targets_t& targets ) {
		std::size_t bound = 0;

		for( const kept_bind_t& key : keep ) {
			const char* now = targets.m_binding ? targets.m_binding( targets.m_context, key.m_code ) : nullptr;
			// did the file bind it again?
			if( !now || plain_bind( now ) != plain_bind( key.m_file_bind ) )
				continue;

			if( targets.m_bind && targets.m_bind( targets.m_context, key.m_code, key.m_bind.c_str( ) ) )
				++bound;
		}

		return bound;
	}

	bool undo_import( const apply_targets_t& targets, std::string& error ) {
		snapshot_t snapshot;

		if( !read_snapshot( targets.m_user_data, snapshot, error ) )
			return false;

		// binds and rows.
		for( const bind_before_t& bind : snapshot.m_binds ) {
			if( targets.m_bind )
				targets.m_bind( targets.m_context, bind.m_code, bind.m_before.c_str( ) );
		}

		for( const setting_before_t& row : snapshot.m_settings ) {
			// a row that waits for another is stored back as it was.
			const char* value = row.m_step.m_value.c_str( );
			if( !( targets.m_write && targets.m_write( targets.m_context, row.m_step, value ) ) && targets.m_store )
				targets.m_store( targets.m_context, row.m_step, value );
		}

		// values by place.
		for( const places_before_t& places : snapshot.m_places ) {
			const std::vector< settings::row_places_t > rows = settings::parse_places( places.m_before.c_str( ) );

			if( targets.m_set_places )
				targets.m_set_places( targets.m_context, places.m_setting.c_str( ),
				                      rows.empty( ) ? std::vector< settings::exception_t >{ }
				                                    : rows.front( ).m_exceptions );
		}

		// the actions it added.
		for( const std::uint32_t id : snapshot.m_actions ) {
			if( targets.m_actions )
				targets.m_actions->erase( id );
		}

		// trigger files back, or gone when there was none.
		for( const trigger_before_t& file : snapshot.m_triggers ) {
			const std::string path = triggers::user_path( targets.m_user_data.c_str( ), file.m_map.c_str( ) );
			std::error_code   remove_error;

			if( file.m_existed )
				write_file( path, file.m_before );
			else
				fs::remove( fs::u8path( path ), remove_error );
		}

		// and the snapshot itself.
		std::error_code remove_error;
		fs::remove( fs::u8path( undo_path( targets.m_user_data ) ), remove_error );

		return true;
	}
}
