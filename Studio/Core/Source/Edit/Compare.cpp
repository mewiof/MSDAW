#include "Edit/Compare.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace daw {
	namespace {
		// a missing field doesn't compile
		struct Contents {
			static auto List(const Note& note) {
				const auto& [id, start, duration, pitch, velocity] = note;
				return std::tie(id, start, duration, pitch, velocity);
			}
			static auto List(const Sequence& sequence) {
				const auto& [id, notes] = sequence;
				return std::tie(id, notes);
			}
			static auto List(const MIDIClip& midi) {
				const auto& [sequence, length, offset] = midi;
				return std::tie(sequence, length, offset);
			}
			static auto List(const AudioClip& audio) {
				const auto& [path, offset, length, fileLength, reversed, warp, semitones, cents, gainDb, fadeIn, fadeOut] = audio;
				return std::tie(path, offset, length, fileLength, reversed, warp, semitones, cents, gainDb, fadeIn, fadeOut);
			}
			static auto List(const Clip& clip) {
				const auto& [id, name, start, enabled, content] = clip;
				return std::tie(id, name, start, enabled, content);
			}
			static auto List(const CurvePoint& point) {
				const auto& [id, beat, value, tension] = point;
				return std::tie(id, beat, value, tension);
			}
			static auto List(const Curve& curve) {
				const auto& [key, name, points] = curve;
				return std::tie(key, name, points);
			}
			static auto List(const ParamRef& param) {
				const auto& [owner, key, name] = param;
				return std::tie(owner, key, name);
			}
			static auto List(const Sidechain& sidechain) {
				const auto& [source, sourceName] = sidechain;
				return std::tie(source, sourceName);
			}
			static auto List(const PluginParamValue& entry) {
				const auto& [key, value] = entry;
				return std::tie(key, value);
			}
			static auto List(const Plugin& plugin) {
				const auto& [ref, state, values, panel, makesNotes, sidechain, scaling, legacyPanel, legacyValues] = plugin;
				return std::tie(ref, state, values, panel, makesNotes, sidechain, scaling, legacyPanel, legacyValues);
			}
			static auto List(const Mapping& mapping) {
				const auto& [macro, target, minimum, maximum] = mapping;
				return std::tie(macro, target, minimum, maximum);
			}
			static auto List(const Chain& chain) {
				const auto& [id, name, color, mixer, curves, devices] = chain;
				return std::tie(id, name, color, mixer, curves, devices);
			}
			static auto List(const Rack& rack) {
				const auto& [color, macros, macroCount, mappings, chains] = rack;
				return std::tie(color, macros, macroCount, mappings, chains);
			}
			static auto List(const ModulatorTarget& target) {
				const auto& [param, minimum, maximum, enabled] = target;
				return std::tie(param, minimum, maximum, enabled);
			}
			static auto List(const Modulator& modulator) {
				const auto& [lanes, seed, targets] = modulator;
				return std::tie(lanes, seed, targets);
			}
			static auto List(const Device& device) {
				const auto& [id, type, name, enabled, values, curves, extra] = device;
				return std::tie(id, type, name, enabled, values, curves, extra);
			}
			static auto List(const Track& track) {
				const auto& [id, kind, name, color, mixer, curves, devices, clips, children, unresolved] = track;
				return std::tie(id, kind, name, color, mixer, curves, devices, clips, children, unresolved);
			}
			static auto List(const Project& project) {
				const auto& [bpm, signature, master, tracks, sequences] = project;
				return std::tie(bpm, signature, master, tracks, sequences);
			}

			template <typename T>
			static bool IsSame(const T& a, const T& b) {
				if constexpr (requires { List(a); }) {
					const auto left = List(a);
					const auto right = List(b);
					return [&]<usize... I>(std::index_sequence<I...>) {
						return (IsSame(std::get<I>(left), std::get<I>(right)) && ...);
					}(std::make_index_sequence<std::tuple_size_v<decltype(left)>>());
				} else {
					return a == b;
				}
			}
			template <typename T>
			static bool IsSame(const Ref<T>& a, const Ref<T>& b) {
				return a == b || (a && b && IsSame(*a, *b));
			}
			template <typename T>
			static bool IsSame(const std::vector<T>& a, const std::vector<T>& b) {
				return std::ranges::equal(a, b, [](const T& left, const T& right) { return IsSame(left, right); });
			}
			template <typename... Types>
			static bool IsSame(const std::variant<Types...>& a, const std::variant<Types...>& b) {
				return a.index() == b.index() && std::visit([&]<typename T>(const T& value) { return IsSame(value, std::get<T>(b)); }, a);
			}
		};
	}

	bool HasSameContents(const Ref<Project>& a, const Ref<Project>& b) {
		return Contents::IsSame(a, b);
	}
}
