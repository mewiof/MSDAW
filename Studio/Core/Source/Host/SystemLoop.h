#pragma once

namespace daw {
	// Windows runs message loops of its own for dragged windows + open menus. The engine runs frames there only for the app's window, this tells it about the others (plugins)
	class SystemLoop {
	public:
		~SystemLoop() { Release(); }

		void Hold(void* window);
		void Release();
		// for frames outside of a loop
		void Leave();
	};
}
