#include "game_options_model.h"

#include "option_table.h"

#include <algorithm>
#include <cstring>
#include <utility>

// taking back an edit of the keys and the custom actions: what it changed, and putting that back.
namespace p2sr::game_options {
	namespace {
		const custom_actions::action_t* find_action( const std::vector< custom_actions::action_t >& actions,
		                                             std::uint32_t                                  id ) noexcept {
			for( const custom_actions::action_t& action : actions ) {
				if( action.m_id == id )
					return &action;
			}

			return nullptr;
		}
	}

	// -- keeping an edit --

	GameOptionsModel::before_t GameOptionsModel::before_edit( ) const {
		before_t before;
		before.m_binds = std::make_unique< bind_table_t >( m_binds );

		if( m_sources.m_actions )
			before.m_actions = m_sources.m_actions->actions( );

		return before;
	}

	void GameOptionsModel::keep_undo( const before_t& before, const char* text ) {
		edit_t edit;
		edit.m_text    = text;
		edit.m_binds   = changed_binds( before );
		edit.m_actions = changed_actions( before );

		if( edit.m_binds.empty( ) && edit.m_actions.empty( ) )
			return;

		// the oldest goes when there are too many.
		if( m_edits.size( ) >= max_undo )
			m_edits.erase( m_edits.begin( ) );

		m_edits.push_back( std::move( edit ) );
		++m_undo_serial;
	}

	std::vector< GameOptionsModel::bind_change_t > GameOptionsModel::changed_binds( const before_t& before ) const {
		std::vector< bind_change_t > changes;

		for( std::int32_t code = 1; code < bind_code_end; ++code ) {
			const char* const old = before.m_binds->m_commands[ static_cast< std::size_t >( code ) ].data( );
			const char* const now = command_on( code );

			if( std::strcmp( old, now ) != 0 )
				changes.push_back( { code, old, now } );
		}

		return changes;
	}

	std::vector< GameOptionsModel::action_change_t > GameOptionsModel::changed_actions( const before_t& before ) const {
		std::vector< action_change_t > changes;
		if( !m_sources.m_actions )
			return changes;

		const std::vector< custom_actions::action_t >& now = m_sources.m_actions->actions( );

		// the new ones come first: undo takes them away before one that went comes back, as a full list has no room.
		for( const custom_actions::action_t& action : now ) {
			if( !find_action( before.m_actions, action.m_id ) )
				changes.push_back( { 0, { }, action } );
		}

		// the ones that changed or went.
		for( std::size_t index = 0; index < before.m_actions.size( ); ++index ) {
			const custom_actions::action_t&       old   = before.m_actions[ index ];
			const custom_actions::action_t* const after = find_action( now, old.m_id );

			if( !after )
				changes.push_back( { index, old, {} } );
			else if( !( *after == old ) )
				changes.push_back( { index, old, *after } );
		}

		return changes;
	}

	// -- taking it back --

	bool GameOptionsModel::undo( ) {
		if( !can_undo( ) )
			return false;

		const edit_t edit = m_edits.back( );

		// each key back, unless something else changed it since.
		bool done = true;

		for( const bind_change_t& change : edit.m_binds ) {
			if( change.m_after == command_on( change.m_code ) )
				done = bind( change.m_code, change.m_before.c_str( ) ) && done;
		}

		for( const action_change_t& change : edit.m_actions )
			done = undo_action( change ) && done;

		// one that couldn't be taken back stays for another try, which leaves what is back already.
		if( done )
			m_edits.pop_back( );

		relist( );

		return done;
	}

	bool GameOptionsModel::undo_action( const action_change_t& change ) {
		custom_actions::CustomActions& actions = *m_sources.m_actions;

		// one the edit made goes.
		const bool          made = change.m_before.m_id == 0;
		const std::uint32_t id   = made ? change.m_after.m_id : change.m_before.m_id;

		// something else changed it since.
		const custom_actions::action_t* const now  = actions.find( id );
		const custom_actions::action_t        none = { };

		if( !( ( now ? *now : none ) == change.m_after ) )
			return true;

		return made ? actions.erase( id ) : actions.put( change.m_index, change.m_before );
	}

	void GameOptionsModel::forget_undo( ) noexcept {
		m_edits.clear( );
	}
}
