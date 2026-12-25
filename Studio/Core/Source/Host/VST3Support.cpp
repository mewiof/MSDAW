#include "Host/VST3Support.h"

#include "Base/Text.h"
#include "Host/PluginLibrary.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstpluginterfacesupport.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <memory>

namespace daw::vst3 {
	std::string ToText(const vst::TChar* text, usize capacity) {
		usize length = 0;
		while (length < capacity && text[length] != 0)
			++length;
		return ToUTF8({text, length});
	}

	std::string ToText(const sdk::TUID id) {
		// byte order of Windows on all systems (save format)
#if COM_COMPATIBLE
		static constexpr u8 kOrder[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
#else
		static constexpr u8 kOrder[] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
#endif
		std::string text;
		for (const u8 at : kOrder)
			text += std::format("{:02X}", (u8)id[at]);
		return text;
	}

	static std::string ToText(const char* text, usize capacity) {
		return CleanText({text, strnlen(text, capacity)});
	}

	Module* Module::Open(const std::filesystem::path& path, Status& status) {
		static std::map<std::filesystem::path, std::unique_ptr<Module>> sModules;
		std::unique_ptr<Module>& module = sModules[path];
		status = {};
		if (module)
			return module.get();

		void* library = OpenLibrary(path, status);
		if (!library)
			return nullptr;
		const auto getFactory = (sdk::IPluginFactory * (PLUGIN_API*)())FindFunction(library, "GetPluginFactory");
		if (!getFactory) {
			status = Status::Error("not a VST3 plugin");
			return nullptr;
		}
		if (!EnterVST3(library)) {
			status = Status::Error("the plugin couldn't start");
			return nullptr;
		}
		sdk::IPtr<sdk::IPluginFactory> factory = sdk::owned(getFactory());
		if (!factory) {
			status = Status::Error("the plugin couldn't start");
			return nullptr;
		}
		module = std::make_unique<Module>();
		module->mFactory = factory;
		if (const auto newer = sdk::U::cast<sdk::IPluginFactory3>(factory.get()))
			newer->setHostContext(GetHostContext());
		module->ReadClasses(path);
		return module.get();
	}

	void Module::ReadClasses(const std::filesystem::path& path) {
		sdk::PFactoryInfo maker;
		mFactory->getFactoryInfo(&maker);
		const auto newer = sdk::U::cast<sdk::IPluginFactory2>(mFactory.get());
		const auto newest = sdk::U::cast<sdk::IPluginFactory3>(mFactory.get());
		for (sdk::int32 i = 0; i < mFactory->countClasses(); ++i) {
			sdk::PClassInfo basic;
			if (mFactory->getClassInfo(i, &basic) != sdk::kResultOk || std::string_view(basic.category, strnlen(basic.category, sizeof(basic.category))) != kVstAudioEffectClass)
				continue;
			Class entry;
			std::memcpy(entry.id, basic.cid, sizeof(sdk::TUID));
			PluginInfo& info = entry.info;
			info.ref.format = PluginFormat::VST3;
			info.ref.path = PathText(path);
			info.ref.classID = ToText(entry.id);
			info.ref.name = ToText(basic.name, sizeof(basic.name));
			if (sdk::PClassInfo2 more; newer && newer->getClassInfo2(i, &more) == sdk::kResultOk) {
				info.vendor = ToText(more.vendor, sizeof(more.vendor));
				info.version = ToText(more.version, sizeof(more.version));
				info.category = ToText(more.subCategories, sizeof(more.subCategories));
			}
			if (sdk::PClassInfoW most; newest && newest->getClassInfoUnicode(i, &most) == sdk::kResultOk) {
				info.ref.name = ToText(most.name, sdk::PClassInfo::kNameSize);
				info.vendor = ToText(most.vendor, sdk::PClassInfoW::kVendorSize);
				info.version = ToText(most.version, sdk::PClassInfoW::kVersionSize);
				info.category = ToText(most.subCategories, sizeof(most.subCategories));
			}
			if (info.vendor.empty())
				info.vendor = ToText(maker.vendor, sizeof(maker.vendor));
			info.ref.instrument = info.category.find("Instrument") != std::string::npos;
			mClasses.push_back(std::move(entry));
		}
	}

	const Module::Class* Module::FindClass(const std::string& id) const {
		for (const Class& entry : mClasses) {
			if (id.empty() || EqualsNoCase(entry.info.ref.classID, id))
				return &entry;
		}
		return nullptr;
	}

	namespace {
		class AttributeList final : public sdk::U::Implements<sdk::U::Directly<vst::IAttributeList>> {
		public:
			sdk::tresult PLUGIN_API setInt(AttrID id, sdk::int64 value) override {
				mInts[id] = value;
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API getInt(AttrID id, sdk::int64& value) override { return Get(mInts, id, value); }
			sdk::tresult PLUGIN_API setFloat(AttrID id, double value) override {
				mFloats[id] = value;
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API getFloat(AttrID id, double& value) override { return Get(mFloats, id, value); }
			sdk::tresult PLUGIN_API setString(AttrID id, const vst::TChar* text) override {
				mStrings[id] = text ? text : u"";
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API getString(AttrID id, vst::TChar* text, sdk::uint32 bytes) override {
				const auto found = mStrings.find(id);
				const usize room = bytes / sizeof(vst::TChar);
				if (found == mStrings.end() || room == 0)
					return sdk::kResultFalse;
				const usize length = std::min(found->second.size(), room - 1);
				std::copy_n(found->second.data(), length, text);
				text[length] = 0;
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API setBinary(AttrID id, const void* data, sdk::uint32 bytes) override {
				mBinaries[id].assign((const u8*)data, (const u8*)data + bytes);
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API getBinary(AttrID id, const void*& data, sdk::uint32& bytes) override {
				const auto found = mBinaries.find(id);
				if (found == mBinaries.end())
					return sdk::kResultFalse;
				data = found->second.data();
				bytes = (sdk::uint32)found->second.size();
				return sdk::kResultOk;
			}
		private:
			template <typename T>
			static sdk::tresult Get(const std::map<std::string, T>& values, AttrID id, T& out) {
				const auto found = values.find(id);
				if (found == values.end())
					return sdk::kResultFalse;
				out = found->second;
				return sdk::kResultOk;
			}

			std::map<std::string, sdk::int64> mInts;
			std::map<std::string, double> mFloats;
			std::map<std::string, std::u16string> mStrings;
			std::map<std::string, std::vector<u8>> mBinaries;
		};

		class Message final : public sdk::U::Implements<sdk::U::Directly<vst::IMessage>> {
		public:
			sdk::FIDString PLUGIN_API getMessageID() override { return mID.c_str(); }
			void PLUGIN_API setMessageID(sdk::FIDString id) override { mID = id ? id : ""; }
			vst::IAttributeList* PLUGIN_API getAttributes() override { return mAttributes.get(); }
		private:
			std::string mID;
			sdk::IPtr<AttributeList> mAttributes = sdk::owned(new AttributeList());
		};

		using HostInterfaces = sdk::U::ImplementsNonDestroyable<sdk::U::Directly<vst::IHostApplication, vst::IPlugInterfaceSupport>>;
		class HostContext final : public HostInterfaces {
		public:
			sdk::tresult PLUGIN_API queryInterface(const sdk::TUID id, void** object) override { return FindRunLoop(id, object) ? sdk::kResultOk : HostInterfaces::queryInterface(id, object); }

			sdk::tresult PLUGIN_API getName(vst::String128 name) override {
				constexpr std::u16string_view kName = u"MSDAW Host";
				std::copy(kName.begin(), kName.end(), name);
				name[kName.size()] = 0;
				return sdk::kResultOk;
			}

			sdk::tresult PLUGIN_API createInstance(sdk::TUID classID, sdk::TUID interfaceID, void** object) override {
				if (!object)
					return sdk::kInvalidArgument;
				*object = nullptr;
				if (sdk::FUnknownPrivate::iidEqual(classID, vst::IMessage::iid)) {
					const auto message = sdk::owned(new Message());
					return message->queryInterface(interfaceID, object);
				}
				if (sdk::FUnknownPrivate::iidEqual(classID, vst::IAttributeList::iid)) {
					const auto attributes = sdk::owned(new AttributeList());
					return attributes->queryInterface(interfaceID, object);
				}
				return sdk::kResultFalse;
			}

			sdk::tresult PLUGIN_API isPlugInterfaceSupported(const sdk::TUID interfaceID) override {
				for (const sdk::FUID* known : {&sdk::IPluginBase::iid, &vst::IComponent::iid, &vst::IAudioProcessor::iid, &vst::IEditController::iid, &vst::IConnectionPoint::iid, &vst::IMidiMapping::iid}) {
					if (sdk::FUnknownPrivate::iidEqual(interfaceID, *known))
						return sdk::kResultTrue;
				}
				return sdk::kResultFalse;
			}
		};
	}

	sdk::FUnknown* GetHostContext() {
		static HostContext sContext;
		return sContext.unknownCast();
	}

	sdk::tresult PLUGIN_API MemoryStream::read(void* buffer, sdk::int32 count, sdk::int32* done) {
		const usize left = mData.size() - std::min(mAt, mData.size());
		const usize size = std::min((usize)std::max(count, 0), left);
		if (size > 0)
			std::memcpy(buffer, mData.data() + mAt, size);
		mAt += size;
		if (done)
			*done = (sdk::int32)size;
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API MemoryStream::write(void* buffer, sdk::int32 count, sdk::int32* done) {
		const usize size = (usize)std::max(count, 0);
		if (mAt + size > mData.size())
			mData.resize(mAt + size);
		if (size > 0)
			std::memcpy(mData.data() + mAt, buffer, size);
		mAt += size;
		if (done)
			*done = (sdk::int32)size;
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API MemoryStream::seek(sdk::int64 position, sdk::int32 mode, sdk::int64* result) {
		sdk::int64 at = position;
		if (mode == kIBSeekCur)
			at += (sdk::int64)mAt;
		else if (mode == kIBSeekEnd)
			at += (sdk::int64)mData.size();
		mAt = (usize)std::clamp<sdk::int64>(at, 0, (sdk::int64)mData.size());
		if (result)
			*result = (sdk::int64)mAt;
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API MemoryStream::tell(sdk::int64* position) {
		if (!position)
			return sdk::kInvalidArgument;
		*position = (sdk::int64)mAt;
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API MemoryStream::getStreamSize(sdk::int64& size) {
		size = (sdk::int64)mData.size();
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API MemoryStream::setStreamSize(sdk::int64 size) {
		mData.resize((usize)std::max<sdk::int64>(size, 0));
		mAt = std::min(mAt, mData.size());
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API EventList::getEvent(sdk::int32 index, vst::Event& event) {
		if (index < 0 || (u32)index >= mCount)
			return sdk::kInvalidArgument;
		event = mEvents[(usize)index];
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API EventList::addEvent(vst::Event& event) {
		if (mCount == mEvents.size())
			return sdk::kResultFalse;
		mEvents[mCount++] = event;
		return sdk::kResultOk;
	}

	u32 ValueQueue::Add(i32 offset, f64 value) {
		u32 at = mCount;
		while (at > 0 && mPoints[at - 1].offset > offset)
			--at;
		if (at > 0 && mPoints[at - 1].offset == offset) {
			mPoints[at - 1].value = value;
			return at - 1;
		}
		if (mCount == mPoints.size()) {
			if (at == mCount)
				mPoints[mCount - 1] = {offset, value};
			return mCount - 1;
		}
		std::copy_backward(mPoints.begin() + at, mPoints.begin() + mCount, mPoints.begin() + mCount + 1);
		mPoints[at] = {offset, value};
		++mCount;
		return at;
	}

	sdk::tresult PLUGIN_API ValueQueue::getPoint(sdk::int32 index, sdk::int32& offset, vst::ParamValue& value) {
		if (index < 0 || (u32)index >= mCount)
			return sdk::kResultFalse;
		offset = mPoints[(usize)index].offset;
		value = mPoints[(usize)index].value;
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ValueQueue::addPoint(sdk::int32 offset, vst::ParamValue value, sdk::int32& index) {
		index = (sdk::int32)Add(offset, value);
		return sdk::kResultOk;
	}

	void ParameterChanges::Resize(u32 params) {
		mQueues = std::vector<ValueQueue>(std::clamp(params, 16u, 4096u));
		mEntries = std::vector<Entry>(std::bit_ceil(mQueues.size() * 2));
		mCount = 0;
	}

	ValueQueue* ParameterChanges::Open(vst::ParamID id) {
		usize at = id * 0x9E3779B97F4A7C15 >> 32;
		for (;; ++at) {
			Entry& entry = mEntries[at & (mEntries.size() - 1)];
			if (entry.block == mBlock) {
				if (mQueues[entry.queue].GetID() == id)
					return &mQueues[entry.queue];
				continue;
			}
			if (mCount == mQueues.size())
				return nullptr;
			entry = {mBlock, mCount};
			mQueues[mCount].Begin(id);
			return &mQueues[mCount++];
		}
	}

	vst::IParamValueQueue* PLUGIN_API ParameterChanges::getParameterData(sdk::int32 index) {
		return index >= 0 && (u32)index < mCount ? &mQueues[(usize)index] : nullptr;
	}

	vst::IParamValueQueue* PLUGIN_API ParameterChanges::addParameterData(const vst::ParamID& id, sdk::int32& index) {
		if (ValueQueue* queue = Open(id)) {
			index = (sdk::int32)(queue - mQueues.data());
			return queue;
		}
		index = (sdk::int32)mCount;
		mSpare.Begin(id);
		return &mSpare;
	}
}
