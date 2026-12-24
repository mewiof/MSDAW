#include "Host/PluginCatalog.h"

#include "Base/JSON.h"
#include "Base/Text.h"

#include <algorithm>
#include <set>

namespace daw {
	namespace {
		constexpr i64 kVersion = 1;

		void Write(JSONWriter& out, const ScannedFile& file) {
			out.BeginObject();
			out.Field("path", file.path);
			out.Field("size", file.stamp.size);
			out.Field("time", std::to_string(file.stamp.time));
			if (!file.error.empty())
				out.Field("error", file.error);
			out.Key("plugins").BeginArray();
			for (const PluginInfo& plugin : file.plugins) {
				out.BeginObject();
				out.Field("format", plugin.ref.format == PluginFormat::VST2 ? "VST2" : "VST3");
				out.Field("path", plugin.ref.path);
				out.Field("class", plugin.ref.classID);
				out.Field("name", plugin.ref.name);
				out.Field("instrument", plugin.ref.instrument);
				out.Field("vendor", plugin.vendor);
				out.Field("version", plugin.version);
				out.Field("category", plugin.category);
				out.EndObject();
			}
			out.EndArray();
			out.EndObject();
		}

		ScannedFile Read(const JSONValue& value) {
			ScannedFile file;
			file.path = value["path"].AsString();
			file.stamp.size = (u64)value["size"].AsInteger();
			file.stamp.time = std::strtoll(value["time"].AsString().c_str(), nullptr, 10);
			file.error = value["error"].AsString();
			for (const JSONValue& entry : value["plugins"].Items()) {
				PluginInfo& plugin = file.plugins.emplace_back();
				plugin.ref.format = entry["format"].AsString() == "VST2" ? PluginFormat::VST2 : PluginFormat::VST3;
				plugin.ref.path = entry["path"].AsString();
				plugin.ref.classID = entry["class"].AsString();
				plugin.ref.name = entry["name"].AsString();
				plugin.ref.instrument = entry["instrument"].AsBool();
				plugin.vendor = entry["vendor"].AsString();
				plugin.version = entry["version"].AsString();
				plugin.category = entry["category"].AsString();
			}
			return file;
		}
	}

	std::string WriteScannedFile(const ScannedFile& file) {
		JSONWriter out;
		Write(out, file);
		return out.TakeText();
	}

	Status ReadScannedFile(std::string_view text, ScannedFile& out) {
		JSONValue value;
		const Status status = JSONValue::Parse(text, value);
		if (status)
			out = Read(value);
		return status;
	}

	Status PluginCatalog::Load(const std::filesystem::path& path) {
		std::string text;
		if (const Status status = ReadFile(path, text); !status)
			return status;
		JSONValue value;
		if (const Status status = JSONValue::Parse(text, value); !status)
			return status;
		if (value["version"].AsInteger() != kVersion)
			return Status::Error("another version");
		mFiles.clear();
		for (const JSONValue& entry : value["files"].Items())
			mFiles.push_back(Read(entry));
		Rebuild();
		return {};
	}

	Status PluginCatalog::Save(const std::filesystem::path& path) const {
		JSONWriter out;
		out.BeginObject();
		out.Field("version", kVersion);
		out.Key("files").BeginArray();
		for (const ScannedFile& file : mFiles)
			Write(out, file);
		out.EndArray();
		out.EndObject();
		return WriteFileAtomic(path, out.GetText());
	}

	const ScannedFile* PluginCatalog::Find(std::string_view path) const {
		const std::string key = MakePathKey(path);
		const auto found = std::lower_bound(mFiles.begin(), mFiles.end(), key, [](const ScannedFile& file, const std::string& wanted) { return MakePathKey(file.path) < wanted; });
		return found != mFiles.end() && MakePathKey(found->path) == key ? &*found : nullptr;
	}

	void PluginCatalog::Merge(std::vector<ScannedFile> files) {
		if (files.empty())
			return;
		for (ScannedFile& file : files) {
			if (const ScannedFile* known = Find(file.path))
				mFiles[(usize)(known - mFiles.data())] = std::move(file);
			else {
				const std::string key = MakePathKey(file.path);
				mFiles.insert(std::upper_bound(mFiles.begin(), mFiles.end(), key, [](const std::string& wanted, const ScannedFile& entry) { return wanted < MakePathKey(entry.path); }), std::move(file));
			}
		}
		Rebuild();
	}

	void PluginCatalog::Keep(const std::vector<std::string>& paths) {
		std::set<std::string> keys;
		for (const std::string& path : paths)
			keys.insert(MakePathKey(path));
		if (std::erase_if(mFiles, [&](const ScannedFile& file) { return !keys.contains(MakePathKey(file.path)); }) > 0)
			Rebuild();
	}

	void PluginCatalog::Rebuild() {
		std::stable_sort(mFiles.begin(), mFiles.end(), [](const ScannedFile& a, const ScannedFile& b) { return MakePathKey(a.path) < MakePathKey(b.path); });
		mPlugins.clear();
		for (const ScannedFile& file : mFiles)
			mPlugins.insert(mPlugins.end(), file.plugins.begin(), file.plugins.end());
		std::stable_sort(mPlugins.begin(), mPlugins.end(), [](const PluginInfo& a, const PluginInfo& b) { return Lower(a.ref.name) < Lower(b.ref.name); });
		++mRevision;
	}

	std::optional<PluginRef> PluginCatalog::Locate(const PluginRef& ref) const {
		const PluginInfo* best = nullptr;
		const auto getName = [](const PluginRef& plugin) { return Lower(PathText(TextPath(plugin.path).stem())); };
		const std::string name = getName(ref);
		for (const PluginInfo& plugin : mPlugins) {
			if (plugin.ref.format != ref.format)
				continue;
			const bool sameFile = getName(plugin.ref) == name;
			const bool same = ref.format == PluginFormat::VST3 && !ref.classID.empty() ? EqualsNoCase(plugin.ref.classID, ref.classID) : sameFile && (ref.classID.empty() || EqualsNoCase(plugin.ref.classID, ref.classID));
			if (same && (!best || sameFile))
				best = &plugin;
		}
		return best ? std::optional(best->ref) : std::nullopt;
	}
}
