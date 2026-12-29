#include "leaderboard.h"

#include "client.h"

namespace p2sr {
	void Leaderboard::install( ) {
		if( !install( config( ), store( ), client( ).user_data( ).c_str( ) ) )
			fail( "the thread that asks the boards couldn't start" );
	}
}
