#pragma once

#include "App/View.h"

#include <functional>
#include <optional>

namespace daw {
	ParamSpec MakeCount(std::string name, f64 minimum, f64 maximum, f64 initial);
	ParamSpec MakeChoice(std::string name, std::vector<std::string> choices);

	class ValueSource {
	public:
		virtual ~ValueSource() = default;

		virtual bool Refresh() { return true; }
		const ParamSpec& GetSpec() const { return mSpec; }
		virtual f64 GetValue() const = 0;
		virtual f64 GetLive() const { return GetValue(); }
		virtual std::string Format(f64 value) const { return params::Format(mSpec, value); }
		virtual std::optional<f64> Parse(const std::string& text) const;

		virtual bool Drag(const void* owner, f64 value) = 0;
		virtual bool Set(f64 value, bool wheel = false) = 0;
		virtual bool Reset() { return Set(mSpec.initial); }

		virtual const ParamRef* FindParam() const { return nullptr; }
		virtual ParamDriver GetDriver() const { return ParamDriver::None; }
		virtual bool IsOverridden() const { return false; }
		virtual bool IsTouched() const { return false; }
		virtual void FillMenu(std::vector<ui::Widgets::MenuItem>&) {}
	protected:
		ParamSpec mSpec;
	};

	class ParamSource : public ValueSource, View {
	public:
		ParamSource(Studio& studio, ParamRef param) : View(studio), mParam(std::move(param)) {}

		bool Refresh() override;
		f64 GetValue() const override { return mSession.GetControls().GetValue(mParam); }
		f64 GetLive() const override { return mSession.GetControls().GetLive(mParam); }
		std::string Format(f64 value) const override { return mSession.GetControls().Format(mParam, value); }
		std::optional<f64> Parse(const std::string& text) const override { return mSession.GetControls().Parse(mParam, text); }
		bool Drag(const void* owner, f64 value) override { return mSession.GetControls().Drag(owner, mParam, value); }
		bool Set(f64 value, bool wheel) override { return mSession.GetControls().Set(mParam, value, wheel); }
		const ParamRef* FindParam() const override { return &mParam; }
		ParamDriver GetDriver() const override { return mSession.GetControls().GetDriver(mParam); }
		bool IsOverridden() const override { return mEngine.IsOverridden(mParam); }
		bool IsTouched() const override { return mSession.GetControls().GetLastEdited() == mParam; }
		void FillMenu(std::vector<ui::Widgets::MenuItem>& items) override;
	private:
		ParamRef mParam;
		u32 mWait = 0;
		bool mThere = false;
	};

	class NumberSource : public ValueSource {
	public:
		using Setter = std::function<void(f64 value, const Gesture& gesture)>;

		NumberSource(ParamSpec spec, std::function<f64()> get, Setter set) : mGet(std::move(get)), mSet(std::move(set)) { mSpec = std::move(spec); }

		f64 GetValue() const override { return mGet(); }
		std::string Format(f64 value) const override { return format ? format(value) : ValueSource::Format(value); }
		bool Drag(const void* owner, f64 value) override;
		bool Set(f64 value, bool wheel) override;

		std::function<std::string(f64)> format;
	private:
		std::function<f64()> mGet;
		Setter mSet;
	};
}
