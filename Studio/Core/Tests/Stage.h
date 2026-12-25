#pragma once

#include "Build.h"
#include "Engine/PlanCompiler.h"
#include "Engine/Renderer.h"
#include "Rig.h"

#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace daw::test {
	class TestPlugin : public Processor {
	public:
		explicit TestPlugin(std::string kind) : mKind(std::move(kind)) {}

		struct Event {
			i64 frame = 0;
			u64 clock = 0;
			MIDIEvent event;
		};
		struct Change {
			u64 clock = 0;
			ParamKey key = 0;
			f64 value = 0.0;
		};

		void Prepare(f64) override {}
		void SetValue(ParamKey key, f64 value) override { mValues[key] = value; }
		u32 GetParamCount() const override { return (u32)mValues.size(); }
		u32 GetLatency(const Device&) const override { return latency; }
		void Reset() override {
			++resets;
			mForgotten.insert(mForgotten.end(), mHeld.begin(), mHeld.end());
			mHeld.clear();
			mPast.clear();
		}

		void Process(ProcessContext& context) override {
			if (watch)
				watch(context.play);
			positions.push_back(context.play);
			usize note = 0;
			usize param = 0;
			const std::span<const MIDIEvent> notes = context.notes;
			for (u32 i = 0; i < context.frames; ++i) {
				const i64 frame = context.play.playing ? context.play.frame + i : context.play.frame;
				for (; param < context.params.size() && context.params[param].frame <= i; ++param) {
					mValues[context.params[param].key] = context.params[param].value;
					changes.push_back({context.play.clock + i, context.params[param].key, context.params[param].value});
				}
				for (; note < notes.size() && notes[note].frame <= i; ++note) {
					const MIDIEvent& event = notes[note];
					events.push_back({frame, context.play.clock + i, event});
					if (event.IsNoteOn())
						mHeld.push_back(event.note);
					if (event.IsNoteOff() && std::erase(mHeld, event.note) == 0 && std::erase(mForgotten, event.note) == 0)
						++strayEnds;
					if (mKind == "Octave" && context.made) {
						MIDIEvent higher = event;
						higher.data1 += 12;
						higher.note = -1;
						context.made->Add(higher);
					}
				}
				for (f32* channel : {context.left, context.right}) {
					if (mKind == "Tone")
						channel[i] = 0.1f * (f32)mHeld.size();
					else if (mKind == "Gain")
						channel[i] *= (f32)mValues[0];
					else if (mKind == "Ring")
						channel[i] = mRing[channel == context.right] = std::max(channel[i], mRing[channel == context.right] * 0.99962f);
					else if (mKind == "Offset")
						channel[i] += 0.01f;
					else if (mKind == "Broken")
						channel[i] = std::numeric_limits<f32>::quiet_NaN();
					else if (mKind == "Listen")
						channel[i] = context.detector ? context.detector[i] : 0.0f;
				}
				if (latency > 0) {
					mPast.push_back({context.left[i], context.right[i]});
					const bool there = mPast.size() > latency;
					context.left[i] = there ? mPast[mPast.size() - 1 - latency][0] : 0.0f;
					context.right[i] = there ? mPast[mPast.size() - 1 - latency][1] : 0.0f;
				}
			}
			EXPECT_EQ(note, notes.size());
		}

		std::string Describe() const {
			std::string text;
			for (const Event& entry : events)
				text += std::format("{}{} {} {}", text.empty() ? "" : ", ", entry.event.data1, entry.event.IsNoteOn() ? "on" : entry.event.IsNoteOff() ? "off" : "other", entry.frame);
			return text;
		}
		usize GetHeldCount() const { return mHeld.size(); }

		u32 latency = 0;
		u32 resets = 0;
		u32 strayEnds = 0;
		std::vector<Event> events;
		std::vector<Change> changes;
		std::vector<PlayState> positions;
		std::function<void(const PlayState&)> watch;
	private:
		std::string mKind;
		std::array<f64, 8> mValues{1.0};
		std::vector<i32> mHeld;
		std::vector<i32> mForgotten;
		std::vector<std::array<f32, 2>> mPast;
		std::array<f32, 2> mRing{};
	};

	class ThreadLog {
	public:
		void WorkFor(std::chrono::milliseconds time) {
			const auto start = std::chrono::steady_clock::now();
			while (std::chrono::steady_clock::now() - start < time) {
			}
			const std::lock_guard lock(mMutex);
			threads.insert(std::this_thread::get_id());
		}

		std::set<std::thread::id> threads;
	private:
		std::mutex mMutex;
	};

	class Stage {
	public:
		explicit Stage(u32 threads = 0) : compiler(MakeSources()), renderer(threads) {}

		Song song;
		PlanOptions options;
		std::map<std::string, Ref<Sample>> samples;
		std::map<DeviceID, std::shared_ptr<TestPlugin>> plugins;
		std::map<DeviceID, std::shared_ptr<Processor>> processors;
		PlanCompiler compiler;
		Renderer renderer;

		void Update() {
			std::unique_ptr<RenderPlan> plan = compiler.Compile(song.project, options);
			latency = plan->latency;
			renderer.Submit(std::move(plan));
			renderer.Collect();
		}
		u32 latency = 0;

		DeviceID AddPlugin(OwnerID host, const std::string& kind, u32 delay = 0) {
			PluginRef ref;
			ref.name = kind;
			const Ref<Device> device = MakePluginDevice(ref);
			song.Apply([&](Draft& draft) { edits::InsertDevice(draft, host, 1000, device); });
			auto plugin = std::make_shared<TestPlugin>(kind);
			plugin->latency = delay;
			plugins[device->id] = plugin;
			return device->id;
		}
		TestPlugin& Get(DeviceID id) { return *plugins.at(id); }

		void SetSample(Stereo audio, const std::string& path = "C:/test.wav", u32 rate = 48000) {
			auto sample = std::make_shared<Sample>();
			sample->left = std::move(audio.left);
			sample->right = std::move(audio.right);
			sample->rate = rate;
			samples[path] = sample;
		}

		void SetParam(OwnerID owner, ParamKey key, f64 value) {
			song.Apply([&](Draft& draft) { edits::SetParam(draft, {owner, key, {}}, value); });
		}

		void Play(f64 beat = 0.0) { Send(RenderCommand::Kind::Play, beat); }
		void Stop() { Send(RenderCommand::Kind::Stop, 0.0); }
		void Seek(f64 beat) { Send(RenderCommand::Kind::Seek, beat); }
		void SendLive(TrackID track, const MIDIEvent& event) {
			RenderCommand command;
			command.kind = RenderCommand::Kind::Live;
			command.track = track;
			command.event = event;
			ASSERT_TRUE(renderer.Send(command));
		}

		Stereo Render(usize frames) {
			Stereo out((frames + kBlockFrames - 1) / kBlockFrames * kBlockFrames);
			for (usize at = 0; at < out.GetFrames(); at += kBlockFrames)
				renderer.Render(out.left.data() + at, out.right.data() + at);
			return out;
		}
	private:
		PlanCompiler::Sources MakeSources() {
			PlanCompiler::Sources sources;
			sources.plugin = [this](const Device& device) -> std::shared_ptr<Processor> {
				if (const auto other = processors.find(device.id); other != processors.end())
					return other->second;
				const auto found = plugins.find(device.id);
				return found != plugins.end() ? found->second : nullptr;
			};
			sources.sample = [this](const std::string& path) -> Ref<Sample> {
				const auto found = samples.find(path);
				return found != samples.end() ? found->second : nullptr;
			};
			return sources;
		}

		void Send(RenderCommand::Kind kind, f64 beat) {
			RenderCommand command;
			command.kind = kind;
			command.beat = beat;
			ASSERT_TRUE(renderer.Send(command));
		}
	};

	inline constexpr usize kBeat = 24000;
}
