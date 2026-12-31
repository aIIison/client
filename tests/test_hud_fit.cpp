#include "hud/hud_editor.h"
#include "hud/hud_options.h"
#include "elements/commit_field.h"
#include "elements/find_field.h"
#include "elements/keep_in_view.h"

#include "ui_test_support.h"
#include "hud_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "ui_backend.h"
#include "ui_scale.h"
#include "ui_sounds.h"

#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <RmlUi/Core.h>

namespace p2sr::tests {
	namespace {
		// the speed and timer panels drop their fixed width with the meter,
		// the pace and the splits it was meant for. the layout test
		// below can't tell: it reads every list as shown.
		bool test_hud_hidden_parts_free_space( ) {
			const auto holds = []( const char* file, const char* text ) {
				return read_text( fixture_path( file ) ).find( text ) != std::string::npos;
			};

			return holds( "../src/ui/screens/hud/speed.rml", "data-class-metered=\"option_meter\"" ) &&
			       holds( "../src/ui/screens/hud/speed.rml", "#hud-content.metered" ) &&
			       holds( "../src/ui/screens/hud/timer.rml", "data-class-lean=" ) &&
			       holds( "../src/ui/screens/hud/timer.rml", ".lean .width-floor" );
		}

		// a data-class expression of a HUD document, read the way the
		// element's model would: option_<id> from the option values, anything
		// else as shown (a number 1, a list of one, a non-empty text).
		struct hud_expression_t {
			const std::string&                           m_text;
			const std::map< std::string, std::int32_t >& m_view;
			std::size_t                                  m_at{ };

			void skip( ) {
				while( m_at < m_text.size( ) && m_text[ m_at ] == ' ' )
					++m_at;
			}

			bool take( const char* token ) {
				skip( );
				const std::size_t length = std::strlen( token );
				if( m_text.compare( m_at, length, token ) != 0 )
					return false;

				m_at += length;
				return true;
			}

			double primary( ) {
				skip( );

				if( take( "!" ) )
					return primary( ) == 0.0 ? 1.0 : 0.0;

				if( take( "(" ) ) {
					const double value = either( );
					take( ")" );

					return value;
				}

				if( take( "''" ) )
					return 0.0;

				const std::size_t start = m_at;
				while( m_at < m_text.size( ) && ( std::isalnum( static_cast< unsigned char >( m_text[ m_at ] ) ) ||
				                                  m_text[ m_at ] == '_' || m_text[ m_at ] == '.' ) )
					++m_at;

				const std::string word = m_text.substr( start, m_at - start );
				if( !word.empty( ) && std::isdigit( static_cast< unsigned char >( word[ 0 ] ) ) )
					return std::atof( word.c_str( ) );

				const auto found = m_view.find( word.rfind( "option_", 0 ) == 0 ? word.substr( 7 ) : "" );
				return found != m_view.end( ) ? found->second : 1.0;
			}

			double compared( ) {
				const double left = primary( );

				if( take( "==" ) )
					return left == primary( ) ? 1.0 : 0.0;

				if( take( "!=" ) )
					return left != primary( ) ? 1.0 : 0.0;

				return left;
			}

			double both( ) {
				double value = compared( );
				while( take( "&&" ) )
					value = ( compared( ) != 0.0 && value != 0.0 ) ? 1.0 : 0.0;

				return value;
			}

			double either( ) {
				double value = both( );
				while( take( "||" ) )
					value = ( both( ) != 0.0 || value != 0.0 ) ? 1.0 : 0.0;

				return value;
			}
		};

