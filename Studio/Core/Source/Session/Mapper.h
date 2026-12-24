#pragma once

#include "Session/Controls.h"

namespace daw {
	class Mapper {
	public:
		enum class Mark : u8 {
			None,
			Open,
			Offered,
			Mapped
		};

		Mapper(Document& document, Controls& controls) : mDocument(document), mControls(controls) {}
		Mapper(const Mapper&) = delete;
		Mapper& operator=(const Mapper&) = delete;

		void Start(DeviceID device);
		void Stop();
		DeviceID GetDevice() const { return mDevice; }

		bool Offer(const ParamRef& param);
		const ParamRef& GetOffered() const { return mOffered; }
		u32 GetArmed() const { return mArmed; }
		Mark GetMark(const ParamRef& param) const;
		void PressMacro(u32 macro);

		void Update();
	private:
		void Map(u32 macro, const ParamRef& param);

		Document& mDocument;
		Controls& mControls;
		DeviceID mDevice;
		ParamRef mOffered;
		u32 mArmed = kMacroCount;
		ParamRef mSeen;
	};
}
