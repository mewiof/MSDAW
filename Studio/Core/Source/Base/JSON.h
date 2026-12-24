#pragma once

#include "Base/Status.h"
#include "Base/Types.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace daw {
	class JSONValue {
	public:
		enum class Kind : u8 {
			Null,
			Bool,
			Number,
			String,
			Array,
			Object
		};
		using Member = std::pair<std::string, JSONValue>;

		static Status Parse(std::string_view text, JSONValue& out);

		Kind GetKind() const { return mKind; }
		bool IsObject() const { return mKind == Kind::Object; }
		bool IsArray() const { return mKind == Kind::Array; }
		bool IsString() const { return mKind == Kind::String; }
		bool IsNumber() const { return mKind == Kind::Number; }

		bool AsBool(bool fallback = false) const { return mKind == Kind::Bool ? mNumber != 0.0 : fallback; }
		f64 AsNumber(f64 fallback = 0.0) const { return mKind == Kind::Number ? mNumber : fallback; }
		f32 AsFloat(f32 fallback = 0.0f) const { return mKind == Kind::Number ? (f32)mNumber : fallback; }
		i64 AsInteger(i64 fallback = 0) const;
		const std::string& AsString() const { return mString; }

		const std::vector<JSONValue>& Items() const { return mItems; }
		const std::vector<Member>& Members() const { return mMembers; }

		const JSONValue& operator[](std::string_view name) const;
		const JSONValue& At(usize index) const;
	private:
		friend class JSONParser;

		Kind mKind = Kind::Null;
		f64 mNumber = 0.0;
		std::string mString;
		std::vector<JSONValue> mItems;
		std::vector<Member> mMembers;
	};

	class JSONWriter {
	public:
		JSONWriter() = default;
		explicit JSONWriter(bool inlined) : mInlined(inlined) {}

		JSONWriter& BeginObject();
		JSONWriter& EndObject();
		JSONWriter& BeginArray(bool inlined = false);
		JSONWriter& EndArray();
		JSONWriter& Key(std::string_view name);

		JSONWriter& Value(bool value);
		JSONWriter& Value(f64 value);
		JSONWriter& Value(f32 value);
		JSONWriter& Value(i64 value);
		JSONWriter& Value(u64 value) { return Value((i64)value); }
		JSONWriter& Value(i32 value) { return Value((i64)value); }
		JSONWriter& Value(u32 value) { return Value((i64)value); }
		JSONWriter& Value(std::string_view value);
		// a literal would pick the bool overload
		JSONWriter& Value(const char* value) { return Value(std::string_view(value)); }

		JSONWriter& Raw(std::string_view json);

		template <typename T>
		JSONWriter& Field(std::string_view name, const T& value) {
			return Key(name).Value(value);
		}

		const std::string& GetText() const { return mText; }
		std::string TakeText() { return std::move(mText); }
	private:
		struct Level {
			bool array = false;
			bool inlined = false;
			bool empty = true;
		};

		bool IsInlined() const { return mLevels.empty() ? mInlined : mLevels.back().inlined; }
		void BeginValue();
		void NewLine();
		void WriteString(std::string_view value);

		std::string mText;
		std::vector<Level> mLevels;
		bool mInlined = false;
		bool mAfterKey = false;
	};
}
