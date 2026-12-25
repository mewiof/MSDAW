#pragma once

#include "Kit/Canvas.h"
#include "Views/ValueSource.h"

#include <memory>
#include <string>

namespace daw {
	class ValueControl : public Canvas, public ValueTarget {
	public:
		ValueControl(Studio& studio, ElementHandle parent, std::string_view classes, std::unique_ptr<ValueSource> source);
		~ValueControl() override;

		void SetSource(std::unique_ptr<ValueSource> source);
		ValueSource& GetSource() { return *mSource; }
		void SetLabel(std::string label) { mLabel = std::move(label); }
		void StartTyping() override;
		void SetEnabled(bool enabled) { mEnabled = enabled; }

		std::function<void(std::vector<ui::Widgets::MenuItem>&)> onMenu;
		bool wheels = false;
	protected:
		static constexpr f32 kTravel = 200.0f;

		bool Refresh();
		f32 GetPosition() const { return mPosition; }
		f32 GetOrigin() const { return (f32)params::FillOrigin(mSource->GetSpec()); }
		const std::string& GetText() const { return mText; }
		const std::string& GetLabel() const { return mLabel.empty() ? mSource->GetSpec().GetLabel() : mLabel; }
		bool IsEnabled() const { return mEnabled; }
		bool IsHeld() const { return mHeld; }
		bool IsLit() const { return mEnabled && (IsPressed() || mSource->IsTouched()); }
		Paint GetAccent() const { return IsPressed() ? theme::kAccentHover : theme::kAccent; }
		bool IsTaken() const { return mDriver == ParamDriver::Macro || mDriver == ParamDriver::Modulator; }
		void DrawMarks(Painter& painter, f32 x, f32 y);
		bool Offer();
		virtual ui::Rect GetTextBox() const { return {0.0f, 0.0f, GetWidth(), GetHeight()}; }

		void OnPress(Vec2 at) override;
		void OnDrag(Vec2 at) override;
		void OnRelease() override;
		void OnDoubleClick(Vec2 at) override;
		void OnRightClick(Vec2 at) override;
		bool OnWheel(Vec2 notches, Vec2 at) override;

		Studio& mStudio;
		Life mLife;
	private:
		void SayTaken();
		Mapper& GetMapper() const { return mStudio.GetSession().GetMapper(); }

		std::unique_ptr<ValueSource> mSource;
		bool mEnabled = true;
		std::string mLabel;
		std::string mText;
		f64 mTextValue = 0.0;
		u32 mTextAge = 0;
		f32 mPosition = 0.0f;
		ParamDriver mDriver = ParamDriver::None;
		Vec2 mLast;
		f64 mHand = 0.0;
		bool mHeld = false;
		bool mMoving = false;
	};

	class Knob : public ValueControl {
	public:
		static constexpr f32 kWidth = 62.0f;
		static constexpr f32 kHeight = 74.0f;

		Knob(Studio& studio, ElementHandle parent, std::unique_ptr<ValueSource> source, std::string_view classes = "knob") : ValueControl(studio, parent, classes, std::move(source)) {}

		void SetPaint(Paint paint) { mPaint = paint; }
	protected:
		void Draw(Painter& painter) override;
		ui::Rect GetTextBox() const override { return {0.0f, GetHeight() - 17.0f, GetWidth(), 17.0f}; }
	private:
		Paint mPaint = theme::kNoPaint;
	};

	class ValueBox : public ValueControl {
	public:
		ValueBox(Studio& studio, ElementHandle parent, std::unique_ptr<ValueSource> source, std::string_view classes = "value-box") : ValueControl(studio, parent, classes, std::move(source)) {}

		void SetCaption(std::string caption) { mCaption = std::move(caption); }
		void SetFilled(bool filled) { mFilled = filled; }
	protected:
		void Draw(Painter& painter) override;
	private:
		std::string mCaption;
		bool mFilled = true;
	};

	class ChoiceBox : public ValueControl {
	public:
		ChoiceBox(Studio& studio, ElementHandle parent, std::unique_ptr<ValueSource> source, std::string_view classes = "value-box") : ValueControl(studio, parent, classes, std::move(source)) {}
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2) override {}
		void OnRelease() override;
		void OnDoubleClick(Vec2) override {}
	private:
		bool mArmed = false;
	};

	class SwitchBox : public ValueControl {
	public:
		SwitchBox(Studio& studio, ElementHandle parent, std::unique_ptr<ValueSource> source, std::string_view classes = "value-box") : ValueControl(studio, parent, classes, std::move(source)) {}
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2) override {}
		void OnRelease() override {}
		void OnDoubleClick(Vec2) override {}
	};

	std::unique_ptr<ValueControl> MakeControl(Studio& studio, ElementHandle parent, const ParamRef& param);
}
