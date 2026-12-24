import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { Channel } from "./channel.mjs";

const channel = new Channel();
const used = new Set();

async function ask(method, params) {
	used.add(method);
	return channel.ask(method, params);
}

async function fails(method, params, pattern) {
	used.add(method);
	await assert.rejects(channel.ask(method, params), pattern);
}

async function until(what, isThere, seconds = 60) {
	for (const end = Date.now() + seconds * 1000; Date.now() < end; await new Promise((resolve) => setTimeout(resolve, 50))) {
		if (await isThere())
			return;
	}
	throw new Error(`${what} took longer than ${seconds} seconds`);
}

function writeTone(file) {
	const rate = 48000;
	const data = Buffer.alloc(rate * 2);
	for (let i = 0; i < rate; ++i)
		data.writeInt16LE(Math.round(Math.sin((i / rate) * 440 * 2 * Math.PI) * 16000), i * 2);
	const header = Buffer.alloc(44);
	header.write("RIFF", 0);
	header.writeUInt32LE(36 + data.length, 4);
	header.write("WAVEfmt ", 8);
	header.writeUInt32LE(16, 16);
	header.writeUInt16LE(1, 20);
	header.writeUInt16LE(1, 22);
	header.writeUInt32LE(rate, 24);
	header.writeUInt32LE(rate * 2, 28);
	header.writeUInt16LE(2, 32);
	header.writeUInt16LE(16, 34);
	header.write("data", 36);
	header.writeUInt32LE(data.length, 40);
	fs.writeFileSync(file, Buffer.concat([header, data]));
}

const canOpen = () => channel.open().then(() => true, () => false);
const folder = fs.mkdtempSync(path.join(os.tmpdir(), "msdaw-smoke-"));
const home = path.join(folder, "Home", "MSDAW");
let app;

async function startApp(program) {
	assert.equal(await canOpen(), false, "MSDAW is running. Close it");
	fs.mkdirSync(home, { recursive: true });
	fs.writeFileSync(path.join(home, "Settings.ini"), "[Audio]\ndevice = None\n");
	const data = path.dirname(home);
	const env = { ...process.env, APPDATA: data, LOCALAPPDATA: data, XDG_CONFIG_HOME: data };
	app = { child: spawn(path.resolve(program), ["--control", "--log-file"], { env, stdio: "ignore" }) };
	app.end = new Promise((resolve) => {
		app.child.on("error", (error) => resolve((app.code = error.message)));
		app.child.on("exit", (code, signal) => resolve((app.code = signal ?? code)));
	});
	await until("the start", async () => {
		assert.equal(app.code, undefined, `the app ended with ${app.code}`);
		return canOpen();
	});
}

function showLog() {
	const log = path.join(home, "Logs", "Engine.log");
	if (fs.existsSync(log))
		console.error(fs.readFileSync(log, "utf8").split("\n").slice(-60).join("\n"));
}

setTimeout(() => {
	showLog();
	app?.child.kill("SIGKILL");
	console.error("no answer for 3 minutes");
	process.exit(1);
}, 180000).unref();

