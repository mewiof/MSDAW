#pragma once

#include "Base/ID.h"
#include "Base/Types.h"
#include "Model/Param.h"
#include "Time/Grid.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace daw {
	struct TrackView {
		bool folded = false;
		f32 height = 0.0f;
		bool automation = false;
		ParamRef shown;
	};

	struct DeviceView {
		std::vector<std::pair<std::string, f64>> settings;

		f64 Get(std::string_view name, f64 fallback) const {
			for (const auto& [key, value] : settings) {
				if (key == name)
					return value;
			}
			return fallback;
		}

		void Set(std::string_view name, f64 value) {
			for (auto& [key, current] : settings) {
				if (key == name) {
					current = value;
					return;
				}
			}
			settings.push_back({std::string(name), value});
		}
	};

	struct ProjectView {
		f64 pixelsPerBeat = 60.0;
		f64 scrollBeat = 0.0;
		f64 scrollY = 0.0;
		GridSetting grid = {1, 4, true};
		f64 selectionStart = 0.0;
		f64 selectionEnd = 0.0;
		bool loopEnabled = false;
		f64 loopStart = 0.0;
		f64 loopEnd = 4.0;
		std::unordered_map<TrackID, TrackView> tracks;
		std::unordered_map<ClipID, GridSetting> clipGrids;
		std::unordered_map<DeviceID, DeviceView> devices;
	};
}