		// a HUD document as the test lays it out: stylesheets inline (no path to resolve), no data model, every
		// {{ value }} a short number and every list's template shown once, as plain elements.
		std::string hud_document_text( const std::string& path ) {
			std::string       text   = read_text( path );
			const std::string folder = std::filesystem::path{ path }.parent_path( ).u8string( ) + "/";

			for( std::size_t link = text.find( "<link " ); link != std::string::npos;
			     link             = text.find( "<link ", link ) ) {
				const std::size_t end  = text.find( "/>", link );
				const std::size_t href = text.find( "href=\"", link );

				const std::size_t close = href == std::string::npos ? std::string::npos : text.find( '"', href + 6 );
				if( end == std::string::npos || close == std::string::npos || close > end )
					return { };

				const std::string sheet = "<style>" + read_text( folder + text.substr( href + 6, close - href - 6 ) ) +
				                          "</style>";
				text.replace( link, end + 2 - link, sheet );
				link += sheet.size( );
			}

			for( std::size_t value = text.find( "{{" ); value != std::string::npos; value = text.find( "{{", value ) ) {
				const std::size_t end = text.find( "}}", value );
				if( end == std::string::npos )
					return { };

				text.replace( value, end + 2 - value, "00" );
			}

			// a list's template is only parsed when data-for is gone.
			for( const char* attribute : { " data-model=\"", " data-for=\"" } ) {
				for( std::size_t at = text.find( attribute ); at != std::string::npos;
				     at             = text.find( attribute, at ) ) {
					const std::size_t end = text.find( '"', at + std::strlen( attribute ) );
					if( end == std::string::npos )
						return { };

					text.erase( at, end + 1 - at );
				}
			}

			return text;
		}

		// a class an element binds, with its expression.
		struct bound_class_t {
			Rml::Element* m_element;
			std::string   m_name;
			std::string   m_expression;
		};

		// the bound classes under panel; returns how many values lack a width of their own.
		std::size_t collect_bound_classes( Rml::Element* panel, const std::string& id,
		                                   std::vector< bound_class_t >& bound ) {
			std::vector< Rml::Element* > stack{ panel };
			std::size_t                  failures{ };
			while( !stack.empty( ) ) {
				Rml::Element* at = stack.back( );
				stack.pop_back( );

				// its data-class attributes, "&amp;" read back.
				for( const auto& [ name, value ] : at->GetAttributes( ) ) {
					if( name.rfind( "data-class-", 0 ) == 0 ) {
						std::string expression = value.Get< Rml::String >( );
						for( std::size_t amp = expression.find( "&amp;" ); amp != std::string::npos;
						     amp             = expression.find( "&amp;" ) )
                            expression.replace( amp, 5, "&" );
						bound.push_back( { at, name.substr( 11 ), expression } );
					}
				}

				for( int child = 0; child < at->GetNumChildren( ); ++child )
					stack.push_back( at->GetChild( child ) );

				// a value is as wide as its text, from its width in the
				// model (.fit), on it or on its number.
				if( at->IsClassSet( "readout-value" ) ) {
					bool fits = false;
					for( int child = -1; !fits && child < at->GetNumChildren( ); ++child ) {
						Rml::Element* number = child < 0 ? at : at->GetChild( child );

						fits = number->IsClassSet( "fit" ) && number->HasAttribute( "data-style-width" );
					}

					if( !fits ) {
						std::printf( "\n  %s: %s has no width of its own", id.c_str( ), at->GetAddress( ).c_str( ) );
						++failures;
					}
				}
			}

			return failures;
		}

		using option_view_t = std::map< std::string, std::int32_t >;

		// the option values to try: the defaults, every toggle on and off at once, each alone
		// on and each alone off, and each choice's every pick over the defaults.
		std::vector< option_view_t > option_views( const hud::option_table_t& table ) {
			option_view_t                defaults;
			std::vector< std::size_t >   toggles;
			std::vector< option_view_t > views;

			for( std::size_t option = hud::common_option_count; option < table.count( ); ++option ) {
				const hud::option_t* entry = table.at( option );
				defaults[ entry->m_id ]    = entry->m_default;

				if( entry->m_type == hud::option_type_t::toggle )
					toggles.push_back( option );
			}

			// the toggles, together and one by one.
			std::vector< option_view_t > toggled{ defaults };

			for( const std::int32_t all : { 0, 1 } ) {
				auto view = defaults;

				for( const std::size_t option : toggles )
					view[ table.at( option )->m_id ] = all;

				toggled.push_back( view );

				for( const std::size_t option : toggles ) {
					auto single                        = view;
					single[ table.at( option )->m_id ] = 1 - all;
					toggled.push_back( single );
				}
			}

			// and every pick of each choice over each of those.
			for( const auto& view : toggled ) {
				views.push_back( view );

				for( std::size_t option = hud::common_option_count; option < table.count( ); ++option ) {
					const hud::option_t* entry = table.at( option );
					for( std::int32_t pick = 0; entry->m_type == hud::option_type_t::choice &&
					                            pick < static_cast< std::int32_t >( entry->m_choice_count );
					     ++pick ) {
						auto chosen           = view;
						chosen[ entry->m_id ] = pick;
						views.push_back( chosen );
					}
				}
			}

			return views;
		}

