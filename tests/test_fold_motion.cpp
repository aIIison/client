#include "fold_motion.h"
#include "size_motion.h"

#include "test_support.h"
#include "tests.h"
#include "ui_test_support.h"

#include <cmath>
#include <cstdio>

// what comes and goes on a screen opens and closes its space (src/ui/fold_motion.h), and a box whose content changes
// glides to its new size (src/ui/size_motion.h).
namespace p2sr::tests {
	namespace {
		constexpr const char* page_rml{
		    "<rml><head><style>"
		    "body { width: 600px; height: 400px; }"
		    "div, p { display: block; }"
		    ".swap.hidden { display: none; }"
		    ".column { display: flex; flex-direction: column; gap: 10px; width: 200px; }"
		    ".row { display: flex; gap: 10px; position: absolute; top: 200px; }"
		    ".part { width: 40px; height: 30px; }"
		    ".pad { padding: 5px; margin-bottom: 4px; }"
		    ".alone { width: 200px; height: 90px; }"
		    ".entry { position: absolute; top: 300px; }"
		    "</style></head><body>"
		    "<div id=\"column\" class=\"column\"><div class=\"part\"/>"
		    "<div id=\"in_column\" class=\"part swap hidden\"/><div class=\"part\"/></div>"
		    "<div id=\"block\"><div class=\"part\"/>"
		    "<div id=\"in_block\" class=\"part pad swap hidden\"/><div class=\"part\"/></div>"
		    "<div id=\"row\" class=\"row\"><div class=\"part\"/>"
		    "<div id=\"in_row\" class=\"part swap hidden\"/></div>"
		    "<div class=\"alone\" p2sr-layout-boundary=\"1\"><div id=\"page\"><div class=\"part\"/>"
		    "<div id=\"in_page\" class=\"part swap hidden\"/></div></div>"
		    "<div class=\"alone entry\" p2sr-layout-boundary=\"1\"><div id=\"entry\"><div class=\"part\"/>"
		    "<div id=\"in_entry\" class=\"part swap hidden\"/></div></div>"
		    "<div id=\"glide\" class=\"glide pad\"><div id=\"content\" class=\"part\"/>"
		    "<div id=\"outer\" class=\"swap hidden\"><div id=\"inner\" class=\"part swap hidden\"/></div></div>"
		    "<div id=\"list\"/>"
		    "<div id=\"chip\" class=\"glide swap\"><div id=\"chip_text\" class=\"part\"/></div>"
		    "</body></rml>" };

		// the page above with a clock the test moves. a document counts as steady once m_steady says so.
		class FoldPage {
		public:
			FoldPage( ) {
				Rml::SetSystemInterface( &m_clock );
				Rml::SetRenderInterface( &m_render );
				Rml::Initialise( );
				m_folds.start( &FoldPage::steady, this );
				m_glides.start( &FoldPage::steady, this );

				m_context  = Rml::CreateContext( "folds", { 600, 400 } );
				m_document = m_context->LoadDocumentFromMemory( page_rml );
				m_document->Show( );
				frame( 0.0 );
			}

			~FoldPage( ) {
				Rml::Shutdown( );
			}

			void frame( double seconds ) {
				m_clock.m_time += seconds;
				m_folds.advance( );
				m_glides.release( );
				m_context->Update( );

				if( m_glides.content_changed( ) )
					m_context->Update( );

				if( m_folds.update( ) )
					m_context->Update( );

				if( m_glides.update( ) )
					m_context->Update( );
			}

			void show( const char* id, bool shown ) {
				m_document->GetElementById( id )->SetClass( "hidden", !shown );
			}

			void resize( const char* id, float height ) {
				m_document->GetElementById( id )->SetProperty( Rml::PropertyId::Height,
				                                               Rml::Property( height, Rml::Unit::PX ) );
			}

			// how long the box around the part is, the way it opens.
			float length( const char* id ) {
				const Rml::Vector2f size = m_document->GetElementById( id )->GetBox( ).GetSize( );
				return std::string{ id } == "row" ? size.x : size.y;
			}

			Rml::ElementDocument* document( ) const noexcept {
				return m_document;
			}

			bool m_steady{ true };

			const FoldMotion& folds( ) const noexcept {
				return m_folds;
			}

		private:
			static bool steady( void* context, const Rml::ElementDocument* ) {
				return static_cast< FoldPage* >( context )->m_steady;
			}

			moving_clock_t        m_clock;
			list_render_t         m_render;
			FoldMotion            m_folds;
			SizeMotion            m_glides{ m_folds };
			Rml::Context*         m_context{ };
			Rml::ElementDocument* m_document{ };
		};

		bool near( float a, float b ) {
			return std::fabs( a - b ) < 0.6f;
		}

