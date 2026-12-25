#pragma once

#include "Base/Types.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace daw {
	struct EditorKey {
		// Windows virtual key code on all systems
		u32 code = 0;
		bool down = false;
		bool ctrl = false;
		bool shift = false;
		bool alt = false;

		bool operator==(const EditorKey&) const = default;
	};

	struct EditorOptions {
		std::string title;
		void* owner = nullptr;
		bool native = true;
		std::optional<std::array<i32, 2>> position;
		std::function<void(const EditorKey&)> onKey;
	};

	class EditorClient {
	public:
		virtual void OnEditorClosed() = 0;
		virtual void OnEditorResized(i32 width, i32 height) = 0;
		virtual std::array<i32, 2> FitEditorSize(i32 width, i32 height) = 0;
		virtual void OnEditorScaled(f32 scale) = 0;
	protected:
		~EditorClient() = default;
	};

	class EditorWindow {
	public:
#ifdef _WIN32
		static constexpr bool kScales = true;
#else
		static constexpr bool kScales = false;
#endif

		EditorWindow(EditorClient& client, const std::string& title, const EditorOptions& options);
		~EditorWindow();
		EditorWindow(const EditorWindow&) = delete;
		EditorWindow& operator=(const EditorWindow&) = delete;

		void* GetHandle() const;
		f32 GetScale() const;

		void Resize(i32 width, i32 height);
		std::array<i32, 2> GetSize() const;
		void SetResizable(bool resizable);
		void Show();
		void Focus();

		void FollowChild();

		class Scope {
		public:
			explicit Scope(const EditorWindow& window);
			~Scope();
			Scope(const Scope&) = delete;
			Scope& operator=(const Scope&) = delete;
		private:
			void* mBefore = nullptr;
		};
		std::array<i32, 2> GetPosition() const;

		// of any plugin, or of a window it opened
		static bool HasFocus();
		static void Pump();
		static void Update();
	private:
		struct State;
		std::unique_ptr<State> mState;
	};
}
