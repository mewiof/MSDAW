#include "SessionRig.h"

#include "Devices/DeviceParams.h"
#include "Edit/ParamRules.h"

namespace daw::test {
	namespace {
		ParamSpec MakeSpec(ParamUnit unit, f64 minimum, f64 maximum) {
			ParamSpec spec;
			spec.unit = unit;
			spec.minimum = minimum;
			spec.maximum = maximum;
			return spec;
		}
	}

	TEST(ParamText, HasNoNegativeZero) {
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Volume), -0.04), "+0.0 dB");
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Volume), -0.06), "-0.1 dB");
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Volume), -100.0), "-inf dB");
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Pan), -0.004), "0.00");
		EXPECT_EQ(params::Format(MakeSpec(ParamUnit::Percent, -100.0, 100.0), -0.4), "0%");
		EXPECT_EQ(params::Format(MakeSpec(ParamUnit::Degrees, -180.0, 180.0), -0.3), "0\u00b0");
	}

	TEST(ParamText, UnitChangesAfterRounding) {
		const ParamSpec hertz = MakeSpec(ParamUnit::Hertz, 0.0, 20000.0);
		EXPECT_EQ(params::Format(hertz, 9.99), "9.99 Hz");
		EXPECT_EQ(params::Format(hertz, 9.996), "10.0 Hz");
		EXPECT_EQ(params::Format(hertz, 999.94), "999.9 Hz");
		EXPECT_EQ(params::Format(hertz, 999.96), "1.00 kHz");
		const ParamSpec time = MakeSpec(ParamUnit::Milliseconds, 0.0, 10000.0);
		EXPECT_EQ(params::Format(time, 99.94), "99.9 ms");
		EXPECT_EQ(params::Format(time, 99.96), "100 ms");
	}

	TEST(ParamText, ReadsOnlyWholeValues) {
		const auto parse = [](const ParamSpec& spec, const char* text) {
			f64 value = 0.0;
			return params::Parse(spec, text, value) ? value : NAN;
		};
		const ParamSpec hertz = MakeSpec(ParamUnit::Hertz, 20.0, 20000.0);
		const ParamSpec time = MakeSpec(ParamUnit::Milliseconds, 0.0, 10000.0);
		const ParamSpec& tempo = GetMixerSpec(MixerParam::BPM);
		for (const char* text : {"nan", "info", "inf", "Nancy", ""})
			EXPECT_TRUE(std::isnan(parse(tempo, text))) << text;
		EXPECT_EQ(parse(tempo, "120 bpm"), 120.0);
		EXPECT_EQ(parse(tempo, "128,5"), 128.5);
		EXPECT_EQ(parse(time, "1.5 sec"), 1500.0);
		EXPECT_EQ(parse(time, "2 S"), 2000.0);
		for (const char* text : {"500us", "3 dB", "1 2"})
			EXPECT_TRUE(std::isnan(parse(time, text))) << text;
		EXPECT_EQ(parse(hertz, "440 hz"), 440.0);
		for (const char* text : {"1,000", "1,000.5", "12,500 Hz"})
			EXPECT_TRUE(std::isnan(parse(hertz, text))) << text;
		EXPECT_EQ(parse(time, "0,125"), 0.125);
	}

	TEST(OwnerIndex, FindsAllOwners) {
		Song song;
		const TrackID track = song.AddTrack("A");
		const DeviceID outer = song.AddDevice(track, "Rack");
		const ChainID chain = song.GetDevice(outer).GetRack()->chains.front()->id;
		const DeviceID inner = song.AddDevice(chain, "Rack");
		const ChainID deep = song.GetDevice(inner).GetRack()->chains.front()->id;
		const DeviceID limiter = song.AddDevice(deep, "Limiter");
		const DeviceID last = song.AddDevice(song.project->master->id, "Limiter");
		const OwnerIndex index(song.project);
		for (const OwnerID owner : {OwnerID(track), OwnerID(song.project->master->id), OwnerID(outer), OwnerID(chain), OwnerID(inner), OwnerID(deep), OwnerID(limiter), OwnerID(last)}) {
			const OwnerPlace place = index.Find(owner);
			const OwnerPlace walked = find::OwnerByID(*song.project, owner);
			ASSERT_TRUE(place) << owner.value;
			EXPECT_EQ(place.GetID(), owner);
			EXPECT_EQ(place.track, walked.track);
			EXPECT_EQ(place.chain, walked.chain);
			EXPECT_EQ(place.device, walked.device);
			EXPECT_TRUE(find::HasOwner(*place.track, owner)) << owner.value;
			EXPECT_EQ(find::HasOwner(*song.GetDevice(outer).GetRack(), owner), owner == OwnerID(chain) || owner == OwnerID(inner) || owner == OwnerID(deep) || owner == OwnerID(limiter)) << owner.value;
		}
		EXPECT_EQ(index.Find(limiter).track->id, track);
		EXPECT_EQ(index.Find(limiter).chain->id, deep);
		EXPECT_EQ(index.Find(inner).chain->id, chain);
		EXPECT_EQ(index.Find(outer).chain, nullptr);
		EXPECT_TRUE(index.Find(song.project->master->id).IsMaster());
		EXPECT_FALSE(index.Find(last).IsMaster());
		EXPECT_FALSE(index.Find(DeviceID::New()));
		EXPECT_FALSE(OwnerIndex().Find(track));
	}

	TEST(ParamRules, MatchProjectLookups) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("A");
		const DeviceID rack = rig.AddDevice(track, "Rack");
		const ChainID chain = find::DeviceByID(rig.Get(), rack).device->GetRack()->chains.front()->id;
		const DeviceID eq = rig.AddDevice(chain, "EQEight");
		const DeviceID modulator = rig.AddDevice(track, "Modulator");
		const DeviceID gone = rig.AddPlugin(track, VST2("Missing"));
		rig.Apply([&](Draft& draft) { edits::SetParam(draft, {gone, 7, {}}, 0.25); });
		const Project& project = rig.Get();
		for (const OwnerID owner : {OwnerID(track), OwnerID(project.master->id), OwnerID(rack), OwnerID(chain), OwnerID(eq), OwnerID(modulator), OwnerID(gone), OwnerID(DeviceID::New())}) {
			const OwnerPlace place = find::OwnerByID(project, owner);
			for (ParamKey key = 0; key < 200; ++key) {
				const ParamRef param = {owner, key, {}};
				EXPECT_EQ(edits::FindSpec(place, key), edits::FindSpec(project, param)) << owner.value << " " << key;
				EXPECT_EQ(edits::GetParam(project, place, key), edits::GetParam(project, param)) << owner.value << " " << key;
				EXPECT_EQ(edits::CanAutomate(place, key), edits::CanAutomate(project, param)) << owner.value << " " << key;
				EXPECT_EQ(edits::CanMap(*find::DeviceByID(project, rack).device, place, key), edits::CanMap(project, rack, param)) << owner.value << " " << key;
				EXPECT_EQ(edits::CanModulate(*find::DeviceByID(project, modulator).device, place, key), edits::CanModulate(project, modulator, param)) << owner.value << " " << key;
			}
		}
		EXPECT_FALSE(edits::CanMap(project, {track.value}, {eq, 0, {}}));
	}

	TEST(ParamText, PluginsWithoutTextUsePercent) {
		SessionRig rig;
		const ParamRef cutoff = {rig.AddPlugin(rig.AddTrack(), VST2("Missing")), 3, "Cutoff"};
		rig.Settle();
		const Controls& controls = rig.session.GetControls();
		EXPECT_EQ(controls.Format(cutoff, 0.25), "25.0 %");
		EXPECT_DOUBLE_EQ(controls.Parse(cutoff, "25.0 %").value_or(-1.0), 0.25);
		EXPECT_DOUBLE_EQ(controls.Parse(cutoff, "25").value_or(-1.0), 0.25);
		EXPECT_DOUBLE_EQ(controls.Parse(cutoff, "200").value_or(-1.0), 1.0);
	}

	TEST(TempoKnob, ShowsAutomatedTempo) {
		SessionRig rig;
		rig.AddTrack();
		Controls& controls = rig.session.GetControls();
		const ParamRef tempo = {rig.Get().master->id, (ParamKey)MixerParam::BPM, "BPM"};
		EXPECT_TRUE(controls.Set(tempo, 90.0));
		EXPECT_EQ(controls.GetLive(tempo), 90.0);
		EXPECT_EQ(controls.GetDriver(tempo), ParamDriver::None);
		rig.Apply([&](Draft& draft) {
			edits::AddPoint(draft, tempo, 0.0, 100.0);
			edits::AddPoint(draft, tempo, 4.0, 200.0);
		});
		rig.session.SetMarker(2.0);
		rig.Tick(3);
		EXPECT_NEAR(controls.GetLive(tempo), 150.0, 1e-6);
		EXPECT_EQ(controls.GetDriver(tempo), ParamDriver::Automation);
		const usize step = rig.GetStep();
		EXPECT_FALSE(controls.Set(tempo, 60.0));
		EXPECT_FALSE(controls.Drag(this, tempo, 60.0));
		EXPECT_EQ(rig.GetStep(), step);
		EXPECT_EQ(rig.Get().bpm, 90.0);
		rig.Apply([&](Draft& draft) { edits::ClearCurve(draft, tempo); });
		EXPECT_TRUE(controls.Set(tempo, 60.0));
	}
}
