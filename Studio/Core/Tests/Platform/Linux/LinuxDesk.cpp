#include "Desk.h"

#include "Host/EditorWindow.h"
#include "Host/Platform/Linux/X11.h"

#include <gtest/gtest.h>

#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>

extern char** environ;

namespace daw::test {
	namespace {
		class HiddenServer {
		public:
			HiddenServer() {
				int number[2] = {};
				if (pipe2(number, O_CLOEXEC) != 0)
					return;
				posix_spawn_file_actions_t files;
				posix_spawn_file_actions_init(&files);
				posix_spawn_file_actions_adddup2(&files, number[1], 3);
				posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
				const char* words[] = {"Xvfb", "-displayfd", "3", "-screen", "0", "1280x800x24", "-nolisten", "tcp", nullptr};
				if (posix_spawnp(&mProcess, words[0], &files, nullptr, (char**)words, environ) != 0)
					mProcess = 0;
				posix_spawn_file_actions_destroy(&files);
				close(number[1]);
				// up to the newline (server exits if the pipe closes earlier)
				for (char letter = 0; read(number[0], &letter, 1) == 1 && letter != '\n';)
					mNumber += letter;
				close(number[0]);
			}
			~HiddenServer() {
				if (mProcess > 0)
					kill(mProcess, SIGTERM);
			}
			const std::string& GetNumber() const { return mNumber; }
		private:
			pid_t mProcess = 0;
			std::string mNumber;
		};

		const X11& GetX() { return *X11::Get(); }
	}

	void RunHidden(const std::function<void()>& body) {
		static const HiddenServer sServer;
		if (sServer.GetNumber().empty())
			GTEST_SKIP();
		setenv("DISPLAY", (":" + sServer.GetNumber()).c_str(), 1);
		ASSERT_NE(X11::Get(), nullptr);
		body();
	}

	void PumpMessages() {
		for (u32 i = 0; i < 4; ++i) {
			GetX().XSync(GetX().display, False);
			EditorWindow::Pump();
		}
	}

	void* OpenAppWindow() {
		const X11& x = GetX();
		const ::Window window = x.XCreateWindow(x.display, x.XDefaultRootWindow(x.display), 0, 0, 800, 600, 0, CopyFromParent, InputOutput, nullptr, 0, nullptr);
		x.XMapWindow(x.display, window);
		x.XSync(x.display, False);
		return (void*)window;
	}

	void* GetDisplay() {
		return GetX().display;
	}

	void CloseAppWindow(void* window) {
		GetX().XDestroyWindow(GetX().display, (::Window)window);
		PumpMessages();
	}

	void AskToClose(void* window) {
		const X11& x = GetX();
		XEvent event = {};
		event.xclient.type = ClientMessage;
		event.xclient.window = (::Window)window;
		event.xclient.message_type = x.XInternAtom(x.display, "WM_PROTOCOLS", False);
		event.xclient.format = 32;
		event.xclient.data.l[0] = (long)x.XInternAtom(x.display, "WM_DELETE_WINDOW", False);
		x.XSendEvent(x.display, (::Window)window, False, NoEventMask, &event);
	}

	void FocusWindow(void* window) {
		const X11& x = GetX();
		const auto focus = (int (*)(::Display*, ::Window, int, Time))dlsym(dlopen("libX11.so.6", RTLD_LAZY), "XSetInputFocus");
		focus(x.display, (::Window)window, RevertToParent, CurrentTime);
		PumpMessages();
	}

	static void SendSpace(void* window, std::initializer_list<int> types) {
		const X11& x = GetX();
		KeyCode space = 0;
		for (u32 code = 8; code < 256 && space == 0; ++code) {
			if (x.XkbKeycodeToKeysym(x.display, (KeyCode)code, 0, 0) == XK_space)
				space = (KeyCode)code;
		}
		for (const int type : types) {
			XEvent event = {};
			event.xkey.type = type;
			event.xkey.window = (::Window)window;
			event.xkey.keycode = space;
			x.XSendEvent(x.display, (::Window)window, False, type == KeyPress ? KeyPressMask : KeyReleaseMask, &event);
		}
		PumpMessages();
	}

	void HoldSpace(void* window) {
		SendSpace(window, {KeyPress});
	}