		// whether the panel's room is just what shows in it, and what keeps room showing nothing.
		struct room_t {
			std::string m_empty;
			bool        m_fits{ };
			float       m_left{ };
			float       m_top{ };
			float       m_right{ };
			float       m_bottom{ };
		};

		room_t measure_room( Rml::Element* panel ) {
			// what shows: an element with text of its own or with no
			// element showing inside it. one whose every part is hidden
			// shows nothing and must take no room.
			float                        left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
			std::string                  empty;
			std::vector< Rml::Element* > walk;

			for( int child = 0; child < panel->GetNumChildren( ); ++child )
				walk.push_back( panel->GetChild( child ) );
			while( !walk.empty( ) ) {
				Rml::Element* at = walk.back( );
				walk.pop_back( );

				if( at->GetTagName( ) == "#text" || !at->IsVisible( ) )
					continue;

				bool text_of_its_own = false, parts = false, parts_shown = false;

				for( int child = 0; child < at->GetNumChildren( ); ++child ) {
					Rml::Element* part = at->GetChild( child );
					if( auto* words = rmlui_dynamic_cast< Rml::ElementText* >( part ) )
						text_of_its_own = text_of_its_own ||
						                  words->GetText( ).find_first_not_of( " \t\r\n" ) != Rml::String::npos;
					else {
						parts       = true;
						parts_shown = parts_shown || part->IsVisible( );
						walk.push_back( part );
					}
				}

				const Rml::Vector2f size   = at->GetBox( ).GetSize( Rml::BoxArea::Border );
				const Rml::Vector2f offset = at->GetAbsoluteOffset( Rml::BoxArea::Border );

				if( size.x <= 0.5f || size.y <= 0.5f || ( parts_shown && !text_of_its_own ) )
					continue;

				if( parts && !text_of_its_own ) {
					empty = at->GetAddress( );
					continue;
				}

				left   = std::min< float >( left, offset.x );
				top    = std::min< float >( top, offset.y );
				right  = std::max< float >( right, offset.x + size.x );
				bottom = std::max< float >( bottom, offset.y + size.y );
			}

			const Rml::Vector2f inside = panel->GetAbsoluteOffset( Rml::BoxArea::Content );
			const Rml::Vector2f room   = panel->GetBox( ).GetSize( Rml::BoxArea::Content );
			const bool          shown  = right > left;

			// the spare room on each side.
			const bool fits = !shown || ( left - inside.x <= 1.5f && top - inside.y <= 1.5f &&
			                              inside.x + room.x - right <= 1.5f && inside.y + room.y - bottom <= 1.5f );
			return {
			    empty, fits, left - inside.x, top - inside.y, inside.x + room.x - right, inside.y + room.y - bottom };
		}

		void report_room( const std::string& id, const option_view_t& view, const room_t& room ) {
			std::string options;

			for( const auto& [ option, value ] : view )
				options += " " + option + "=" + std::to_string( value );

			if( !room.m_empty.empty( ) )
				std::printf( "\n  %s:%s: %s shows nothing but keeps its room", id.c_str( ), options.c_str( ),
				             room.m_empty.c_str( ) );
			else
				std::printf( "\n  %s:%s: room left around what shows (%.0f %.0f %.0f %.0f)", id.c_str( ),
				             options.c_str( ), room.m_left, room.m_top, room.m_right, room.m_bottom );
		}

		bool load_fonts( std::initializer_list< const char* > names ) {
			bool loaded = true;

			for( const char* font : names )
				loaded = loaded && Rml::LoadFontFace( fixture_path(
				                       ( std::string{ "../src/ui/theme/fonts/" } + font + ".ttf" ).c_str( ) ) );

			return loaded;
		}