		// opens and closes one part, and says whether the box around it went between the two lengths step by step.
		bool folds_smoothly( FoldPage& page, const char* box, const char* part, float closed, float open ) {
			bool smooth = near( page.length( box ), closed );

			for( const bool shown : { true, false } ) {
				const float from = shown ? closed : open;
				const float to   = shown ? open : closed;

				page.show( part, shown );
				page.frame( 0.0 );
				smooth = smooth && near( page.length( box ), from );

				// ten steps of 0.02 s and one to end on, always further and never by a jump.
				float last = page.length( box );

				for( int step = 0; step < 11; ++step ) {
					page.frame( 0.02 );
					const float now   = page.length( box );
					const float moved = shown ? now - last : last - now;

					smooth = smooth && moved > -0.6f && moved < ( open - closed ) * 0.25f;
					last   = now;
				}

				smooth = smooth && near( last, to ) && !page.folds( ).moving( );

				if( !smooth )
					std::printf( "\n  %s %s: from %.1f to %.1f, ends at %.1f", box, shown ? "opens" : "closes",
					             static_cast< double >( from ), static_cast< double >( to ),
					             static_cast< double >( last ) );
			}

			return smooth;
		}

		bool test_folds_open_and_close( ) {
			FoldPage page;

			const bool column = folds_smoothly( page, "column", "in_column", 70.0f, 110.0f );
			const bool block  = folds_smoothly( page, "block", "in_block", 60.0f, 104.0f );
			const bool row    = folds_smoothly( page, "row", "in_row", 40.0f, 90.0f );

			return column && block && row;
		}

		// a page that is laid out alone moves like any other. a row that scrolls shows another entry at once.
		bool test_folds_laid_out_alone( ) {
			FoldPage page;
			page.show( "in_entry", true );
			page.frame( 0.0 );

			const bool entry = near( page.length( "entry" ), 60.0f ) && !page.folds( ).moving( );
			return folds_smoothly( page, "page", "in_page", 30.0f, 60.0f ) && entry;
		}

		bool test_fold_turns_around( ) {
			FoldPage page;
			page.show( "in_column", true );
			page.frame( 0.0 );
			page.frame( 0.06 );
			const float halfway = page.length( "column" );

			page.show( "in_column", false );
			page.frame( 0.0 );
			const float turned = page.length( "column" );

			for( int step = 0; step < 11; ++step )
				page.frame( 0.02 );

			const float closed = page.length( "column" );

			const bool turns = halfway > 75.0f && halfway < 109.0f && near( halfway, turned ) && near( closed, 70.0f );
			if( !turns )
				std::printf( "\n  halfway %.1f, turned %.1f, closed %.1f", static_cast< double >( halfway ),
				             static_cast< double >( turned ), static_cast< double >( closed ) );

			return turns;
		}

		// from one height to the other in 0.2 s, step by step.
		bool grows_smoothly( FoldPage& page, float from, float to ) {
			float last   = page.length( "glide" );
			bool  smooth = near( last, from );

			for( int step = 0; step < 11; ++step ) {
				page.frame( 0.02 );
				const float now   = page.length( "glide" );
				const float moved = to > from ? now - last : last - now;

				smooth = smooth && moved > -0.6f && moved < std::fabs( to - from ) * 0.25f;
				last   = now;
			}

			return smooth && near( last, to );
		}

		// its content gets taller, and shorter again.
		bool test_box_glides( ) {
			FoldPage page;
			page.resize( "content", 90.0f );
			page.frame( 0.0 );
			const bool grows = grows_smoothly( page, 30.0f, 90.0f );

			page.resize( "content", 30.0f );
			page.frame( 0.0 );
			return grows && grows_smoothly( page, 90.0f, 30.0f );
		}

		// at a high frame rate the page is laid out once for each pixel a box or a space moves, not in every frame.
		bool test_layouts_by_pixels( ) {
			FoldPage page;
			page.resize( "content", 50.0f );
			page.frame( 0.0 );

			const unsigned before = page.document( )->P2srLayouts( );
			for( int step = 0; step < 100; ++step )
				page.frame( 0.001 );

			// it gets another height on the way, and goes there.
			page.resize( "content", 60.0f );
			for( int step = 0; step < 300; ++step )
				page.frame( 0.001 );

			const unsigned glides = page.document( )->P2srLayouts( ) - before;
			const bool     there  = near( page.length( "glide" ), 60.0f );

			page.show( "in_column", true );
			for( int step = 0; step < 300; ++step )
				page.frame( 0.001 );

			const unsigned folds = page.document( )->P2srLayouts( ) - before - glides;
			const bool     open  = near( page.length( "column" ), 110.0f );

			if( glides > 40 || folds > 50 )
				std::printf( "\n  %u layouts for 30 px, %u for a space of 40", glides, folds );

			return there && open && glides <= 40 && folds <= 50;
		}

