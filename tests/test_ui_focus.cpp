#include "elements/commit_field.h"

#include "test_support.h"
#include "tests.h"
#include "ui_test_support.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/Input.h>

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

// what RmlUi's own focus does on a page: only a text field has it, and Tab goes between those. every screen moves and
// presses with its own keys, so nothing else may act on Enter, Space or Tab without showing it.
namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// a file of the UI: does anything but a text field, which shows that it has it, take RmlUi's focus?
		bool only_fields_take_focus( const std::string& name, const std::string& text ) {
			bool only = text.find( "tab-index" ) == std::string::npos;

			// RmlUi's other controls take it by themselves.
			for( const char* control : { "<button", "<select", "<textarea" } )
				only = only && text.find( control ) == std::string::npos;

			for( std::size_t at = text.find( "<input" ); at != std::string::npos; at = text.find( "<input", at + 1 ) ) {
				const std::string field  = text.substr( at, text.find( '>', at ) - at );
				const bool        typed  = field.find( "type=\"text\"" ) != std::string::npos;
				const bool        styled = field.find( "class=\"text-field" ) != std::string::npos;

				only = only && typed && styled;
			}

			if( !only )
				std::printf( "  %s: something takes the focus without showing it\n", name.c_str( ) );

			return only;
		}

		// every page, template and stylesheet of the client.
		bool test_only_fields_take_focus( ) {
			std::size_t     files{ };
			bool            only = true;
			std::error_code error;

			for( fs::recursive_directory_iterator it{ fs::u8path( fixture_path( "../src/ui" ) ), error }, end;
			     !error && it != end; it.increment( error ) ) {
				const std::string kind = it->path( ).extension( ).u8string( );
				if( kind != ".rml" && kind != ".rcss" )
					continue;

				++files;
				only = only_fields_take_focus( it->path( ).filename( ).u8string( ), read_text( it->path( ).u8string( ) ) ) &&
				       only;
			}

			return only && files > 50 && !error;
		}

		// a document with this body.
		std::string document_text( const std::string& body ) {
			return "<rml><head></head><body>" + body + "</body></rml>";
		}

		// a small page with the fields' keys as the client has them, which counts the keys its screen gets.
		class KeyPage final : public Rml::EventListener {
		public:
			KeyPage( Rml::Context& context, const std::string& body ) : m_context( context ) {
				m_document = m_context.LoadDocumentFromMemory( document_text( body ) );
				watch_commit_fields( m_document );
				watch_field_keys( m_document );
				m_document->AddEventListener( Rml::EventId::Keydown, this );
				m_document->Show( );
				m_context.Update( );
			}

			void show( ) {
				m_document->Show( );
			}

			void hide( ) {
				m_document->Hide( );
			}

			// whether its screen gets a key pressed now.
			bool takes_key( ) {
				m_keys = 0;
				m_context.ProcessKeyDown( Rml::Input::KI_B, 0 );

				return m_keys == 1;
			}

			~KeyPage( ) override {
				m_document->RemoveEventListener( Rml::EventId::Keydown, this );
				m_context.UnloadDocument( m_document );
				m_context.Update( );
			}

			void ProcessEvent( Rml::Event& ) override {
				++m_keys;
			}

			// a key with the focus on this element: the id of what has it then, and whether the screen got the key.
			std::string pressed( const char* id, Rml::Input::KeyIdentifier key, int modifiers = 0 ) {
				m_document->GetElementById( id )->Focus( );
				m_keys = 0;
				m_context.ProcessKeyDown( key, modifiers );
				m_context.Update( );

				const Rml::Element* focus = m_context.GetFocusElement( );
				return ( focus ? focus->GetId( ) : "nothing" ) + ( m_keys != 0 ? " and the screen" : "" );
			}

			std::string tab_from( const char* id, int modifiers = 0 ) {
				return pressed( id, Rml::Input::KI_TAB, modifiers );
			}

			// what a field holds once this is typed.
			std::string typed( const char* id, char character ) {
				m_context.ProcessTextInput( character );
				m_context.Update( );
				return m_document->GetElementById( id )->GetAttribute< Rml::String >( "value", "" );
			}

		private:
			Rml::Context&         m_context;
			Rml::ElementDocument* m_document{ };
			int                   m_keys{ };
		};

		bool goes_to( const char* what, const std::string& where, const char* expected ) {
			if( where == expected )
				return true;

			std::printf( "  %s: the focus is on \"%s\", not on \"%s\"\n", what, where.c_str( ), expected );
			return false;
		}

		// two fields: Tab goes from one to the other with its text selected, and anywhere else it is the screen's alone.
		bool tab_between_fields( Rml::Context& context ) {
			KeyPage page{ context, "<div id=\"list\">row</div><input id=\"first\" type=\"text\" value=\"old\"/>"
			                       "<input id=\"second\" type=\"text\" value=\"old\"/>" };

			const bool outside = goes_to( "Tab on a row", page.tab_from( "list" ), "list and the screen" ) &&
			                     goes_to( "Shift+Tab on a row", page.tab_from( "list", Rml::Input::KM_SHIFT ),
			                              "list and the screen" );
			const bool next   = goes_to( "Tab", page.tab_from( "first" ), "second" );
			const bool over   = page.typed( "second", 'x' ) == "x";
			const bool around = goes_to( "Tab on the last", page.tab_from( "second" ), "first" );
			const bool back   = goes_to( "Shift+Tab", page.tab_from( "second", Rml::Input::KM_SHIFT ), "first" );

			return outside && next && over && around && back;
		}

		// the only field of a page: Tab leaves it.
		bool tab_out_of_field( Rml::Context& context ) {
			KeyPage page{ context, "<div id=\"bar\"><input id=\"only\" type=\"text\" data-event-commit=\"set\"/></div>" };

			return goes_to( "Tab in the only field", page.tab_from( "only" ), "bar" );
		}

		// an open popover: Tab goes round its own fields, not into the page behind it.
		bool tab_in_popover( Rml::Context& context ) {
			KeyPage page{ context, "<input id=\"behind\" type=\"text\"/><div id=\"key-capture\"><input id=\"hex\" "
			                       "type=\"text\"/><input id=\"red\" type=\"text\"/></div><input id=\"after\" "
			                       "type=\"text\"/>" };

			return goes_to( "Tab in a popover", page.tab_from( "hex" ), "red" ) &&
			       goes_to( "Tab on its last", page.tab_from( "red" ), "hex" ) &&
			       goes_to( "Tab behind it", page.tab_from( "behind" ), "after" );
		}

		// a mod's page that marks its own elements keeps RmlUi's Tab, through its fields too.
		bool tab_on_marked_page( Rml::Context& context ) {
			KeyPage page{ context, "<div id=\"one\" style=\"tab-index: auto;\">1</div><input id=\"name\" type=\"text\"/>"
			                       "<div id=\"two\" style=\"tab-index: auto;\">2</div>" };

			return goes_to( "Tab on a mod's button", page.tab_from( "one" ), "name and the screen" ) &&
			       goes_to( "Tab in its field", page.tab_from( "name" ), "two" ) &&
			       goes_to( "Tab on its last", page.tab_from( "two" ), "one and the screen" );
		}

		// Enter leaves only a field that says so. RmlUi's fields keep it from the screen.
		bool enter_leaves_field( Rml::Context& context ) {
			KeyPage page{ context, "<div id=\"bar\"><input id=\"found\" type=\"text\" leave-on-enter=\"\"/>"
			                       "<input id=\"other\" type=\"text\"/></div>" };

			return goes_to( "Enter on a match", page.pressed( "found", Rml::Input::KI_RETURN ), "bar" ) &&
			       goes_to( "the number pad's", page.pressed( "found", Rml::Input::KI_NUMPADENTER ), "bar" ) &&
			       goes_to( "Enter in another field", page.pressed( "other", Rml::Input::KI_RETURN ), "other" );
		}

		bool test_field_keys( ) {
			Rml::SystemInterface system;
			list_render_t        render;
			Rml::SetSystemInterface( &system );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			bool all{ };
			if( Rml::Context* context = Rml::CreateContext( "keys", { 640, 360 } ) ) {
				const bool between = tab_between_fields( *context );
				const bool out     = tab_out_of_field( *context );
				const bool popover = tab_in_popover( *context );
				const bool marked  = tab_on_marked_page( *context );
				const bool enter   = enter_leaves_field( *context );
				all                = between && out && popover && marked && enter;
			}

			Rml::RemoveContext( "keys" );
			Rml::Shutdown( );

			return all;
		}

		// a screen that opens again gets the keys back from the one that closes over it, as it does the first time.
		bool test_focus_comes_back( ) {
			Rml::SystemInterface system;
			list_render_t        render;
			Rml::SetSystemInterface( &system );
			Rml::SetRenderInterface( &render );

			if( !Rml::Initialise( ) )
				return false;

			bool back[ 2 ]{ };
			if( Rml::Context* context = Rml::CreateContext( "focus", { 640, 360 } ) ) {
				KeyPage over{ *context, "" };
				over.hide( );
				KeyPage under{ *context, "" };

				for( bool& opening : back ) {
					under.show( );
					over.show( );
					const bool above = over.takes_key( ) && !under.takes_key( );
					over.hide( );
					opening = above && under.takes_key( );
					under.hide( );
				}
			}

			Rml::RemoveContext( "focus" );
			Rml::Shutdown( );
			std::printf( "  back the first time=%d, again=%d\n", back[ 0 ], back[ 1 ] );

			return back[ 0 ] && back[ 1 ];
		}

		constexpr test_t tests[]{
		    { "ui only text fields take the focus", test_only_fields_take_focus },
		    { "ui text fields' keys", test_field_keys },
		    { "ui focus comes back", test_focus_comes_back },
		};
	}

	test_table_t ui_focus_tests( ) noexcept {
		return make_table( tests );
	}
}
