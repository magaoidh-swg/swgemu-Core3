# Lua API reference generator

`MMOCoreORB/utils/lua_api_reference/` (details: its `README.md`).

Walks the C++ bindings and `@lua` IDL classes and writes JSON and Markdown to
`bin/doc/lua-api/` (`/core3/bin/doc/lua-api/` in the image). The image build runs it
with `--check` and fails if a `Register[]` table or `registerFunction` call cannot be
parsed. Output is not committed.

Read it before writing Lua: it lists every function scripts can call, which is how
to find out whether a feature needs C++ at all.
