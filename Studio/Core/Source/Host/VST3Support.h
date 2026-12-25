#pragma once

#include "Base/Status.h"
#include "Base/Types.h"
#include "Host/PluginFile.h"
#include "Model/Curve.h"

#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstattributes.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace daw::vst3 {
	namespace sdk = Steinberg;
	namespace vst = Steinberg::Vst;

	std::string ToText(const vst::TChar* text, usize capacity);
	std::string ToText(const sdk::TUID id);

	bool FindRunLoop(const sdk::TUID id, void** object);

	class Module {
	public:
		static Module* Open(const std::filesystem::path& path, Status& status);

		struct Class {
			sdk::TUID id = {};
			PluginInfo info;
		};
		const std::vector<Class>& GetClasses() const { return mClasses; }
		const Class* FindClass(const std::string& id) const;

		template <typename Interface>
		sdk::IPtr<Interface> Create(const sdk::TUID id) const {
			Interface* object = nullptr;
			if (mFactory->createInstance(id, Interface::iid, (void**)&object) != sdk::kResultOk || !object)
				return nullptr;
			return sdk::owned(object);
		}
	private:
		void ReadClasses(const std::filesystem::path& path);

		sdk::IPtr<sdk::IPluginFactory> mFactory;
		std::vector<Class> mClasses;
	};

	sdk::FUnknown* GetHostContext();

	class MemoryStream final : public sdk::U::ImplementsNonDestroyable<sdk::U::Directly<sdk::IBStream, sdk::ISizeableStream>> {
	public:
		MemoryStream() = default;
		explicit MemoryStream(std::vector<u8> data) : mData(std::move(data)) {}

		const std::vector<u8>& GetData() const { return mData; }
		void Rewind() { mAt = 0; }

		sdk::tresult PLUGIN_API read(void* buffer, sdk::int32 count, sdk::int32* done) override;
		sdk::tresult PLUGIN_API write(void* buffer, sdk::int32 count, sdk::int32* done) override;
		sdk::tresult PLUGIN_API seek(sdk::int64 position, sdk::int32 mode, sdk::int64* result) override;
		sdk::tresult PLUGIN_API tell(sdk::int64* position) override;
		sdk::tresult PLUGIN_API getStreamSize(sdk::int64& size) override;
		sdk::tresult PLUGIN_API setStreamSize(sdk::int64 size) override;
	private:
		std::vector<u8> mData;
		usize mAt = 0;
	};

	class EventList final : public sdk::U::ImplementsNonDestroyable<sdk::U::Directly<vst::IEventList>> {
	public:
		explicit EventList(u32 capacity) : mEvents(capacity) {}

		void Clear() { mCount = 0; }
		u32 GetCount() const { return mCount; }
		const vst::Event& Get(u32 index) const { return mEvents[index]; }

		sdk::int32 PLUGIN_API getEventCount() override { return (sdk::int32)mCount; }
		sdk::tresult PLUGIN_API getEvent(sdk::int32 index, vst::Event& event) override;
		sdk::tresult PLUGIN_API addEvent(vst::Event& event) override;
	private:
		std::vector<vst::Event> mEvents;
		u32 mCount = 0;
	};

	class ValueQueue final : public sdk::U::ImplementsNonDestroyable<sdk::U::Directly<vst::IParamValueQueue>> {
	public:
		void Begin(vst::ParamID id) {
			mID = id;
			mCount = 0;
		}
		vst::ParamID GetID() const { return mID; }
		u32 GetCount() const { return mCount; }
		u32 Add(i32 offset, f64 value);
		f64 GetLast() const { return mPoints[mCount - 1].value; }

		vst::ParamID PLUGIN_API getParameterId() override { return mID; }
		sdk::int32 PLUGIN_API getPointCount() override { return (sdk::int32)mCount; }
		sdk::tresult PLUGIN_API getPoint(sdk::int32 index, sdk::int32& offset, vst::ParamValue& value) override;
		sdk::tresult PLUGIN_API addPoint(sdk::int32 offset, vst::ParamValue value, sdk::int32& index) override;
	private:
		struct Point {
			i32 offset = 0;
			f64 value = 0.0;
		};

		vst::ParamID mID = vst::kNoParamId;
		std::array<Point, 24> mPoints;
		u32 mCount = 0;
	};

	class ParameterChanges final : public sdk::U::ImplementsNonDestroyable<sdk::U::Directly<vst::IParameterChanges>> {
	public:
		ParameterChanges() { Resize(0); }
		void Resize(u32 params);

		void Clear() {
			mCount = 0;
			++mBlock;
		}
		u32 GetCount() const { return mCount; }
		ValueQueue& Get(u32 index) { return mQueues[index]; }
		ValueQueue* Open(vst::ParamID id);

		sdk::int32 PLUGIN_API getParameterCount() override { return (sdk::int32)mCount; }
		vst::IParamValueQueue* PLUGIN_API getParameterData(sdk::int32 index) override;
		vst::IParamValueQueue* PLUGIN_API addParameterData(const vst::ParamID& id, sdk::int32& index) override;
	private:
		// hash table, entries of older blocks are free
		struct Entry {
			u64 block = 0;
			u32 queue = 0;
		};

		std::vector<ValueQueue> mQueues;
		std::vector<Entry> mEntries;
		ValueQueue mSpare;
		u32 mCount = 0;
		u64 mBlock = 1;
	};
}
