#include "client.h"

#include "bridge/engine_bridge.h"
#include "component.h"
#include "feature_table.h"
#include "game_display.h"
#include "performance_switch.h"
#include "run/run_mode.h"
#include "settings/feature_settings.h"
#include "text.h"
#include "version.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>

// what p2sr_status and p2sr_feature print.
namespace p2sr {

	namespace {
		// where the lines go.
		struct output_t {
			print_fn_t m_print;
			void*      m_context;

			// one line, printf-style.
			void line( const char* format, ... ) const {
				char         text[ 512 ];
				std::va_list arguments;

				va_start( arguments, format );
				std::vsnprintf( text, sizeof( text ), format, arguments );
				va_end( arguments );

				m_print( m_context, text );
			}
		};

		// -- one feature row --

		// a whole non-negative decimal number; anything else is rejected rather than coerced.
		bool parse_value( const char* text, int& value ) noexcept {
			std::int32_t parsed{ };

			if( !parse_whole( text, parsed ) || parsed < 0 )
				return false;

			value = parsed;
			return true;
		}

		const char* feature_state( const Client& client, feature_t which ) {
			if( !client.feature_available( which ) )
				return "unavailable";

			if( client.feature_active( which ) )
				return "active";

			return client.feature( which ) ? "off in run mode" : "off";
		}

		// one row, as p2sr_status and p2sr_feature list it. detail comes last; "" for none.
		void print_feature_row( const Client& client, feature_t which, const std::string& detail,
		                        const output_t& output ) {
			const feature_info_t& row = feature_info( which );

			output.line( "[p2sr]   %-18s %4d  %-16s %s%s%s", row.m_name, client.feature( which ),
			             feature_state( client, which ), run_status_name( row.m_run_status ),
			             detail.empty( ) ? "" : ", ", detail.c_str( ) );
		}

		// the row, with what the feature says it has done.
		void print_described_row( const Client& client, feature_t which, const output_t& output ) {
			const FeatureBase* const feature = client.components( ).feature( which );
			const std::string        detail  = feature && feature->works( ) ? feature->detail( ) : "";

			print_feature_row( client, which, detail, output );
		}

		// sets the row to the value typed; false, with the reason printed, when it can't be.
		bool set_row( Client& client, feature_t which, const char* value, const output_t& output ) {
			const feature_info_t& row = feature_info( which );

			// is it a number the row takes?
			int number{ };

			if( !parse_value( value, number ) || number > row.m_maximum ) {
				output.line( "[p2sr] usage: p2sr_feature %s <%d..%d>", row.m_name, row.m_minimum, row.m_maximum );

				return false;
			}

			// a timer never goes off.
			if( !number && settings::always_on( which ) ) {
				output.line( "[p2sr] %s is always on: hide the timer in the HUD editor", row.m_name );
				return false;
			}

			// a locked section says why its rows can't change.
			if( const char* lock = client.get< settings::FeatureSettings >( ).section_lock( which ) ) {
				output.line( "[p2sr] %s: %s", row.m_name, lock );
				return false;
			}

			if( !client.set_feature( which, number ) ) {
				output.line( "[p2sr] %s is unavailable on this build", row.m_name );
				return false;
			}

			// a performance row set by hand ends what p2sr_performance 0 remembered.
			if( performance_row( which ) )
				client.get< PerformanceSwitch >( ).forget( );

			return true;
		}

		// what the others say of themselves, each with its own lines.
		void print_components( const Client& client, const output_t& output ) {
			for( const Component* component : client.components( ).in_order( ) ) {
				std::istringstream lines{ component->status( ) };

				for( std::string line; std::getline( lines, line ); )
					output.line( "[p2sr]   %s", line.c_str( ) );
			}
		}

		// -- what went wrong --

		void print_issues( const Client& client, const output_t& output ) {
			// the render hook finds out late (after the engine loads) whether it can draw; its problem joins the
			// install failures.
			const char* render_problem = client.get< GameDisplay >( ).render( ).problem( );

			if( client.errors( ).empty( ) && !render_problem )
				return;

			output.line( "[p2sr]   issues:" );

			for( const std::string& error : client.errors( ) )
				output.line( "[p2sr]     - %s", error.c_str( ) );

			if( render_problem )
				output.line( "[p2sr]     - %s", render_problem );
		}
	}

	// p2sr_feature, as p2boost_fix does for its fixes, for every row.
	void Client::feature_command( int arguments, const char* name, const char* value, print_fn_t print,
	                              void* context ) {
		if( !print )
			return;

		const output_t output{ print, context };

		// no name: every row.
		if( arguments <= 1 ) {
			for( std::size_t index = 0; index < feature_count( ); ++index )
				print_described_row( *this, static_cast< feature_t >( index ), output );

			output.line( "[p2sr]   p2sr_feature <name> says what one does" );
			return;
		}

		// which row is it?
		const feature_t which = row_named( name );

		if( which == no_feature || arguments > 3 ) {
			output.line( "[p2sr] usage: p2sr_feature [name] [value]; run p2sr_feature for the list" );
			return;
		}

		// a value: set the row first.
		if( arguments == 3 && !set_row( *this, which, value, output ) )
			return;

		print_described_row( *this, which, output );

		// only a name: what the row does.
		if( arguments == 2 ) {
			const feature_info_t& row = feature_info( which );

			output.line( "[p2sr]   %s (%d..%d, default %d)", row.m_help, row.m_minimum, row.m_maximum, row.m_default );
		}
	}

	void Client::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		const output_t output{ print, context };

		// the client itself.
		output.line( "[p2sr] p2sr %s: %s, %s mode, active features: %s%s", version( ), m_started ? "started" : "not started",
		             run_mode_name( m_mode ), run_status_name( run_status( ) ), m_safe_mode ? ", safe mode" : "" );

		output.line( "[p2sr]   user data  %s", m_user_data.empty( ) ? "(none)" : m_user_data.c_str( ) );

		get< run_mode::RunMode >( ).print_status( print, context );

		// every feature row.
		for( std::size_t index = 0; index < feature_count( ); ++index )
			print_feature_row( *this, static_cast< feature_t >( index ), "", output );

		// what each of them is doing, and the engine bridge.
		print_components( *this, output );
		game( ).print_status( print, context );

		print_issues( *this, output );
	}

}
