#pragma once

#include "Cards/CardBody.h"
#include "Cards/SourceBox.h"
#include "Devices/AutoSidechain.h"

#include <optional>

namespace daw {
	class SidechainBody final : public CardBody {
	public:
		SidechainBody(Studio& studio, ElementHandle parent, DeviceID device);
		~SidechainBody() override;

		f32 GetWidth() const override { return 420.0f; }
		void Update(const Device& device) override;
	private:
		class Graph final : public Canvas {
		public:
			Graph(SidechainBody& body, ElementHandle parent) : Canvas(body.mKit, parent, "graph"), mBody(body) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override;
			void OnRelease() override;
			void OnDoubleClick(Vec2 at) override;
		private:
			struct Handle {
				ParamKey key = 0;
				bool vertical = false;
				Vec2 at;
			};
			std::vector<Handle> GetHandles() const;
			std::optional<Handle> FindHandle(Vec2 at) const;
			f64 GetSpan() const;
			f64 GetDbSpan() const { return mBody.mValues[autosidechain::Depth] > -24.0 ? 24.0 : 48.0; }
			f32 ToX(f64 seconds) const { return (f32)(seconds / GetSpan()) * GetWidth(); }
			f32 ToY(f64 db) const { return (f32)std::clamp(-db / GetDbSpan(), 0.0, 1.0) * (GetHeight() - 2.0f) + 1.0f; }
			void DrawScope(Painter& painter);
			void DrawShape(Painter& painter);

			SidechainBody& mBody;
			std::optional<Handle> mHeld;
			Vec2 mLast;
			f64 mValue = 0.0;
			f64 mHeldSpan = 0.0;
		};
		bool ShowsScope() const { return GetMode() == autosidechain::Follow || GetSetting("scope", 0.0) > 0.5; }
		u32 GetMode() const { return (u32)std::lround(mValues[autosidechain::Mode]); }
		void ShowKnobs();

		std::vector<f64> mValues;
		std::shared_ptr<SidechainMonitor> mMonitor;
		bool mListening = false;
		bool mMore = false;
		std::optional<std::pair<u32, bool>> mShown;

		std::unique_ptr<SourceBox> mSource;
		IconButton mListen;
		std::unique_ptr<Graph> mGraph;
		ElementHandle mView;
		ElementHandle mKnobRow;
		std::vector<std::unique_ptr<ValueControl>> mKnobs;
		IconButton mPage;
	};
}