		// one element's document through every option mix; returns what didn't fit.
		std::size_t element_keeps_room( Rml::Context& context, moving_clock_t& log, const hud::HudRegistry& registry,
		                                std::size_t index, std::size_t& checked ) {
			std::size_t failures{ };

			const hud::hud_element_t* element = registry.element( index );
			const std::string         text =
			    hud_document_text( fixture_path( ( "../src/ui/" + element->m_document ).c_str( ) ) );
			Rml::ElementDocument* document = text.empty( ) ? nullptr : context.LoadDocumentFromMemory( text );

			// the element's content, or its root.
			Rml::Element* panel = document ? document->GetElementById( "hud-content" ) : nullptr;
			if( document && !panel )
				panel = document->GetFirstChild( );

			if( !panel ) {
				std::printf( "\n  %s: not laid out", element->m_id.c_str( ) );
				++failures;

				if( document )
					document->Close( );

				return failures;
			}

			document->Show( );

			// every element's bound classes, and its values' widths.
			std::vector< bound_class_t > bound;
			failures += collect_bound_classes( panel, element->m_id, bound );

			const hud::option_table_t table = registry.options( index );
			const auto                views = option_views( table );

			for( const auto& view : views ) {
				// set the classes these options give, and let widths settle.
				for( const bound_class_t& entry : bound ) {
					hud_expression_t expression{ entry.m_expression, view };
					entry.m_element->SetClass( entry.m_name, expression.either( ) != 0.0 );
				}

				for( int frame = 0; frame < 6; ++frame ) {
					context.Update( );
					log.m_time += 0.05;
				}

				++checked;

				const room_t room = measure_room( panel );
				if( room.m_empty.empty( ) && room.m_fits )
					continue;

				++failures;
				report_room( element->m_id, view, room );
			}

			document->Close( );

			return failures;
		}

		// every built-in HUD element, in every layout and option mix: no part that shows nothing keeps a box, and
		// what shows reaches every edge of the panel, each value as wide as its text (hud_element.rcss, .fit).
		bool test_hud_every_part_gives_space_back( ) {
			hud_world_t world;

			if( !world.start( ) )
				return false;

			moving_clock_t log;
			list_render_t  render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			const bool  fonts = load_fonts( { "BarlowCondensed-Regular", "BarlowCondensed-Medium",
			                                  "BarlowCondensed-SemiBold", "Inter-Medium" } );
			std::size_t checked{ }, failures{ };

			Rml::Context*           context  = fonts ? Rml::CreateContext( "hud_every_part", { 1280, 720 } ) : nullptr;
			const hud::HudRegistry& registry = world.m_hud.registry( );
			for( std::size_t index = 0; context && index < registry.count( ); ++index )
				failures += element_keeps_room( *context, log, registry, index, checked );

			Rml::RemoveContext( "hud_every_part" );
			Rml::Shutdown( );

			if( failures )
				std::printf( "\n" );

			return context && checked > 0 && failures == 0;
		}

		// the track's markup with its row once per option; empty when the row isn't there.
		std::string options_markup( std::string markup, std::size_t rows ) {
			const std::size_t slot = markup.find( "<div data-for=\"option : options\">" );
			if( slot == std::string::npos )
				return { };

			// one slot, without bindings or placeholders.
			markup.replace( slot, std::strlen( "<div data-for=\"option : options\">" ), "<div class=\"option-slot\">" );

			for( std::size_t at = markup.find( " data-" ); at != std::string::npos; at = markup.find( " data-", at ) ) {
				const std::size_t quote = markup.find( '"', markup.find( '=', at ) + 2 );
				markup.erase( at, quote + 1 - at );
			}

			for( std::size_t at = markup.find( "{{" ); at != std::string::npos; at = markup.find( "{{", at ) )
				markup.erase( at, markup.find( "}}", at ) + 2 - at );

			// the row once per option, as the list would make it.
			const std::size_t row_at   = markup.find( "<div class=\"option-slot\">" );
			std::size_t       slot_end = row_at + 1;
			for( int depth = 1; depth > 0 && slot_end != std::string::npos; ) {
				const std::size_t open  = markup.find( "<div", slot_end );
				const std::size_t close = markup.find( "</div>", slot_end );
				const bool        empty = open < close && markup[ markup.find( '>', open ) - 1 ] == '/';  // <div .../>
				if( open >= close )
					--depth;

				else if( !empty )
					++depth;

				slot_end = ( open < close ? open : close ) + 1;
			}

			slot_end += std::strlen( "</div>" ) - 1;
			const std::string template_row = markup.substr( row_at, slot_end - row_at );

			for( std::size_t index = 1; index < rows; ++index )
				markup.insert( slot_end, template_row );

			return markup;
		}

