#pragma once

#include "App/View.h"
#include "Kit/ListView.h"
#include "Kit/SearchField.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace daw {
	class ParamPicker : View {
	public:
		explicit ParamPicker(Studio& studio) : View(studio) {}
		~ParamPicker() { Close(); }

		struct Section {
			std::string title;
			std::vector<ParamRef> params;
		};
		std::vector<Section> MakeSections(TrackID track) const;

		struct Options {
			std::function<bool(const ParamRef&)> marked;
			bool stays = false;
		};
		void Open(ElementHandle anchor, std::vector<Section> sections, std::function<void(const ParamRef&)> onPick, Options options);
		void Close();
	private:
		struct Entry {
			ParamRef param;
			std::string text;
			std::string lower;
		};
		class List final : public ListView {
		public:
			List(ParamPicker& picker, ElementHandle parent) : ListView(picker.mKit, parent), mPicker(picker) {}
			void Move(i32 rows);
			void SetFocus(usize row) { mFocus = row; }
			usize GetFocus() const { return mFocus; }
		protected:
			usize GetRowCount() const override { return mPicker.mShown.size(); }
			void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
			std::string GetHint() const override { return "No matches"; }
			void OnRowClick(usize row, Vec2) override { mPicker.Pick(row); }
		private:
			ParamPicker& mPicker;
			usize mFocus = 0;
		};
		void Search(std::string_view text);
		void Pick(usize row);

		ElementHandle mRoot;
		std::unique_ptr<SearchField> mSearch;
		std::unique_ptr<List> mList;
		std::vector<Entry> mEntries;
		std::vector<usize> mShown;
		std::function<void(const ParamRef&)> mOnPick;
		Options mOptions;
	};
}
