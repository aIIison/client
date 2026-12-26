#include "subtitle_hud.h"

#include "callback.h"
#include "text.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstring>

namespace p2sr::subtitles {
	namespace {
		constexpr setting_choice_t word_colours[]{ { "white", "White" }, { "speaker", "The speaker's" } };

		constexpr hud::option_t options[]{
		    { "word_colour", "Spoken words", hud::option_type_t::choice, 0, 0, 0, 0, word_colours,
		      std::size( word_colours ), nullptr, hud::look_group },
		};

		// a subtitle that names no colour of its own.
		constexpr const char* plain_colour{ "#C9CDD3" };

		// what the HUD editor shows while nobody speaks: a line of ours, half said.
		constexpr word_time_t sample_times[]{ { 0, 20 }, { 20, 40 }, { 40, 80 }, { 80, 120 }, { 120, 150 }, { 150, 180 } };
		constexpr const char* sample_text{ "<clr:91,157,255>Speaker: Each word fills as it's said." };
		constexpr float       sample_time{ 0.6f };
	}

	SubtitleHud::~SubtitleHud( ) {
		remove( );
	}

	bool SubtitleHud::install( Ui& ui, hud::HudRegistry& registry ) {
		remove( );
		m_ui = &ui;

		m_model = ui.create_model( element_id );
		if( m_model == invalid_model )
			return false;

		static constexpr ui_field_t line_fields[]{
		    { "speaker", ui_value_t::text, offsetof( line_row_t, m_speaker ), sizeof( line_row_t::m_speaker ) },
		    { "colour", ui_value_t::text, offsetof( line_row_t, m_colour ), sizeof( line_row_t::m_colour ) },
		    { "text", ui_value_t::text, offsetof( line_row_t, m_text ), sizeof( line_row_t::m_text ) },
		    { "timed", ui_value_t::toggle, offsetof( line_row_t, m_timed ), 0 },
		    { "word", ui_value_t::integer, offsetof( line_row_t, m_word ), 0 },
		    { "percent", ui_value_t::integer, offsetof( line_row_t, m_percent ), 0 },
		    { "turned", ui_value_t::toggle, offsetof( line_row_t, m_turned ), 0 },
		};

		static constexpr ui_field_t word_fields[]{
		    { "text", ui_value_t::text, offsetof( word_row_t, m_text ), sizeof( word_row_t::m_text ) },
		    { "line", ui_value_t::integer, offsetof( word_row_t, m_line ), 0 },
		    { "place", ui_value_t::integer, offsetof( word_row_t, m_place ), 0 },
		};

		model_binder_t bind{ ui, m_model };
		bind.list( "lines", line_fields, m_lines.data( ), m_line_count );
		bind.list( "words", word_fields, m_words.data( ), m_word_count );
		bind.value( "coloured", m_coloured );

		// low in the middle, where a film has them, clear of the elements in the corners.
		hud::hud_element_t element{ };
		element.m_id             = element_id;
		element.m_document       = document;
		element.m_label          = "Karaoke subtitles";
		element.m_y              = -0.16f;
		element.m_anchor         = hud::anchor_t::bottom;
		element.m_practice_only  = true;
		element.m_options        = options;
		element.m_option_count   = std::size( options );
		element.m_apply          = member_callback< &SubtitleHud::on_options >;
		element.m_apply_context  = this;
		element.m_show_sample    = member_callback< &SubtitleHud::show_sample >;
		element.m_sample_context = this;

		if( !bind.m_bound || !registry.add( element ) ) {
			remove( );
			return false;
		}

		m_registry = &registry;
		m_registry->hold( element_id, true );
		return true;
	}

	void SubtitleHud::remove( ) {
		if( m_registry )
			m_registry->remove_element( element_id );

		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );

