#pragma once

#include "App/View.h"
#include "Views/ValueControl.h"

#include <memory>
#include <vector>

namespace daw {
	class LinkList : View {
	public:
		explicit LinkList(Studio& studio) : View(studio) {}
		~LinkList() { Close(); }

		void Open(ElementHandle anchor, DeviceID device);
		void Close();
		void Update();
	private:
		struct Link {
			ParamRef target;
			f64 minimum = 0.0;
			f64 maximum = 1.0;
			u32 macro = 0;
			bool enabled = true;
		};
		std::vector<Link> GetLinks() const;
		void Fill();
		std::unique_ptr<ValueBox> AddRange(ElementHandle row, const ParamRef& target, bool maximum);
		void SetRange(const ParamRef& target, bool maximum, f64 value, const Gesture& gesture);

		DeviceID mDevice;
		ElementHandle mRoot;
		ElementHandle mRows;
		std::vector<std::unique_ptr<ValueBox>> mBoxes;
		Ref<Project> mProject;
	};
}
