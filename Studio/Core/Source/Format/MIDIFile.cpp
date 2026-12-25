#include "Format/MIDIFile.h"

#include "Base/Text.h"
#include "Format/FormatShared.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace daw {
	namespace {
		class ByteReader {
		public:
			explicit ByteReader(std::string_view data) : mData(data) {}

			bool IsDone() const { return mPosition >= mData.size(); }
			u8 Peek() const { return IsDone() ? 0 : (u8)mData[mPosition]; }

			u8 Byte() {
				const u8 value = Peek();
				++mPosition;
				return value;
			}

			u32 Number(u32 bytes) {
				u32 value = 0;
				for (u32 i = 0; i < bytes; ++i)
					value = value << 8 | Byte();
				return value;
			}

			u32 Variable() {
				u32 value = 0;
				for (u32 i = 0; i < 4; ++i) {
					const u8 byte = Byte();
					value = value << 7 | (byte & 0x7F);
					if (!(byte & 0x80))
						break;
				}
				return value;
			}

			std::string_view Take(usize size) {
				const usize begin = std::min(mPosition, mData.size());
				mPosition += size;
				return mData.substr(begin, size);
			}
		private:
			std::string_view mData;
			usize mPosition = 0;
		};

		struct Sounding {
			bool on = false;
			u8 velocity = 0;
			u64 tick = 0;
		};
	}

	static f64 ReadTrack(ByteReader reader, f64 beatsPerTick, MIDIFile::Track& track, u32& tempo) {
		std::array<std::array<Sounding, 128>, 16> sounding{};
		u64 tick = 0;
		const auto finish = [&](Sounding& note, u32 pitch) {
			if (note.on)
				track.notes.push_back(format::CleanNote({{}, (f64)note.tick * beatsPerTick, (f64)(tick - note.tick) * beatsPerTick, (u8)pitch, note.velocity}));
			note.on = false;
		};
		u8 running = 0;
		bool ended = false;
		while (!ended && !reader.IsDone()) {
			const u32 passed = reader.Variable();
			if (reader.IsDone())
				break;
			tick += passed;
			const u8 status = reader.Peek() & 0x80 ? reader.Byte() : running;
			// some files go on with it after a text event
			if (status < 0xF0)
				running = status;
			const u8 channel = status & 0x0F;
			switch (status & 0xF0) {
			case 0x80:
			case 0x90: {
				const u8 pitch = reader.Byte() & 0x7F;
				const u8 velocity = reader.Byte() & 0x7F;
				Sounding& note = sounding[channel][pitch];
				finish(note, pitch);
				if ((status & 0xF0) == 0x90 && velocity > 0)
					note = {true, velocity, tick};
				break;
			}
			case 0xA0:
			case 0xB0:
			case 0xE0:
				reader.Take(2);
				break;
			case 0xC0:
			case 0xD0:
				reader.Take(1);
				break;
			default: {
				if (status == 0xFF) {
					const u8 type = reader.Byte();
					const std::string_view content = reader.Take(reader.Variable());
					if (type == 0x2F)
						ended = true;
					else if (type == 0x03 && track.name.empty())
						track.name = CleanText(Trim(content.substr(0, content.find('\0'))));
					else if (type == 0x51 && tempo == 0 && content.size() == 3)
						tempo = (u32)(u8)content[0] << 16 | (u32)(u8)content[1] << 8 | (u8)content[2];
				} else if (status == 0xF0 || status == 0xF7) {
					reader.Take(reader.Variable());
				} else {
					ended = true;
				}
				break;
			}
			}
		}
		for (std::array<Sounding, 128>& notes : sounding) {
			for (u32 pitch = 0; pitch < notes.size(); ++pitch)
				finish(notes[pitch], pitch);
		}
		clips::SortNotes(track.notes);
		return format::LimitTime((f64)tick * beatsPerTick);
	}

	Status ReadMIDIFile(std::string_view data, MIDIFile& out) {
		out = {};
		ByteReader reader(data);
		if (reader.Take(4) != "MThd")
			return Status::Error("Not a MIDI file");
		ByteReader header(reader.Take(reader.Number(4)));
		header.Number(2);
		header.Number(2);
		const u32 division = header.Number(2);
		f64 beatsPerTick = 0.0;
		if (division & 0x8000) {
			const i32 framesPerSecond = -(i32)(i8)(division >> 8);
			const f64 ticksPerSecond = (f64)framesPerSecond * (division & 0xFF);
			beatsPerTick = ticksPerSecond > 0.0 ? 2.0 / ticksPerSecond : 0.0;
		} else {
			beatsPerTick = division > 0 ? 1.0 / division : 0.0;
		}
		if (beatsPerTick == 0.0)
			return Status::Error("MIDI file has no time base");

		u32 tempo = 0;
		while (!reader.IsDone()) {
			const bool isTrack = reader.Take(4) == "MTrk";
			const std::string_view content = reader.Take(reader.Number(4));
			if (!isTrack)
				continue;
			MIDIFile::Track track;
			out.length = std::max(out.length, ReadTrack(ByteReader(content), beatsPerTick, track, tempo));
			if (!track.notes.empty())
				out.tracks.push_back(std::move(track));
		}
		if (tempo > 0)
			out.bpm = 60000000.0 / tempo;
		return {};
	}

	std::vector<Note> MergeTracks(const MIDIFile& file) {
		std::vector<Note> notes;
		for (const MIDIFile::Track& track : file.tracks)
			notes.insert(notes.end(), track.notes.begin(), track.notes.end());
		clips::SortNotes(notes);
		return notes;
	}

	static void AppendNumber(std::string& out, u32 value, u32 bytes) {
		for (u32 i = bytes; i-- > 0;)
			out += (char)(u8)(value >> (i * 8));
	}

	static void AppendVariable(std::string& out, u32 value) {
		for (u32 shift = 21; shift > 0; shift -= 7) {
			if (value >> shift)
				out += (char)(u8)(0x80 | (value >> shift & 0x7F));
		}
		out += (char)(u8)(value & 0x7F);
	}

	std::string WriteMIDIFile(const std::vector<Note>& notes, const std::string& name, f64 bpm) {
		constexpr u32 kTicksPerBeat = 960;
		struct Event {
			u32 tick;
			bool on;
			u8 pitch;
			u8 velocity;
		};
		std::vector<Event> events;
		for (const Note& note : notes) {
			const u32 start = (u32)std::llround(std::max(note.start, 0.0) * kTicksPerBeat);
			const u32 end = std::max((u32)std::llround(std::max(note.GetEnd(), 0.0) * kTicksPerBeat), start + 1);
			events.push_back({start, true, note.pitch, note.velocity});
			events.push_back({end, false, note.pitch, 0});
		}
		std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.tick != b.tick ? a.tick < b.tick : a.on < b.on; });

		std::string track;
		AppendVariable(track, 0);
		track += "\xFF\x03";
		AppendVariable(track, (u32)name.size());
		track += name;
		AppendVariable(track, 0);
		track += "\xFF\x51\x03";
		AppendNumber(track, (u32)std::llround(60000000.0 / std::max(bpm, 4.0)), 3);
		u32 tick = 0;
		for (const Event& event : events) {
			AppendVariable(track, event.tick - tick);
			tick = event.tick;
			track += (char)(u8)(event.on ? 0x90 : 0x80);
			track += (char)event.pitch;
			track += (char)event.velocity;
		}
		AppendVariable(track, 0);
		track += "\xFF\x2F";
		track += '\0';

		std::string file = "MThd";
		AppendNumber(file, 6, 4);
		AppendNumber(file, 0, 2);
		AppendNumber(file, 1, 2);
		AppendNumber(file, kTicksPerBeat, 2);
		file += "MTrk";
		AppendNumber(file, (u32)track.size(), 4);
		return file + track;
	}
}