		m_registry   = nullptr;
		m_model      = invalid_model;
		m_ui         = nullptr;
		m_live       = false;
		m_sample     = false;
		m_line_count = 0;
		m_word_count = 0;
	}

	void SubtitleHud::on_options( const char*, const hud::option_values_t& values ) {
		m_coloured = values[ hud::common_option_count ] != 0;
		m_ui->dirty( m_model, "coloured" );
	}

	bool SubtitleHud::wanted( ) const noexcept {
		return m_registry && m_registry->visible( element_id );
	}

	void SubtitleHud::show( const line_view_t* lines, std::size_t count ) {
		if( !m_registry || ( count == 0 && !m_live ) )
			return;

		// the last line stays as it is while the element fades out.
		if( count == 0 ) {
			m_live = false;
			m_registry->hold( element_id, !m_sample );
			return;
		}

		if( !m_live || !same_pages( lines, count ) ) {
			write_pages( lines, count );
		}
		else {
			// only the word that is being said moves.
			bool moved = false;
			for( std::size_t index = 0; index < count; ++index ) {
				line_row_t&       row = m_lines[ index ];
				const position_t& at  = lines[ index ].m_at;
				if( row.m_word == at.m_word && row.m_percent == at.m_percent )
					continue;

				row.m_word    = at.m_word;
				row.m_percent = at.m_percent;
				moved         = true;
			}

			if( moved )
				m_ui->dirty( m_model, "lines" );
		}

		if( !m_live ) {
			m_live = true;
			m_registry->hold( element_id, false );
		}
	}

	bool SubtitleHud::same_pages( const line_view_t* lines, std::size_t count ) const noexcept {
		if( count != m_line_count )
			return false;

		for( std::size_t index = 0; index < count; ++index ) {
			const shown_t& shown = m_shown[ index ];
			if( shown.m_number != lines[ index ].m_number || shown.m_page != lines[ index ].m_at.m_page )
				return false;
		}

		return true;
	}

	void SubtitleHud::write_pages( const line_view_t* lines, std::size_t count ) {
		m_line_count = count;
		m_word_count = 0;

		for( std::size_t index = 0; index < count; ++index )
			write_line( index, lines[ index ] );

		m_ui->dirty( m_model, "lines" );
		m_ui->dirty( m_model, "words" );
	}

	void SubtitleHud::write_line( std::size_t index, const line_view_t& view ) {
		const subtitle_t& subtitle = view.m_line->subtitle( );
		line_row_t&       row      = m_lines[ index ];
		shown_t&          shown    = m_shown[ index ];

		// a line that only moved to another row, as the one above it ended, doesn't fade in again.
		if( shown.m_number != view.m_number || shown.m_page != view.m_at.m_page )
			row.m_turned = !row.m_turned;

		shown = { view.m_number, view.m_at.m_page };

		copy_text( row.m_speaker, subtitle.m_speaker );
		copy_text( row.m_colour, subtitle.m_colour.empty( ) ? plain_colour : subtitle.m_colour.c_str( ) );
		row.m_timed   = view.m_line->timed( );
		row.m_word    = view.m_at.m_word;
		row.m_percent = view.m_at.m_percent;

		if( row.m_timed ) {
			for( std::size_t place = 0; place < view.m_at.m_count; ++place ) {
				word_row_t& word = m_words[ m_word_count++ ];
				copy_text( word.m_text, subtitle.m_words[ view.m_at.m_first + place ] );
				word.m_line  = static_cast< std::int32_t >( index );
				word.m_place = static_cast< std::int32_t >( place );
			}

			return;
		}

		// without times: the whole text, as much of it as fits.
		std::size_t length = 0;
		for( const std::string& word : subtitle.m_words ) {
			if( length + word.size( ) + 2 > sizeof( row.m_text ) )
				break;

			if( length > 0 )
				row.m_text[ length++ ] = ' ';

			std::memcpy( row.m_text + length, word.data( ), word.size( ) );
			length += word.size( );
		}
		row.m_text[ length ] = '\0';
	}

	void SubtitleHud::show_sample( bool on ) {
		m_sample = on;
		if( m_live )
			return;

		if( m_sample ) {
			const SpokenLine line{ parse_subtitle( sample_text ), { sample_times, std::size( sample_times ) } };
			line_view_t      view{ };
			view.m_line = &line;
			view.m_at   = line.at( sample_time );
			write_pages( &view, 1 );
		}

		m_registry->hold( element_id, !m_sample );
	}
}
