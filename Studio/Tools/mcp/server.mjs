import readline from "node:readline";
import { Channel, PORT } from "./channel.mjs";

const RETRY_MS = 2000;
const STATUS = "msdaw_status";
const HOW_TO_START = `MSDAW isn't running on port ${PORT}. Start it with --control (or turn on "Let other apps on this computer control MSDAW" in the settings).`;

const channel = new Channel();
const methods = new Map();

function send(message) {
	process.stdout.write(JSON.stringify({ jsonrpc: "2.0", ...message }) + "\n");
}

function describeArgument({ type, description, fields }) {
	const schema = {};
	if (type)
		schema.type = type;
	if (description)
		schema.description = description;
	if (fields)
		schema.items = describeObject(fields);
	return schema;
}

function describeObject(fields) {
	return {
		type: "object",
		properties: Object.fromEntries(fields.map((field) => [field.name, describeArgument(field)])),
		required: fields.filter((field) => field.required).map((field) => field.name),
	};
}

function describeTool(method) {
	const name = method.name.replaceAll(".", "_");
	methods.set(name, method.name);
	return {
		name,
		description: method.description,
		inputSchema: describeObject(method.arguments),
	};
}

async function connect() {
	if (channel.isOpen)
		return true;
	try {
		await channel.open();
		return true;
	} catch {
		return false;
	}
}

async function wait() {
	if (!(await connect())) {
		setTimeout(wait, RETRY_MS).unref();
		return;
	}
	send({ method: "notifications/tools/list_changed" });
}
channel.onClose = wait;

async function listTools() {
	if (!(await connect()))
		return [{ name: STATUS, description: HOW_TO_START, inputSchema: { type: "object", properties: {} } }];
	return (await channel.ask("rpc.methods")).map(describeTool);
}

async function callTool({ name, arguments: params }) {
	const say = (text, isError = false) => ({ content: [{ type: "text", text }], isError });
	if (!(await connect()))
		return say(HOW_TO_START, true);
	if (name === STATUS)
		return say("MSDAW is running. List the tools again");
	if (!methods.has(name))
		await listTools();
	if (!methods.has(name))
		return say(`no tool "${name}"`, true);
	try {
		return say(JSON.stringify(await channel.ask(methods.get(name), params ?? {}), null, "\t"));
	} catch (error) {
		return say(error.message, true);
	}
}

const handlers = {
	initialize: ({ protocolVersion }) => ({
		protocolVersion: protocolVersion ?? "2025-06-18",
		capabilities: { tools: { listChanged: true } },
		serverInfo: { name: "msdaw", version: "1.0.0" },
		instructions: "Times are in beats (from 0). Call project_get for the numbers of tracks/clips/devices. Undo changes with project_undo. Plugins load in the background (see app_info).",
	}),
	ping: () => ({}),
	"tools/list": async () => ({ tools: await listTools() }),
	"tools/call": callTool,
};

readline.createInterface({ input: process.stdin }).on("line", async (line) => {
	if (!line.trim())
		return;
	let message;
	try {
		message = JSON.parse(line);
	} catch {
		send({ id: null, error: { code: -32700, message: "invalid JSON" } });
		return;
	}
	const { id, method, params } = message;
	if (id === undefined) {
		if (method === "notifications/initialized" && !channel.isOpen)
			wait();
		return;
	}
	if (!handlers[method]) {
		send({ id, error: { code: -32601, message: `no method "${method}"` } });
		return;
	}
	try {
		send({ id, result: await handlers[method](params ?? {}) });
	} catch (error) {
		send({ id, error: { code: -32603, message: error.message } });
	}
}).on("close", () => process.exit(0));