		// a new row whose hidden parts were never on the screen is laid out once: nothing in it closes.
		bool test_new_row( ) {
			FoldPage            page;
			Rml::Element* const list = page.document( )->GetElementById( "list" );
			list->SetInnerRML( "<div class=\"part\"/><div id=\"never_shown\" class=\"part swap\"/>" );
			page.show( "never_shown", false );

			const unsigned before = page.document( )->P2srLayouts( );
			page.frame( 0.0 );
			const unsigned layouts = page.document( )->P2srLayouts( ) - before;

			if( layouts != 1 )
				std::printf( "\n  %u layouts for a new row", layouts );

			return layouts == 1 && !page.folds( ).moving( ) && near( page.length( "list" ), 30.0f );
		}

		// a box that closes while it glides to another size, and opens again, has its own size in the end. the other way
		// around too: its content changes while it closes.
		bool test_glide_closes( ) {
			bool own = true;

			for( const bool closes_first : { false, true } ) {
				FoldPage page;
				page.resize( "chip_text", closes_first ? 30.0f : 90.0f );
				page.frame( 0.0 );
				page.frame( 0.06 );

				page.show( "chip", false );
				page.frame( 0.0 );
				page.frame( 0.06 );
				page.resize( "chip_text", 50.0f );

				for( int step = 0; step < 11; ++step )
					page.frame( 0.02 );

				page.show( "chip", true );
				for( int step = 0; step < 12; ++step )
					page.frame( 0.02 );

				const float opened = page.length( "chip" );
				page.resize( "chip_text", 70.0f );
				for( int step = 0; step < 12; ++step )
					page.frame( 0.02 );

				const float resized = page.length( "chip" );
				own                 = own && near( opened, 50.0f ) && near( resized, 70.0f );
				if( !own )
					std::printf( "\n  opens with %.1f of 50, then %.1f of 70", static_cast< double >( opened ),
					             static_cast< double >( resized ) );
			}

			return own;
		}

		// a part opens or closes in one that does too: the space of the outer one is all that moves.
		bool test_nested_folds( ) {
			FoldPage page;
			bool     smooth = true;

			for( const bool shown : { true, false } ) {
				page.show( "outer", shown );
				page.show( "inner", shown );
				page.frame( 0.0 );
				smooth = grows_smoothly( page, shown ? 30.0f : 60.0f, shown ? 60.0f : 30.0f ) && smooth;
			}

			return smooth && !page.folds( ).moving( );
		}

		// at a high frame rate too, a part that has come and gone leaves nothing of its motion behind.
		bool test_fold_leaves_nothing( ) {
			FoldPage page;
			page.show( "outer", true );
			page.show( "inner", true );
			page.show( "in_column", true );

			for( const bool shown : { false, true, false, true } ) {
				for( int step = 0; step < 300; ++step )
					page.frame( 0.001 );

				page.show( "outer", shown );
				page.show( "inner", shown );
				page.show( "in_column", shown );
			}

			for( int step = 0; step < 300; ++step )
				page.frame( 0.001 );

			return near( page.length( "column" ), 110.0f ) && near( page.length( "glide" ), 60.0f );
		}

		// in a document that fades in or is hidden nothing is seen to move, so nothing does.
		bool test_folds_at_once_unseen( ) {
			FoldPage page;
			page.m_steady = false;
			page.show( "in_column", true );
			page.frame( 0.0 );
			const bool fading = near( page.length( "column" ), 110.0f ) && !page.folds( ).moving( );

			// hidden halfway through closing, and shown again.
			page.m_steady = true;
			page.show( "in_column", false );
			page.frame( 0.05 );
			page.document( )->Hide( );
			page.frame( 0.01 );
			page.document( )->Show( );
			page.frame( 0.01 );

			return fading && near( page.length( "column" ), 70.0f ) && !page.folds( ).moving( );
		}

		constexpr test_t tests[]{
		    { "folds open and close", test_folds_open_and_close },
		    { "folds laid out alone", test_folds_laid_out_alone },
		    { "fold turns around", test_fold_turns_around },
		    { "box glides", test_box_glides },
		    { "layouts by pixels", test_layouts_by_pixels },
		    { "new row", test_new_row },
		    { "glide closes", test_glide_closes },
		    { "nested folds", test_nested_folds },
		    { "fold leaves nothing", test_fold_leaves_nothing },
		    { "folds at once unseen", test_folds_at_once_unseen },
		};
	}

	const add_tests_t add{ tests };
}
