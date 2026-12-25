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

		void Remember(const ParamRef& param);
		void Sync();

		void SetLearning(DeviceID device) { mLearning = device; }
		DeviceID GetLearning() const { return mLearning; }
		std::optional<ParamRef> TakeTouched() { return std::exchange(mTouched, std::nullopt); }
	private:
		struct Known {
			struct Value {
				f64 value = 0.0;
				bool confirmed = false;
				f64 candidate = -1.0;
			};
			std::vector<Value> values;
			std::vector<PluginParamName> names;
			u32 cursor = 0;
			f64 open = -1e9;
		};

		void OnLoaded(DeviceID device);
		void OnBegin(DeviceID device, u32 index, f64 value);
		void OnEdit(DeviceID device, u32 index, f64 value);
		void OnEnd(DeviceID device, u32 index);
		void OnMoved(DeviceID device, u32 index, f64 value);
		bool IsInReach(DeviceID device) const;
		void Touch(DeviceID device);
		bool ReadValues(DeviceID device);
		void EndGesture();

		enum class Reason : u8 {
			Looked,
			Saving,
			Announced
		};
		static bool HasMoved(Known::Value& known, f64 told, f64 now, Reason reason);
		void Adopt(const Device& device, Reason reason);
		void Insist(DeviceID device, Reason reason);
		void Look();
		std::optional<f64> GetTold(DeviceID device, const PluginInstance& instance, u32 index) const;

		Document& mDocument;
		PluginHost& mHost;
		AudioEngine& mEngine;
		std::unordered_map<DeviceID, Known> mKnown;
		std::vector<PluginHost::Event> mWaiting;

		std::vector<std::pair<ParamRef, f64>> mMoving;
		std::vector<std::pair<DeviceID, u32>> mHeld;
		std::string mLabel;
		f64 mMoved = 0.0;

		DeviceID mLearning;
		std::optional<ParamRef> mTouched;
		f64 mSeconds = 0.0;
		usize mTurn = 0;
	};
}
