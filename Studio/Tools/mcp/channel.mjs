import net from "node:net";

export const PORT = Number(process.env.MSDAW_PORT ?? 8420);

export class Channel {
	#socket = null;
	#opening = null;
	#pending = "";
	#waiting = new Map();
	#next = 1;

	onClose = () => {};

	get isOpen() {
		return this.#socket !== null;
	}

	open(port = PORT) {
		this.#opening ??= this.#connect(port).finally(() => (this.#opening = null));
		return this.#opening;
	}

	#connect(port) {
		if (this.#socket)
			return Promise.resolve();
		return new Promise((resolve, reject) => {
			const socket = net.createConnection({ host: "127.0.0.1", port });
			socket.setNoDelay(true);
			socket.setEncoding("utf8");
			socket.once("error", reject);
			socket.once("connect", () => {
				socket.removeListener("error", reject);
				this.#socket = socket;
				socket.on("data", (text) => this.#read(text));
				socket.on("error", () => {});
				socket.on("close", () => this.#drop());
				resolve();
			});
		});
	}

	close() {
		this.#socket?.end();
	}

	ask(method, params = {}) {
		if (!this.#socket)
			return Promise.reject(new Error("MSDAW isn't connected"));
		const id = this.#next++;
		return new Promise((resolve, reject) => {
			this.#waiting.set(id, { resolve, reject });
			this.#socket.write(JSON.stringify({ jsonrpc: "2.0", id, method, params }) + "\n");
		});
	}

	#read(text) {
		this.#pending += text;
		for (let end = this.#pending.indexOf("\n"); end >= 0; end = this.#pending.indexOf("\n")) {
			const answer = JSON.parse(this.#pending.slice(0, end));
			this.#pending = this.#pending.slice(end + 1);
			const waiting = this.#waiting.get(answer.id);
			this.#waiting.delete(answer.id);
			if (answer.error)
				waiting?.reject(new Error(answer.error.message));
			else
				waiting?.resolve(answer.result);
		}
	}

	#drop() {
		this.#socket = null;
		this.#pending = "";
		for (const { reject } of this.#waiting.values())
			reject(new Error("MSDAW was closed"));
		this.#waiting.clear();
		this.onClose();
	}
}