		void fill_option_rows( const std::vector< Rml::Element* >& slots, const hud::option_table_t& table ) {
			// each row as the editor fills it: its heading, label and only
			// its own control, with its choices.
			for( std::size_t index = 0; index < table.count( ); ++index ) {
				const hud::option_t& option = *table.at( hud::option_in_row( table, index ) );
				Rml::ElementList     parts;
				slots[ index ]->GetElementsByClassName( parts, "panel-option-heading" );

				const char* heading = hud::row_heading( table, index );
				if( heading[ 0 ] )
					parts[ 0 ]->SetInnerRML( heading );
				else
					parts[ 0 ]->GetParentNode( )->RemoveChild( parts[ 0 ] );

				parts.clear( );
				slots[ index ]->GetElementsByClassName( parts, "panel-option-label" );
				parts[ 0 ]->SetInnerRML( option.m_label );

				Rml::Element* const row = parts[ 0 ]->GetParentNode( );
				for( int child = row->GetNumChildren( ) - 1; child > 0; --child ) {
					Rml::Element* control = row->GetChild( child );

					const bool toggle = control->IsClassSet( "toggle" ) && option.m_type == hud::option_type_t::toggle;
					const bool choice = control->IsClassSet( "segmented" ) &&
					                    option.m_type == hud::option_type_t::choice;

					const bool number = control->IsClassSet( "panel-option-number" ) &&
					                    option.m_type == hud::option_type_t::number;
					if( !toggle && !choice && !number ) {
						row->RemoveChild( control );
						continue;
					}

					for( int segment = control->GetNumChildren( ) - 1; choice && segment >= 0; --segment ) {
						if( static_cast< std::size_t >( segment ) >= option.m_choice_count )
							control->RemoveChild( control->GetChild( segment ) );
						else
							control->GetChild( segment )->SetInnerRML( option.m_choices[ segment ].m_label );
					}
				}
			}
		}

		void settle( moving_clock_t& clock, Rml::Context& context, int updates ) {
			for( int update = 0; update < updates; ++update ) {
				clock.m_time += 0.05;
				context.Update( );
			}
		}

		Rml::Element* options_panel( Rml::ElementDocument* document ) {
			Rml::ElementList panels;
			document->GetElementsByClassName( panels, "options" );

			return panels[ 0 ];
		}

		std::size_t options_panel_off_screen( Rml::ElementDocument* document, Rml::Element* scroll,
		                                      const int ( &screen )[ 2 ] ) {
			// on screen, clear of the bar's strip, and scrolling inside.
			Rml::Element* const panel  = options_panel( document );
			const float         height = static_cast< float >( screen[ 1 ] );
			const Rml::Vector2f at     = panel->GetAbsoluteOffset( Rml::BoxArea::Border );
			const Rml::Vector2f size   = panel->GetBox( ).GetSize( Rml::BoxArea::Border );
			const float         strip  = hud::editor_bar_strip( static_cast< float >( screen[ 0 ] ), height );
			const bool          capped = at.y >= strip && at.y + size.y <= height - strip && size.y > 0.0f;

			const bool overflows = scroll->GetScrollHeight( ) > scroll->GetClientHeight( ) + 1.0f;
			if( !capped || !overflows ) {
				std::printf( "\n  %dx%d: panel %.0f to %.0f of %.0f, scrolls %d", screen[ 0 ], screen[ 1 ], at.y,
				             at.y + size.y, height, overflows );
				return 1;
			}

			return 0;
		}

		std::size_t option_labels_cut( Rml::Element* panel, const std::vector< Rml::Element* >& slots,
		                               const hud::option_table_t& table, const int ( &screen )[ 2 ] ) {
			std::size_t failures{ };

			// every label whole, beside its control or over it, and the
			// control inside the panel's content.
			const float right = panel->GetAbsoluteOffset( Rml::BoxArea::Content ).x +
			                    panel->GetBox( ).GetSize( Rml::BoxArea::Content ).x;

			for( std::size_t index = 0; index < table.count( ); ++index ) {
				Rml::ElementList rows;
				slots[ index ]->GetElementsByClassName( rows, "panel-option" );
				Rml::Element* const label   = rows[ 0 ]->GetChild( 0 );
				Rml::Element* const control = rows[ 0 ]->GetChild( 1 );
				const float         label_x = label->GetAbsoluteOffset( Rml::BoxArea::Border ).x +
				                      label->GetBox( ).GetSize( Rml::BoxArea::Border ).x;
				const float label_y = label->GetAbsoluteOffset( Rml::BoxArea::Border ).y +
				                      label->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
				const Rml::Vector2f place = control->GetAbsoluteOffset( Rml::BoxArea::Border );
				const float         end   = place.x + control->GetBox( ).GetSize( Rml::BoxArea::Border ).x;

				const bool apart = label_x <= place.x + 0.5f || label_y <= place.y + 0.5f;
				if( !apart || end > right + 0.5f ) {
					std::printf( "\n  %dx%d: %s: label to %.0f, control %.0f to %.0f, panel to %.0f", screen[ 0 ],
					             screen[ 1 ], table.at( index )->m_label, label_x, place.x, end, right );
					++failures;
				}
			}

			return failures;
		}

