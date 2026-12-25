#include "Base/JSON.h"

#include "Base/Text.h"

#include <charconv>
#include <cmath>

namespace daw {
	static const JSONValue& NullValue() {
		static const JSONValue value;
		return value;
	}

	i64 JSONValue::AsInteger(i64 fallback) const {
		if (mKind != Kind::Number || !(std::abs(mNumber) <= 9007199254740992.0))
			return fallback;
		return (i64)std::llround(mNumber);
	}

	const JSONValue& JSONValue::operator[](std::string_view name) const {
		for (const Member& member : mMembers) {
			if (member.first == name)
				return member.second;
		}
		return NullValue();
	}

	const JSONValue& JSONValue::At(usize index) const {
		return index < mItems.size() ? mItems[index] : NullValue();
	}

	class JSONParser {
	public:
		explicit JSONParser(std::string_view text) : mText(text) {}

		Status Run(JSONValue& out) {
			if (!ParseValue(out, 0))
				return Fail();
			SkipSpace();
			if (mPosition != mText.size()) {
				mReason = "unexpected text after the end";
				return Fail();
			}
			return {};
		}
	private:
		static constexpr u32 kMaxDepth = 256;

		Status Fail() const {
			usize line = 1;
			for (usize i = 0; i < mPosition && i < mText.size(); ++i)
				line += mText[i] == '\n';
			return Status::Error("line " + std::to_string(line) + ": " + mReason);
		}

		bool Error(const char* reason) {
			mReason = reason;
			return false;
		}

		void SkipSpace() {
			while (mPosition < mText.size() && (mText[mPosition] == ' ' || mText[mPosition] == '\t' || mText[mPosition] == '\r' || mText[mPosition] == '\n'))
				++mPosition;
		}

		bool Take(char c) {
			SkipSpace();
			if (mPosition >= mText.size() || mText[mPosition] != c)
				return false;
			++mPosition;
			return true;
		}

		bool TakeWord(std::string_view word) {
			if (mText.substr(mPosition, word.size()) != word)
				return false;
			mPosition += word.size();
			return true;
		}

		bool ParseValue(JSONValue& out, u32 depth) {
			if (depth > kMaxDepth)
				return Error("nested too deep");
			SkipSpace();
			if (mPosition >= mText.size())
				return Error("unexpected end");
			const char c = mText[mPosition];
			if (c == '{')
				return ParseObject(out, depth);
			if (c == '[')
				return ParseArray(out, depth);
			if (c == '"') {
				out.mKind = JSONValue::Kind::String;
				return ParseString(out.mString);
			}
			if (TakeWord("true") || TakeWord("false")) {
				out.mKind = JSONValue::Kind::Bool;
				out.mNumber = c == 't' ? 1.0 : 0.0;
				return true;
			}
			if (TakeWord("null"))
				return true;
			out.mKind = JSONValue::Kind::Number;
			const char* begin = mText.data() + mPosition;
			const char* end = mText.data() + mText.size();
			const std::from_chars_result result = std::from_chars(begin, end, out.mNumber);
			if (result.ec == std::errc::invalid_argument || result.ptr == begin)
				return Error("unexpected character");
			if (result.ec == std::errc::result_out_of_range || !std::isfinite(out.mNumber))
				return Error("number out of range");
			mPosition += (usize)(result.ptr - begin);
			return true;
		}

		bool ParseObject(JSONValue& out, u32 depth) {
			out.mKind = JSONValue::Kind::Object;
			++mPosition;
			if (Take('}'))
				return true;
			do {
				SkipSpace();
				JSONValue::Member& member = out.mMembers.emplace_back();
				if (mPosition >= mText.size() || mText[mPosition] != '"')
					return Error("expected a name");
				if (!ParseString(member.first))
					return false;
				if (!Take(':'))
					return Error("expected ':'");
				if (!ParseValue(member.second, depth + 1))
					return false;
			} while (Take(','));
			return Take('}') || Error("expected ',' or '}'");
		}

		bool ParseArray(JSONValue& out, u32 depth) {
			out.mKind = JSONValue::Kind::Array;
			++mPosition;
			if (Take(']'))
				return true;
			do {
				if (!ParseValue(out.mItems.emplace_back(), depth + 1))
					return false;
			} while (Take(','));
			return Take(']') || Error("expected ',' or ']'");
		}

		bool ParseHex(u32& out) {
			if (mPosition + 4 > mText.size())
				return Error("bad \\u escape");
			const char* begin = mText.data() + mPosition;
			const std::from_chars_result result = std::from_chars(begin, begin + 4, out, 16);
			if (result.ptr != begin + 4)
				return Error("bad \\u escape");
			mPosition += 4;
			return true;
		}

