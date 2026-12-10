Exchanges for test_protocol.py: one JSON object per line, `{"c": <client message or raw string>}` sent
to the server, `{"s": <expected server message>}` expected back. `"<any>"` matches any value, an
object matches when its keys match (extra keys are allowed); responses are matched by id, the order
of answers to tools/call is free (they run in threads).

The client side follows the messages of Claude Code (clientInfo claude-code, protocol 2025-06-18)
and of a 2025-03-26 client as the MCP specification shows them; they are written by hand from the
specification until real sessions are recorded (32.8).
