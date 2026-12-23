#include "sample_chat.h"

#include "recorded_partner/partner_sync.h"
#include "screen_input.h"

#include <cstdio>
#include <cstring>

namespace p2sr::sandbox {
	namespace {
		struct sample_line_t {
			std::int32_t m_player;
			const char*  m_text;
		};

		// made-up players: Nova plays blue, Ridley orange.
		constexpr sample_line_t lines[]{
		    { 1, "Nova: ready when you are" },
		    { 2, "Ridley: go on 3, I'll take the blue portal" },
		    { 1, "Nova: that was a clean 4.81 on Doors, our best yet" },
		    { 2, "Ridley: gg, one more and we go for the next chamber" },
		};

		// what comes in while the sample runs.
		constexpr sample_line_t later{ 2, "Ridley: nice" };

		// the line the sandbox "sends" comes back from blue, as the game echoes it.
		int sent_marker{ };
	}

	SampleChat::SampleChat( Ui& ui ) : m_ui( ui ) {
	}

	SampleChat::~SampleChat( ) {
		m_chat.remove( );
	}

	void SampleChat::run( void* context, const char* line ) {
		auto& sample = *static_cast< SampleChat* >( context );
		std::printf( "chat sent: %s\n", line );

		// say "text": the quoted text back as Nova's line.
		const char* quote = std::strchr( line, '"' );
		if( !quote )
			return;

		std::string text{ "Nova: " };
		text += quote + 1;

		if( !text.empty( ) && text.back( ) == '"' )
			text.pop_back( );

		sample.m_chat.receive( 1, 0, text.c_str( ), &sent_marker );
	}

	bool SampleChat::start( const std::string& state ) {
		m_state = state;
		chat::chat_sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_events  = &m_events;
		sources.m_config  = &m_config;
		sources.m_context = this;
		sources.m_run     = &run;

		if( !m_chat.install( sources ) )
			return false;

		if( state == "fade" )
			m_config.set_integer( m_config.find( chat::Chat::line_seconds_setting ), 2 );

		m_ui.set_hud_visible( true );

		if( state == "partner" ) {
			using partner_sync::wait_t;
			m_chat.receive( 2, 0, ( std::string{ "Ridley: " } + partner_sync::waits_line( wait_t::contact ) ).c_str( ),
			                this );
			m_chat.receive( 2, 0, ( std::string{ "Ridley: " } + partner_sync::fell_line( wait_t::blocked ) ).c_str( ),
			                this );

			return true;
		}

		for( const sample_line_t& line : lines )
			m_chat.receive( line.m_player, 0, line.m_text, this );

		// box and select: the UI attaches after start, so the box opens at
		// the second frame.
		return true;
	}

	void SampleChat::frame( ) {
		++m_frames;

		if( m_frames == 2 && ( m_state == "box" || m_state == "select" ) ) {
			if( !m_chat.open( false ) )
				std::printf( "the chat box couldn't open\n" );

			m_chat.set_input( "see you at the exit door" );

			if( m_state == "select" ) {
				m_chat.select_history( 1, 8, 2, 11 );
				m_chat.key( ui_key::left, true, true );
				m_chat.key( ui_key::left, true, true );
			}
		}

		if( m_frames == 90 && m_state == "feed" )
			m_chat.receive( later.m_player, 0, later.m_text, this );

		m_chat.frame( );
	}
}
