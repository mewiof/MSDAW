#pragma once

#include "Cards/CardBody.h"
#include "Devices/EQEight.h"
#include "Screen/LogAxis.h"

#include <array>
#include <optional>

namespace daw {
	class EQBody final : public CardBody {
	public:
		EQBody(Studio& studio, ElementHandle parent, DeviceID device);
		~EQBody() override;

		f32 GetWidth() const override { return 620.0f; }
		void Update(const Device& device) override;
	private:
		class Graph final : public Canvas {
		public:
			Graph(EQBody& body, ElementHandle parent) : Canvas(body.mKit, parent, "graph"), mBody(body) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override;
			void OnRelease() override;
			void OnDoubleClick(Vec2 at) override;
			void OnRightClick(Vec2 at) override;
			bool OnWheel(Vec2 notches, Vec2 at) override;
		private:
			LogAxis GetAxis() const { return {eqeight::kMinFrequency, eqeight::kMaxFrequency, 0.0, std::max(GetWidth(), 1.0f)}; }
			f32 ToY(f64 db) const;
			Vec2 GetHandle(u32 band) const;
			std::optional<u32> FindHandle(Vec2 at) const;
			void DrawSpectrum(Painter& painter);
			void DrawCurve(Painter& painter, u32 set, u32 band, Paint paint, f32 width, bool filled);

			EQBody& mBody;
			std::optional<u32> mHeld;
			bool mMoved = false;
			Vec2 mLast;
			f64 mFrequency = 0.0;
			f64 mGain = 0.0;
			f64 mQ = 0.0;
		};
		class Strip final : public Canvas {
		public:
			Strip(EQBody& body, ElementHandle parent) : Canvas(body.mKit, parent, "eq-strip"), mBody(body) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
		private:
			EQBody& mBody;
		};

		f64 Get(u32 set, u32 band, eqeight::BandField field) const { return mValues[eqeight::BandParam(set, band, field)]; }
		ParamRef GetBand(eqeight::BandField field) const { return GetParam(eqeight::BandParam(mSet, mBand, field)); }
		std::string GetLabel() const;
		void Select(u32 band);
		void Toggle(u32 band);
		void OpenTypes(u32 band, Vec2 anchor, bool withSwitch);
		f64 GetRange() const { return GetSetting("range", 15.0); }

		std::vector<f64> mValues;
		u32 mSet = 0;
		u32 mBand = 0;
		u32 mShownKnobs = 0xFFFFFFFF;
		bool mListening = false;
		EQReadout mReadout;
		f64 mSeconds = 0.0;
		std::weak_ptr<EQMonitor> mMonitor;

		std::array<std::unique_ptr<Knob>, 3> mKnobs;
		std::unique_ptr<Graph> mGraph;
		std::unique_ptr<Strip> mStrip;
		IconButton mListen;
		IconButton mAnalyzer;
		std::array<ElementHandle, 2> mSets;
	};
}
