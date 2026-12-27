#include "unsaved_marks.h"

#include "console.h"
#include "engine/engine_server.h"
#include "vstdlib/key_values_system.h"

#include <cstring>

namespace p2sr {
	namespace {
		constexpr const char* save_command{ "write_stats" };
		constexpr const char* finished_map{ "MP.complete." };

		const char* symbol_name( void* context, std::int32_t case_sensitive ) {
			return static_cast< sdk::IKeyValuesSystem* >( context )->GetStringForSymbol( case_sensitive );
		}
	}

	saves_t what_saves( const sdk::key_symbols_t& symbols, const sdk::KeyValues* command ) noexcept {
		if( std::strcmp( sdk::key_name( symbols, command ), save_command ) != 0 )
			return saves_t::other;

		bool finished{ };
		bool others{ };

		for( const sdk::KeyValues* value = command->m_pSub; value; value = value->m_pPeer ) {
			const char* const name = sdk::key_name( symbols, value );
			const bool        map  = std::strncmp( name, finished_map, std::strlen( finished_map ) ) == 0;
			finished               = finished || map;
			others                 = others || !map;
		}

		if( !finished )
			return saves_t::other;

		return others ? saves_t::both : saves_t::finished_maps;
	}

	bool UnsavedMarks::install( sdk::IVEngineServer* server, const Module& engine, sdk::IKeyValuesSystem* keys ) {
		if( !server || !keys )
			return false;

		m_keys       = keys;
		m_keeps_back = false;

		return m_ClientCommandKeyValues.install< &ClientCommandKeyValues >( &server->ClientCommandKeyValues, engine );
	}

	void UnsavedMarks::remove( ) {
		m_keeps_back = false;
		m_ClientCommandKeyValues.remove( );
	}

	void UnsavedMarks::begin( ) noexcept {
		m_kept_back  = 0;
		m_keeps_back = installed( );
	}

	std::int32_t UnsavedMarks::end( ) noexcept {
		m_keeps_back = false;
		return m_kept_back;
	}

	void UnsavedMarks::ClientCommandKeyValues( sdk::IVEngineServer* server, void* client, sdk::KeyValues* command ) {
		const saves_t saves = m_keeps_back ? what_saves( { nullptr, &symbol_name, m_keys }, command ) : saves_t::other;

		if( saves == saves_t::finished_maps ) {
			++m_kept_back;
			free_command( command );
			return;
		}

		// not seen in the game: its other values would be lost.
		if( saves == saves_t::both )
			console_print( "[p2sr] a level's start saves finished coop maps together with other values\n" );

		m_ClientCommandKeyValues.original( server, client, command );
	}

	// the engine owns the command and frees it once it is sent. its values are numbers, so there is no text to free.
	void UnsavedMarks::free_command( sdk::KeyValues* command ) {
		sdk::KeyValues* value = command->m_pSub;

		while( value ) {
			sdk::KeyValues* const next = value->m_pPeer;
			m_keys->FreeKeyValuesMemory( value );
			value = next;
		}

		m_keys->FreeKeyValuesMemory( command );
	}

}
