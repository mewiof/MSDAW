#pragma once

#include "Session/PluginEdits.h"

#include <optional>
#include <string>
#include <vector>

namespace daw {
	class Controls {
	public:
		Controls(Document& document, PluginHost& host, AudioEngine& engine, PluginEdits& plugins) : mDocument(document), mHost(host), mEngine(engine), mPlugins(plugins) {}
		Controls(const Controls&) = delete;
		Controls& operator=(const Controls&) = delete;

		// pointers are valid until the next edit
		OwnerPlace Find(OwnerID owner) const;

		std::optional<ParamSpec> GetSpec(const ParamRef& param) const;
		std::string GetName(const ParamRef& param) const;
		std::string Describe(const ParamRef& param) const;
		std::vector<ParamRef> List(OwnerID owner) const;
		std::string Format(const ParamRef& param, f64 value) const;
		std::optional<f64> Parse(const ParamRef& param, const std::string& text) const;

		f64 GetValue(const ParamRef& param) const;
		f64 GetLive(const ParamRef& param) const;
		ParamDriver GetDriver(const ParamRef& param) const;

		bool Drag(const void* owner, const ParamRef& param, f64 value);
		bool Set(const ParamRef& param, f64 value, bool wheel = false);
		bool Reset(const ParamRef& param);

		struct Turn {
			ParamRef param;
			f64 value = 0.0;
		};
		bool Drag(const void* owner, const std::string& label, const std::vector<Turn>& turns);
		bool Set(const std::string& label, const std::vector<Turn>& turns, bool wheel = false);

		const ParamRef& GetLastEdited() const { return mLast; }
		u32 GetEditCount() const { return mEdits; }
		void Update();
	private:
		struct PluginKnob {
			PluginInstance* instance = nullptr;
			u32 index = 0;

			explicit operator bool() const { return instance != nullptr; }
			const PluginParam& GetInfo() const { return instance->GetParams()[index]; }
		};
		PluginKnob FindKnob(const ParamRef& param) const;
		bool IsTempoAutomated(const ParamRef& param) const;
		bool Prepare(const ParamRef& param);
		std::vector<Turn> Prepare(const std::vector<Turn>& turns);
		void Remember(const std::vector<Turn>& turns);

		Document& mDocument;
		PluginHost& mHost;
		AudioEngine& mEngine;
		PluginEdits& mPlugins;
		mutable OwnerIndex mOwners;
		ParamRef mLast;
		u32 mEdits = 0;
	};
}
