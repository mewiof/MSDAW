# Control channel + MCP server

Lets scripts/assistants control a running MSDAW (build a song, set parameters, draw automation, render). Changes show up in the app + can be undone.

## Turn it on

- Settings -> App -> "Let other apps on this computer control MSDAW"
- Or start `MSDAW.exe --control` (Linux: `MSDAW.x86_64 --control`)

It listens on `127.0.0.1:8420` (not reachable from other computers).

## Assistants

[server.mjs](server.mjs) speaks MCP over stdio. Needs Node 20+:

```json
{
	"mcpServers": {
		"msdaw": { "command": "node", "args": ["<repo>/Studio/Tools/mcp/server.mjs"] }
	}
}
```

It can start before the app. Tools = methods of the app (`track.add` -> `track_add`).

## Scripts

JSON-RPC 2.0, 1 message per line:

```
{"jsonrpc": "2.0", "id": 1, "method": "track.add", "params": {"name": "Bass"}}
{"jsonrpc": "2.0", "id": 1, "result": {"track": 12}}
```

`rpc.methods` lists methods with arguments. [channel.mjs](channel.mjs) is a small client for Node.

- Times are in beats from 0. Notes are relative to the start of the clip's content
- Tracks/clips/devices are identified by the numbers in `project.get` (tracks also by name)
- `project.new`/`project.open` fail while there are unsaved changes (unless `discard` is true)
- Plugins load in the background (`loading` in `app.info`)
- `export.start`/`track.render` return immediately. Check `export.status`

## Smoke test

- `node smoke.mjs` calls all methods of a running app + does a render. Starts a new project (stops if the open one has unsaved changes). `--plugins` also tries a plugin
- `node smoke.mjs --start <exe>` also starts the app (scratch settings, no sound) -> closes it -> checks the exit code

New method = 1 row + 1 function in [ControlCommands.cpp](../../Core/Source/Control/ControlCommands.cpp). Clients find it automatically.