	void PressSpace(void* window) {
		SendSpace(window, {KeyPress, KeyPress, KeyRelease});
	}

	void DragBottom(void* window, i32 pixels) {
		const X11& x = GetX();
		::Window root = 0;
		int left = 0;
		int top = 0;
		unsigned width = 0;
		unsigned height = 0;
		unsigned border = 0;
		unsigned depth = 0;
		x.XGetGeometry(x.display, (::Window)window, &root, &left, &top, &width, &height, &border, &depth);
		x.XResizeWindow(x.display, (::Window)window, width, height + (unsigned)pixels);
		PumpMessages();
	}

	template <typename T>
	static std::vector<T> ReadProperty(void* window, const char* name) {
		const X11& x = GetX();
		Atom type = 0;
		int format = 0;
		unsigned long count = 0;
		unsigned long left = 0;
		unsigned char* data = nullptr;
		x.XGetWindowProperty(x.display, (::Window)window, x.XInternAtom(x.display, name, False), 0, 256, False, AnyPropertyType, &type, &format, &count, &left, &data);
		std::vector<T> values((const T*)data, (const T*)data + count);
		x.XFree(data);
		return values;
	}

	bool IsResizable(void* window) {
		return (ReadProperty<long>(window, "WM_NORMAL_HINTS").at(0) & PMaxSize) == 0;
	}

	bool TakesFiles(void* window) {
		return ReadProperty<long>(window, "XdndAware") == std::vector<long>{5};
	}

	std::string GetWindowTitle(void* window) {
		const std::vector<char> title = ReadProperty<char>(window, "_NET_WM_NAME");
		return {title.begin(), title.end()};
	}

	std::string RunProgram(const std::string& program, const std::vector<std::string>& arguments, const std::string& input, u32& code) {
		std::vector<char*> words = {(char*)program.c_str()};
		for (const std::string& argument : arguments)
			words.push_back((char*)argument.c_str());
		words.push_back(nullptr);
		int in[2] = {};
		int out[2] = {};
		EXPECT_EQ(pipe2(in, O_CLOEXEC) + pipe2(out, O_CLOEXEC), 0);
		posix_spawn_file_actions_t files;
		posix_spawn_file_actions_init(&files);
		posix_spawn_file_actions_adddup2(&files, in[0], STDIN_FILENO);
		posix_spawn_file_actions_adddup2(&files, out[1], STDOUT_FILENO);
		posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
		pid_t process = 0;
		EXPECT_EQ(posix_spawn(&process, program.c_str(), &files, nullptr, words.data(), environ), 0);
		posix_spawn_file_actions_destroy(&files);
		close(in[0]);
		close(out[1]);
		EXPECT_EQ(write(in[1], input.data(), input.size()), (ssize_t)input.size());
		close(in[1]);
		std::string output;
		char buffer[4096];
		for (ssize_t count = 0; (count = read(out[0], buffer, sizeof(buffer))) > 0;)
			output.append(buffer, (usize)count);
		close(out[0]);
		int status = 0;
		waitpid(process, &status, 0);
		code = WIFSIGNALED(status) ? 128u + (u32)WTERMSIG(status) : (u32)WEXITSTATUS(status);
		return output;
	}

	void LinkFolder(const std::filesystem::path& link, const std::filesystem::path& target) {
		std::filesystem::create_directory_symlink(target, link);
	}

	void SetReadable(const std::filesystem::path& folder, bool readable) {
		std::filesystem::permissions(folder, readable ? std::filesystem::perms::owner_all : std::filesystem::perms::none);
	}

	std::filesystem::path GetSystemLibrary() {
		Dl_info info = {};
		dladdr((void*)&std::malloc, &info);
		return std::filesystem::canonical(info.dli_fname);
	}

	bool IsLibraryLoaded(const std::filesystem::path& path) {
		return dlopen(path.c_str(), RTLD_LAZY | RTLD_NOLOAD) != nullptr;
	}

	usize MakeForeign(std::string& library) {
		const u16 machine = EM_AARCH64;
		std::memcpy(library.data() + offsetof(Elf64_Ehdr, e_machine), &machine, sizeof(machine));
		return sizeof(Elf64_Ehdr) / 2;
	}
}