try {
	if (process.argv.includes("--start"))
		await startApp(process.argv[process.argv.indexOf("--start") + 1]);
	else
		await channel.open();
	await ask("project.new");
	const methods = await ask("rpc.methods");

	assert.equal((await ask("app.info")).app, "MSDAW");
	const commands = await ask("app.commands");
	assert.ok(commands.some((command) => command.id === "undo" && command.enabled === false));
	await fails("app.run", { command: "undo" }, /can't be used/);
	await ask("app.run", { command: "toggle-metronome" });
	await ask("app.run", { command: "toggle-metronome" });

	const { track } = await ask("track.add", { name: "Smoke" });
	await ask("track.set", { track, volumeDb: -6, pan: 0.25, color: "#4080C0" });
	const { clip } = await ask("clip.addNotes", { track, start: 0, length: 4, notes: [{ start: 0, length: 1, pitch: 48 }, { start: 1, length: 1, pitch: 55 }] });
	await ask("clip.setNotes", { clip, notes: [{ start: 0.5, length: 1, pitch: 50, velocity: 80 }] });
	await ask("clip.set", { clip, start: 4, name: "Notes" });
	assert.equal((await ask("clip.get", { clip })).content[0].pitch, 50);
	const tone = path.join(folder, "Tone.wav");
	writeTone(tone);
	const { clip: sound } = await ask("clip.addFile", { track: "Smoke", start: 0, path: tone });
	await ask("clip.set", { clip: sound, gainDb: -3, fadeOut: 0.5 });
	await ask("clip.remove", { clip });
	await ask("project.undo");
	await ask("project.redo");

	assert.ok((await ask("device.types")).some((type) => type.type === "EQEight"));
	const { device } = await ask("device.add", { owner: track, type: "BitCrusher" });
	await ask("device.set", { device, values: { Bits: 6, "Drive dB": "3 dB" } });
	assert.equal((await ask("device.get", { device, filter: "bits" })).parameters[0].value, 6);
	const plugins = await ask("plugin.list");
	await fails("device.saveState", { device, path: path.join(folder, "State.bin") }, /not a plugin/);
	await fails("device.loadState", { device, path: path.join(folder, "State.bin") }, /not a plugin/);
	if (process.argv.includes("--plugins") && plugins.length) {
		const { device: plugin } = await ask("device.add", { owner: track, plugin: plugins[0].path });
		await until("a plugin", async () => (await ask("device.get", { device: plugin, filter: "?" })).state !== "loading");
		assert.equal((await ask("device.get", { device: plugin, filter: "?" })).state, "running");
		await ask("device.saveState", { device: plugin, path: path.join(folder, "State.bin") });
		await ask("device.loadState", { device: plugin, path: path.join(folder, "State.bin") });
		await ask("device.remove", { device: plugin });
	}
	await ask("automation.set", { owner: track, parameter: "Volume", points: [{ beat: 0, value: -20 }, { beat: 2, value: 0 }] });
	assert.equal((await ask("automation.get", { owner: track, parameter: "Volume" })).points.length, 2);

	await ask("transport.tempo", { bpm: 140, numerator: 4, denominator: 4 });
	await ask("transport.loop", { start: 0, end: 4 });
	await ask("transport.seek", { beat: 1 });
	await ask("transport.play", { beat: 0 });
	await until("playing", async () => (await ask("app.info")).beat > 0.1, 5);
	await ask("transport.pause");
	await ask("transport.stop");
	assert.equal((await ask("app.info")).playing, false);

	const file = path.join(folder, "Smoke.msdaw");
	await ask("project.save", { path: file });
	const song = path.join(folder, "Smoke.wav");
	await ask("export.start", { path: song, end: 2, bits: 16 });
	await until("the export", async () => !(await ask("export.status")).running);
	const result = await ask("export.status");
	assert.ok(result.ok, result.error);
	assert.ok(result.peak > 0.01);
	assert.ok(fs.statSync(song).size > 44);
	await ask("track.render", { track, start: 0, end: 2 });
	await until("the render", async () => !(await ask("export.status")).running);
	assert.equal((await ask("project.get")).tracks.length, 2);
	await ask("track.remove", { track: (await ask("export.status")).track });
	await ask("device.remove", { device });
	await fails("project.open", { path: file }, /unsaved/);
	await ask("project.open", { path: file, discard: true });
	assert.equal((await ask("project.get")).tracks[0].name, "Smoke");
	await ask("project.new", { discard: true });

	const missed = methods.map((method) => method.name).filter((name) => !used.has(name));
	assert.deepEqual(missed, [], "methods nobody tried");
	console.log(`${used.size} methods work`);

	if (app) {
		channel.ask("app.run", { command: "exit" }).catch(() => {});
		await until("the exit", () => app.code !== undefined);
		assert.equal(app.code, 0, "exit code of the app");
	}
} catch (error) {
	showLog();
	throw error;
} finally {
	channel.close();
	if (app && app.code === undefined) {
		app.child.kill("SIGKILL");
		await app.end;
	}
	fs.rmSync(folder, { recursive: true, force: true, maxRetries: 10 });
}