		std::size_t option_focus_not_followed( moving_clock_t& clock, Rml::Context& context, Rml::Element* scroll,
		                                       const std::vector< Rml::Element* >& slots, const int ( &screen )[ 2 ] ) {
			// the last option focused scrolls into view whole; a new
			// selection (the serial) back to the top.
			slots.back( )->GetChild( 0 )->SetAttribute( "on", "" );
			settle( clock, context, 40 );
			const float view_top    = scroll->GetAbsoluteOffset( Rml::BoxArea::Padding ).y;
			const float view_bottom = view_top + scroll->GetClientHeight( );
			const float row_top     = slots.back( )->GetAbsoluteOffset( Rml::BoxArea::Border ).y;
			const float row_bottom  = row_top + slots.back( )->GetBox( ).GetSize( Rml::BoxArea::Border ).y;
			const float scrolled    = scroll->GetScrollTop( );
			const bool  in_view     = scrolled > 0.0f && row_top >= view_top - 0.5f && row_bottom <= view_bottom + 0.5f;

			// a new selection goes back to the top.
			scroll->GetChild( 0 )->GetChild( 0 )->SetAttribute( "on", "1" );
			settle( clock, context, 40 );

			const bool top = scroll->GetScrollTop( ) < 0.5f;
			if( !in_view || !top ) {
				std::printf( "\n  %dx%d: last option %.0f to %.0f in %.0f to %.0f (scrolled %.0f), back to top %d",
				             screen[ 0 ], screen[ 1 ], row_top, row_bottom, view_top, view_bottom, scrolled, top );
				return 1;
			}

			return 0;
		}

		// a built-in element's option table; empty when there is no such element.
		hud::option_table_t options_of( const hud::HudRegistry& registry, const char* id ) {
			for( std::size_t index = 0; index < registry.count( ); ++index ) {
				if( registry.element( index )->m_id == id )
					return registry.options( index );
			}

			return { };
		}

		// the editor's panel with a row per option of the table; empty when its markup isn't there.
		std::string options_page( const hud::option_table_t& table ) {
			// the panel's markup, its row once (the list's template) and no bindings.
			const std::string page     = read_text( fixture_path( "../src/ui/screens/hud_editor/hud_editor.rml" ) );
			const std::size_t style    = page.find( "<style>" );
			const std::size_t style_to = page.find( "</style>" );
			const std::size_t track    = page.find( "<div class=\"options-track\">" );
			const std::size_t track_to = page.find( "<div class=\"share-track\">" );

			if( style == std::string::npos || style_to == std::string::npos || track == std::string::npos ||
			    track_to == std::string::npos || table.count( ) <= hud::common_option_count ) {
				return { };
			}

			const std::string markup = options_markup( page.substr( track, track_to - track ), table.count( ) );
			if( markup.empty( ) )
				return { };

			// with the theme's styles and the screen's own.
			return "<rml><head><style>" + read_text( fixture_path( "../src/ui/theme/theme.rcss" ) ) +
			       read_text( fixture_path( "../src/ui/theme/components.rcss" ) ) +
			       page.substr( style + 7, style_to - style - 7 ) + "</style></head><body>" + markup + "</body></rml>";
		}

