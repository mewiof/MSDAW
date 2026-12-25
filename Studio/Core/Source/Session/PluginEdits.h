#pragma once

#include "Engine/AudioEngine.h"
#include "Format/LegacyNames.h"
#include "Host/PluginHost.h"
#include "Session/Document.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace daw {
	class PluginEdits {
	public:
		PluginEdits(Document& document, PluginHost& host, AudioEngine& engine) : mDocument(document), mHost(host), mEngine(engine) {}
		PluginEdits(const PluginEdits&) = delete;
		PluginEdits& operator=(const PluginEdits&) = delete;

		std::function<void(DeviceID device)> onWantsEditor;

		void Update(f64 seconds);
		void Clear();

		void Remember(const std::vector<ParamRef>& params);
		void Remember(const ParamRef& param) { Remember(std::vector{param}); }
		void Sync();

		void SetLearning(DeviceID device) { mLearning = device; }
		DeviceID GetLearning() const { return mLearning; }
		std::optional<ParamRef> TakeTouched() { return std::exchange(mTouched, std::nullopt); }
	private:
		struct Known {
			struct Value {
				f64 value = 0.0;
				f64 candidate = -1.0;
			};
			std::unordered_map<ParamKey, Value> values;
			std::vector<PluginParamName> names;
			u32 cursor = 0;
			f64 open = -1e9;
		};
		struct Knob {
			PluginInstance* instance = nullptr;
			Known::Value* known = nullptr;
			u32 index = 0;

			explicit operator bool() const { return known != nullptr; }
		};
		using Values = std::map<ParamKey, f64>;
		struct DeviceValues {
			// versions with another state have other values
			std::shared_ptr<PluginStateCell> state;
			Values values;
		};

		Knob FindKnob(DeviceID device, ParamKey key);
		const Device* FindDevice(DeviceID device);

		void OnLoaded(DeviceID device);
		void OnBegin(DeviceID device, ParamKey key, f64 value);
		void OnEdit(DeviceID device, ParamKey key, f64 value);
		void OnMoved(DeviceID device, const Values& values);
		bool IsInReach(DeviceID device) const;
		void Touch(DeviceID device);
		bool ReadValues(DeviceID device);

		void Remember(DeviceID device, ParamKey key, f64 value);
		void RememberDriven();
		void StoreRemembered();
		static void Store(Draft& draft, DeviceID device, const DeviceValues& entry, bool replace);

		bool IsMoving(DeviceID device, ParamKey key) const;
		void Commit();
		void EndGesture();

		enum class Reason : u8 {
			Looked,
			Saving,
			Announced
		};
		static bool HasMoved(const Knob& knob, f64 told, Reason reason);
		void Adopt(DeviceID device, Reason reason);
		void Insist(DeviceID device, Reason reason);
		void Look();
		std::optional<f64> GetTold(DeviceID device, const Knob& knob) const;

		Document& mDocument;
		PluginHost& mHost;
		AudioEngine& mEngine;
		std::unordered_map<DeviceID, Known> mKnown;
		std::vector<PluginHost::Event> mWaiting;
		Ref<Project> mSearched;
		std::unordered_map<DeviceID, const Device*> mFound;

		std::unordered_map<DeviceID, DeviceValues> mRemembered;
		u64 mSerial = 0;

		std::unordered_map<DeviceID, DeviceValues> mMoving;
		std::vector<ParamRef> mTaught;
		std::vector<std::pair<DeviceID, ParamKey>> mHeld;
		std::string mLabel;
		f64 mMoved = 0.0;
		bool mUncommitted = false;

		DeviceID mLearning;
		std::optional<ParamRef> mTouched;
		f64 mSeconds = 0.0;
		usize mTurn = 0;
	};
}
