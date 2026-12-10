Exchanges for test_protocol.py: one JSON object per line, `{"c": <client message or raw string>}` sent
to the server, `{"s": <expected server message>}` expected back. `"<any>"` matches any value, an
object matches when its keys match (extra keys are allowed); responses are matched by id, the order
of answers to tools/call is free (they run in threads).

claude_code_session.jsonl holds the client messages of a real Claude Code 2.1.340 session
(recorded with tee on 2026-12-10 against rp30; tool use ids replaced): a `server/discover` probe
of the 2026-07-28 protocol first (answered -32601, the client goes on), then initialize with
2025-11-25, tools/call with `_meta` claudecode/toolUseId and progressToken, tools/list again after
list_changed. The other files follow the MCP specification and are written by hand.
