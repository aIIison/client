#include "held_values.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/step_rows.h"
#include "find_or_add.h"
#include "game_options/game_options_screen.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace p2sr::settings {
	using custom_actions::CustomActions;
	using custom_actions::step_kind_t;
	using custom_actions::step_t;

	namespace {
		// long enough for a queued command to run.
		constexpr int most_looks{ 30 };

		// the engine may write a number another way than it was sent.
		bool same_value( const std::string& left, const std::string& right ) {
			double first{ };
			double second{ };

			if( left == right )
				return true;

			if( !parse_decimal( left, first ) || !parse_decimal( right, second ) )
				return false;

			return std::fabs( first - second ) <= 1e-5 * std::max( std::fabs( first ), std::fabs( second ) );
		}

		// -- the record: "<kind><name>|<set>|<own>;" for each value --

		constexpr char option_mark{ 'o' };
		constexpr char row_mark{ 'r' };

		bool recordable( const std::string& text ) noexcept {
			return !text.empty( ) && text.find_first_of( "|;\"\r\n" ) == std::string::npos;
		}

		// empty for a text the record can't carry.
		template < typename value_t >
		std::string record_text( const value_t& value ) {
			if( !recordable( value.m_sent ) || !recordable( value.m_own ) )
				return { };

			return ( value.m_kind == held_kind_t::option ? option_mark : row_mark ) + value.m_name + "|" +
			       value.m_sent + "|" + value.m_own + ";";
		}

		// takes the text up to the mark, and the mark, off the front.
		std::string take_until( std::string& text, char mark ) {
			const std::size_t end   = std::min( text.find( mark ), text.size( ) );
			const std::string taken = text.substr( 0, end );
			text.erase( 0, end + 1 );

			return taken;
		}
	}

	HeldValues::HeldValues( ) : SelfAdding{ "held_values", stage_t::run } {
	}

	void HeldValues::install( ) {
		m_record = find_or_add( config( ),
		                        { record_setting, "client", "State", "Held values",
		                          "What a snap or a custom action still held, and the player's own values.",
		                          setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		if( m_record == invalid_setting )
			fail( "the config refused their setting" );

		listen< &HeldValues::on_frame >( );
		listen< &HeldValues::on_level_start >( );
	}

	void HeldValues::remove( ) {
		m_held.clear( );
		m_left.clear( );
		m_record  = invalid_setting;
		m_setting = 0;
		m_looks   = 0;
	}

	// -- finding and reading --

	// as the game or the setting has it, not as its row shows it. empty for one that isn't there.
	std::string HeldValues::read( held_kind_t kind, const std::string& name ) const {
		if( kind == held_kind_t::row ) {
			std::string text;

			return get< CustomActions >( ).read_step( { step_kind_t::setting, name, "" }, text ) ? text : "";
		}

		if( const sdk::ConVar* const variable = game( ).find_variable( name.c_str( ) ) )
			return variable->GetString( );

		// a row with a command of the client's behind it.
		float value{ };

		return client( ).variable_value( name.c_str( ), value ) ? format_decimal( value ) : "";
	}

	HeldValues::held_t* HeldValues::find( held_kind_t kind, const std::string& name ) noexcept {
		for( held_t& held : m_held ) {
			if( held.m_kind == kind && held.m_name == name )
				return &held;
		}

		return nullptr;
	}

	bool HeldValues::holds( held_kind_t kind, const char* name ) const noexcept {
		return std::any_of( m_held.begin( ), m_held.end( ),
		                    [ & ]( const held_t& held ) { return held.m_kind == kind && held.m_name == name; } );
	}

	std::string HeldValues::without( holder_t holder, held_kind_t kind, const char* name ) {
		look( );
		const held_t* held = find( kind, name );

		if( !held )
			return read( kind, name );

		for( auto layer = held->m_layers.rbegin( ); layer != held->m_layers.rend( ); ++layer ) {
			if( layer->m_holder != holder )
				return layer->m_text;
		}

		return held->m_own;
	}

	void HeldValues::add_held( player_cvars_t& held ) {
		look( );

		for( const held_t& each : m_held ) {
			if( each.m_kind == held_kind_t::option )
				held.push_back( { each.m_name, each.m_own } );
		}
	}

	// -- following them --

	// false once the player changed it, or once their own value is back.
	bool HeldValues::still_held( held_t& held ) const {
		const std::string live = read( held.m_kind, held.m_name );

		if( live.empty( ) )
			return true;

		if( same_value( live, held.m_sent ) )
			held.m_seen = true;
		else if( held.m_seen )
			return false;

		const bool back = held.m_seen && held.m_layers.empty( ) && same_value( held.m_sent, held.m_own );
		return !back;
	}

	void HeldValues::look( ) {
		const auto gone = std::remove_if( m_held.begin( ), m_held.end( ),
		                                  [ this ]( held_t& held ) { return !still_held( held ); } );

		if( gone == m_held.end( ) )
			return;

		m_held.erase( gone, m_held.end( ) );
		keep_record( );
	}

	void HeldValues::on_frame( const frame_event_t& event ) {
		if( !m_left.empty( ) )
			put_back_left( );

		if( m_held.empty( ) )
			return;

		// a load may reset an option, which isn't the player's change.
		if( event.m_state->m_loading ) {
			for( held_t& held : m_held )
				held.m_seen = false;

			m_looks = most_looks;
			return;
		}

		if( m_looks == 0 )
			return;

		--m_looks;
		look( );

		if( m_looks == 0 )
			settle( );
	}

	// the commands have run: what the game made of a value it didn't take as it was sent (one out of its range,
	// or reset by a load) is what it holds from here on.
	void HeldValues::settle( ) {
		for( held_t& held : m_held ) {
			const std::string live = read( held.m_kind, held.m_name );

			if( !held.m_seen && !live.empty( ) )
				held.m_sent = live;

			held.m_seen = true;
		}

		m_held.erase( std::remove_if( m_held.begin( ), m_held.end( ),
		                              []( const held_t& held ) { return held.m_layers.empty( ) && !held.m_refused; } ),
		              m_held.end( ) );
		keep_record( );
	}

	// -- holding and letting go --

	HeldValues::change_t HeldValues::begin( holder_t holder, held_kind_t kind, const char* name ) {
		look( );
		++m_setting;

		return { holder, kind, name, read( kind, name ) };
	}

	void HeldValues::end( const change_t& change, const std::string& sent ) {
		--m_setting;

		if( sent.empty( ) || change.m_before.empty( ) || m_record == invalid_setting )
			return;

		m_left.erase( std::remove_if( m_left.begin( ), m_left.end( ),
		                              [ & ]( const left_t& left ) { return left.m_name == change.m_name; } ),
		              m_left.end( ) );

		held_t* held = find( change.m_kind, change.m_name );

		if( !held ) {
			held         = &m_held.emplace_back( );
			held->m_kind = change.m_kind;
			held->m_name = change.m_name;
			held->m_own  = change.m_before;
		}

		// the newest is on top, also when it set the value before.
		const holder_t          holder = change.m_holder;
		std::vector< layer_t >& layers = held->m_layers;
		layers.erase( std::remove_if( layers.begin( ), layers.end( ),
		                              [ holder ]( const layer_t& layer ) { return layer.m_holder == holder; } ),
		              layers.end( ) );
		layers.push_back( { holder, sent } );

		held->m_sent    = sent;
		held->m_seen    = false;
		held->m_refused = false;
		m_looks         = most_looks;

		look( );
		keep_record( );
	}

	bool HeldValues::write( held_kind_t kind, const std::string& name, const std::string& text, bool locks ) {
		++m_setting;
		const bool sent = kind == held_kind_t::row ? write_row( name, text, locks ) : send_option( name, text );
		--m_setting;

		return sent;
	}

	bool HeldValues::write_row( const std::string& name, const std::string& text, bool locks ) {
		const step_t step{ step_kind_t::setting, name, "" };

		if( locks )
			return get< CustomActions >( ).write_step( step, text.c_str( ) );

		return custom_actions::store_row( config( ), step, text.c_str( ) );
	}

	bool HeldValues::send_option( const std::string& name, const std::string& text ) {
		const std::string command = name + " \"" + text + "\"";

		if( !get< CustomActions >( ).run_step_command( command.c_str( ) ) )
			return false;

		// the video options are in a file of their own.
		const game_options::GameOptionsModel& options = get< game_options::GameOptionsScreen >( ).model( );

		if( options.in_video_config( options.find( name.c_str( ) ) ) )
			client( ).run_command( "mat_savechanges" );

		return true;
	}

	// a refused one keeps what it has, and the record the player's own value.
	void HeldValues::put_back( held_kind_t kind, const std::string& name, const std::string& text, bool locks ) {
		const bool sent = write( kind, name, text, locks );
		held_t*    held = find( kind, name );

		if( !held )
			return;

		held->m_refused = !sent;

		if( sent ) {
			held->m_sent = text;
			held->m_seen = false;
		}
	}

	void HeldValues::release( holder_t holder ) {
		look( );

		// setting a row can hold or release others, so what goes back is known first.
		std::vector< held_t > going;

		for( held_t& held : m_held ) {
			std::vector< layer_t >& layers = held.m_layers;
			auto                    layer  = layers.begin( );

			while( layer != layers.end( ) && layer->m_holder != holder )
				++layer;

			if( layer == layers.end( ) )
				continue;

			// only the newest one's value is in the game.
			const bool newest = layer + 1 == layers.end( );
			layers.erase( layer );

			if( newest )
				going.push_back( held );
		}

		if( going.empty( ) )
			return;

		for( const held_t& held : going )
			put_back( held.m_kind, held.m_name, held.m_layers.empty( ) ? held.m_own : held.m_layers.back( ).m_text,
			          true );

		m_looks = most_looks;

		look( );
		keep_record( );
	}

	// -- a game that ends with one held --

	void HeldValues::keep_record( ) {
		std::string text;

		const auto add = [ &text ]( const auto& each ) { text += record_text( each ); };
		std::for_each( m_held.begin( ), m_held.end( ), add );
		std::for_each( m_left.begin( ), m_left.end( ), add );

		config( ).set_text( m_record, text.c_str( ) );
	}

	// false for a damaged one. an option goes to the console, so its name is one word and its value a number.
	bool HeldValues::read_left( std::string text, left_t& left ) {
		const std::string marked = take_until( text, '|' );
		left.m_sent              = take_until( text, '|' );
		left.m_own               = text;

		if( marked.size( ) < 2 || !recordable( left.m_sent ) || !recordable( left.m_own ) )
			return false;

		left.m_kind = marked[ 0 ] == option_mark ? held_kind_t::option : held_kind_t::row;
		left.m_name = marked.substr( 1 );

		if( marked[ 0 ] == row_mark )
			return true;

		const auto in_a_name = []( char character ) { return letter_or_digit( character ) || character == '_'; };
		double     number{ };

		return marked[ 0 ] == option_mark && std::all_of( left.m_name.begin( ), left.m_name.end( ), in_a_name ) &&
		       parse_decimal( left.m_own, number );
	}

	void HeldValues::first_frame( ) {
		std::string text = config( ).text( m_record );

		while( !text.empty( ) ) {
			left_t left;

			if( read_left( take_until( text, ';' ), left ) )
				m_left.push_back( left );
		}

		put_back_left( );
		keep_record( );
	}

	// a value that isn't the one left is the player's own already.
	void HeldValues::put_back_left( ) {
		for( left_t& left : m_left ) {
			const bool there = same_value( read( left.m_kind, left.m_name ), left.m_sent );

			if( there && !left.m_going )
				write( left.m_kind, left.m_name, left.m_own, false );

			left.m_going = there;
		}
	}

	// the game's config has run for good.
	void HeldValues::on_level_start( const level_start_event_t& ) {
		if( m_left.empty( ) )
			return;

		m_left.clear( );
		keep_record( );
	}

	void HeldValues::end_rows( ) {
		look( );

		const std::vector< held_t > held = m_held;

		m_held.erase( std::remove_if( m_held.begin( ), m_held.end( ),
		                              []( const held_t& each ) { return each.m_kind == held_kind_t::row; } ),
		              m_held.end( ) );

		for( const held_t& each : held ) {
			if( each.m_kind == held_kind_t::row )
				write( each.m_kind, each.m_name, each.m_own, false );
		}

		keep_record( );
	}
}