		bool ParseString(std::string& out) {
			++mPosition;
			while (mPosition < mText.size()) {
				const usize run = mText.find_first_of("\"\\", mPosition);
				if (run == std::string_view::npos)
					break;
				out.append(mText.substr(mPosition, run - mPosition));
				mPosition = run + 1;
				if (mText[run] == '"')
					return true;
				if (mPosition >= mText.size())
					break;
				const char escape = mText[mPosition++];
				switch (escape) {
				case '"':
				case '\\':
				case '/':
					out += escape;
					break;
				case 'b':
					out += '\b';
					break;
				case 'f':
					out += '\f';
					break;
				case 'n':
					out += '\n';
					break;
				case 'r':
					out += '\r';
					break;
				case 't':
					out += '\t';
					break;
				case 'u': {
					u32 code = 0;
					if (!ParseHex(code))
						return false;
					const usize next = mPosition;
					u32 low = 0;
					if (code >= 0xD800 && code < 0xDC00 && mText.substr(mPosition, 2) == "\\u") {
						mPosition += 2;
						if (!ParseHex(low))
							return false;
					}
					if (low >= 0xDC00 && low < 0xE000)
						code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
					else
						mPosition = next;
					AppendUTF8(out, code >= 0xD800 && code < 0xE000 ? 0xFFFD : code);
					break;
				}
				default:
					return Error("bad escape");
				}
			}
			return Error("unterminated string");
		}

		std::string_view mText;
		usize mPosition = 0;
		const char* mReason = "";
	};

	Status JSONValue::Parse(std::string_view text, JSONValue& out) {
		out = {};
		return JSONParser(text).Run(out);
	}

	void JSONWriter::NewLine() {
		mText += '\n';
		mText.append(mLevels.size(), '\t');
	}

	void JSONWriter::BeginValue() {
		if (mAfterKey) {
			mAfterKey = false;
			return;
		}
		if (mLevels.empty())
			return;
		Level& level = mLevels.back();
		if (!level.empty)
			mText += level.inlined ? ", " : ",";
		if (!level.inlined)
			NewLine();
		level.empty = false;
	}

	JSONWriter& JSONWriter::BeginObject() {
		BeginValue();
		mText += '{';
		mLevels.push_back({false, IsInlined(), true});
		return *this;
	}

	JSONWriter& JSONWriter::EndObject() {
		const Level level = mLevels.back();
		mLevels.pop_back();
		if (!level.empty && !level.inlined)
			NewLine();
		mText += '}';
		return *this;
	}

	JSONWriter& JSONWriter::BeginArray(bool inlined) {
		BeginValue();
		mText += '[';
		mLevels.push_back({true, inlined || IsInlined(), true});
		return *this;
	}

	JSONWriter& JSONWriter::EndArray() {
		const Level level = mLevels.back();
		mLevels.pop_back();
		if (!level.empty && !level.inlined)
			NewLine();
		mText += ']';
		return *this;
	}

	JSONWriter& JSONWriter::Key(std::string_view name) {
		BeginValue();
		WriteString(name);
		mText += ": ";
		mAfterKey = true;
		return *this;
	}

	JSONWriter& JSONWriter::Value(bool value) {
		BeginValue();
		mText += value ? "true" : "false";
		return *this;
	}

	template <typename T>
	static void AppendNumber(std::string& text, T value) {
		char buffer[64];
		const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
		text.append(buffer, result.ptr);
	}

	JSONWriter& JSONWriter::Value(f64 value) {
		BeginValue();
		AppendNumber(mText, std::isfinite(value) ? value : 0.0);
		return *this;
	}

	JSONWriter& JSONWriter::Value(f32 value) {
		BeginValue();
		AppendNumber(mText, std::isfinite(value) ? value : 0.0f);
		return *this;
	}

	JSONWriter& JSONWriter::Value(i64 value) {
		BeginValue();
		AppendNumber(mText, value);
		return *this;
	}

	JSONWriter& JSONWriter::Value(std::string_view value) {
		BeginValue();
		WriteString(value);
		return *this;
	}

	JSONWriter& JSONWriter::Raw(std::string_view json) {
		BeginValue();
		mText += json;
		return *this;
	}

	void JSONWriter::WriteString(std::string_view value) {
		mText += '"';
		usize begin = 0;
		for (usize i = 0; i < value.size(); ++i) {
			const u8 c = (u8)value[i];
			if (c >= 0x20 && c != '"' && c != '\\')
				continue;
			mText.append(value.substr(begin, i - begin));
			begin = i + 1;
			switch (c) {
			case '"':
				mText += "\\\"";
				break;
			case '\\':
				mText += "\\\\";
				break;
			case '\n':
				mText += "\\n";
				break;
			case '\r':
				mText += "\\r";
				break;
			case '\t':
				mText += "\\t";
				break;
			default: {
				static constexpr char kHex[] = "0123456789abcdef";
				mText += "\\u00";
				mText += kHex[c >> 4];
				mText += kHex[c & 15];
				break;
			}
			}
		}
		mText.append(value.substr(begin));
		mText += '"';
	}
}