		// one screen size of the test below; returns what didn't fit.
		std::size_t options_panel_fails( moving_clock_t& clock, bool fonts, const std::string& text,
		                                 const hud::option_table_t& table, const int ( &screen )[ 2 ] ) {
			// load the panel at this size.
			Rml::Context*         context  = fonts ? Rml::CreateContext( "hud_options_panel", { screen[ 0 ], screen[ 1 ] } )
			                                       : nullptr;
			Rml::ElementDocument* document = context ? context->LoadDocumentFromMemory( text ) : nullptr;
			Rml::ElementList      found;

			if( document )
				document->GetElementsByClassName( found, "option-slot" );

			Rml::ElementList scrolls;

			if( document )
				document->GetElementsByClassName( scrolls, "options-scroll" );

			if( found.size( ) != table.count( ) || scrolls.size( ) != 1 ) {
				std::printf( "\n  %dx%d: no options panel (%d rows, %d lists)", screen[ 0 ], screen[ 1 ],
				             static_cast< int >( found.size( ) ), static_cast< int >( scrolls.size( ) ) );
				if( context )
					Rml::RemoveContext( "hud_options_panel" );

				return 1;
			}

			context->SetDensityIndependentPixelRatio( ui_dp_ratio( static_cast< float >( screen[ 1 ] ) ) );
			document->Show( );
			Rml::Element* const scroll = scrolls[ 0 ];

			fill_option_rows( { found.begin( ), found.end( ) }, table );
			const std::vector< Rml::Element* > slots( found.begin( ), found.end( ) );

			settle( clock, *context, 20 );

			std::size_t failures = options_panel_off_screen( document, scroll, screen );

			failures += option_labels_cut( options_panel( document ), slots, table, screen );

			failures += option_focus_not_followed( clock, *context, scroll, slots, screen );

			document->Close( );
			Rml::RemoveContext( "hud_options_panel" );

			return failures;
		}

		// the editor's options panel with the longest table (Performance), at 720p and 1080p: it stays on screen and
		// scrolls inside, every label and control shows whole, and a focused option scrolls into view, a new
		// selection back to the top.
		bool test_hud_options_panel_fits( ) {
			hud_world_t world;

			if( !world.start( ) )
				return false;

			// the Performance element's options, the longest table.
			const hud::option_table_t table = options_of( world.m_hud.registry( ), "performance" );
			const std::string         text  = options_page( table );
			if( text.empty( ) )
				return false;

			moving_clock_t clock;
			list_render_t  render;
			Rml::SetSystemInterface( &clock );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			register_keep_in_view_element( );

			const bool fonts = load_fonts( { "BarlowCondensed-Regular", "BarlowCondensed-Medium",
			                                 "BarlowCondensed-SemiBold", "Inter-Medium" } );

			std::size_t failures = fonts ? 0 : 1;
			const int   screens[][ 2 ]{ { 1280, 720 }, { 1920, 1080 } };

			for( const auto& screen : screens ) {
				// load the panel at this size.
				failures += options_panel_fails( clock, fonts, text, table, screen );
			}

			Rml::Shutdown( );

			if( failures )
				std::printf( "\n" );

			return failures == 0;
		}

		// a number's box is as wide as the font draws its text, so a panel has as much room at its right as at its left.
		bool test_hud_text_width( ) {
			moving_clock_t log;
			list_render_t  render;
			Rml::SetSystemInterface( &log );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			constexpr int             size{ 1000 };
			Rml::FontEngineInterface& fonts = *Rml::GetFontEngineInterface( );
			const Rml::String         language;
			const Rml::FontFaceHandle font   = load_fonts( { "BarlowCondensed-SemiBold" } )
			                                       ? fonts.GetFontFaceHandle( "barlow condensed", Rml::Style::FontStyle::Normal,
			                                                                  Rml::Style::FontWeight{ 600 }, size )
			                                       : Rml::FontFaceHandle{ };
			bool                      passed = font != Rml::FontFaceHandle{ };

			for( const Rml::String text : { "0123456789", "9.15", "-88.26", "+12", "67%", "30 / 144", "\xE2\x80\x94" } ) {
				const float drawn = passed ? static_cast< float >( fonts.GetStringWidth( font, text, { language } ) ) : 0.0f;
				const float wide  = hud::text_width( text.c_str( ) ) * size;
				if( std::fabs( drawn - wide ) <= 5.0f )
					continue;

				std::printf( "\n  %s: %.0f wide, its box %.0f", text.c_str( ), drawn, wide );
				passed = false;
			}

			Rml::Shutdown( );
			return passed;
		}

		constexpr test_t tests[]{
		    { "hud text width", test_hud_text_width },
		    { "hud hidden parts free space", test_hud_hidden_parts_free_space },
		    { "hud every part gives space back", test_hud_every_part_gives_space_back },
		    { "hud options panel fits", test_hud_options_panel_fits },
		};
	}

	const add_tests_t add{ tests };
}
