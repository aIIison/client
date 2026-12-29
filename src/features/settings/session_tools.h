#pragma once

namespace p2sr {
	class Client;
}

namespace p2sr::settings {
	// the Session settings rows of the tools that act when used: noclip, slow motion, the recorded partner, the
	// savestate and bookmark slots, and the editors. false when the screen or the config refused one.
	bool add_tool_rows( Client& client );
}
