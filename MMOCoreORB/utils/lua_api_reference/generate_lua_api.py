#!/usr/bin/env python3
"""Generate a Lua API reference from Core3 C++ bindings and @lua IDL classes.

The script uses only the Python 3 standard library. It walks source (not a
fixed file list), writes JSON and Markdown, and exits non-zero when a
Register[] table or a registerFunction call cannot be parsed.

Generated files are meant for the server image at /core3/bin/doc/lua-api/.
Do not commit that directory.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path


PUSH_TYPES = {
    "lua_pushnil": "nil",
    "lua_pushinteger": "integer",
    "lua_pushunsigned": "integer",
    "lua_pushnumber": "number",
    "lua_pushboolean": "boolean",
    "lua_pushstring": "string",
    "lua_pushlstring": "string",
    "lua_pushlightuserdata": "userdata",
    "lua_pushcfunction": "function",
    "lua_pushvalue": "value",
    "lua_newtable": "table",
}

READ_TYPES = {
    "lua_tointeger": "integer",
    "lua_tointegerx": "integer",
    "lua_tounsigned": "integer",
    "lua_tonumber": "number",
    "lua_tonumberx": "number",
    "lua_tostring": "string",
    "lua_tolstring": "string",
    "lua_toboolean": "boolean",
    "lua_touserdata": "userdata",
}


def _fill_span(out, text, start, end):
    for k in range(start, min(end, len(text))):
        if text[k] != "\n":
            out[k] = " "


def mask_comments(text: str) -> str:
    """Replace comments with spaces. String literals are kept so names can be read."""
    out = list(text)
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if c == "/" and nxt == "/":
            j = text.find("\n", i)
            if j < 0:
                j = n
            _fill_span(out, text, i, j)
            i = j
            continue
        if c == "/" and nxt == "*":
            j = text.find("*/", i + 2)
            end = n if j < 0 else j + 2
            _fill_span(out, text, i, end)
            i = end
            continue
        if c == '"':
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == '"':
                    i += 1
                    break
                if text[i] == "\n":
                    break
                i += 1
            continue
        i += 1
    return "".join(out)


def mask_literals(text: str) -> str:
    """Replace string and character literals with spaces, preserving offsets."""
    out = list(text)
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == '"' or text[j] == "\n":
                    if text[j] == '"':
                        j += 1
                    break
                j += 1
            _fill_span(out, text, i, j)
            i = j
            continue
        if c == "'":
            j = i + 1
            while j < n and text[j] not in ("'", "\n"):
                j += 2 if text[j] == "\\" else 1
            if j < n and text[j] == "'":
                j += 1
            _fill_span(out, text, i, j)
            i = j
            continue
        i += 1
    return "".join(out)


def line_of(text: str, pos: int) -> int:
    return text.count("\n", 0, pos) + 1


def match_brace(text: str, open_at: int):
    """Match a brace, ignoring braces inside strings and comments."""
    if open_at < 0 or open_at >= len(text) or text[open_at] != "{":
        return None
    depth = 0
    i = open_at
    n = len(text)
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if c == "/" and nxt == "/":
            j = text.find("\n", i)
            i = n if j < 0 else j
            continue
        if c == "/" and nxt == "*":
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        if c == '"':
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == '"':
                    i += 1
                    break
                if text[i] == "\n":
                    break
                i += 1
            continue
        if c == "'":
            i += 1
            while i < n and text[i] not in ("'", "\n"):
                i += 2 if text[i] == "\\" else 1
            if i < n and text[i] == "'":
                i += 1
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return None


def phrase_from_name(name: str) -> str:
    spaced = re.sub(r"(?<!^)(?=[A-Z])", " ", name).replace("_", " ")
    if spaced.startswith("Lua "):
        spaced = spaced[4:]
    spaced = re.sub(r"\s+", " ", spaced).strip()
    if not spaced:
        return name
    return spaced[0].upper() + spaced[1:]


def comment_before(original: str, pos: int):
    line_start = original.rfind("\n", 0, pos)
    if line_start < 0:
        return None
    prev_end = line_start
    prev_start = original.rfind("\n", 0, prev_end) + 1
    prev = original[prev_start:prev_end].strip()
    if prev.startswith("//"):
        text = prev[2:].strip()
        if len(text.split()) >= 3 and not text.startswith("---"):
            return text
    return None


def _scope_for(line: int, init_span):
    if init_span and init_span[0] <= line <= init_span[1]:
        return "screenplay"
    return "other"


def repo_root_from_src(src: Path) -> Path:
    src = src.resolve()
    if src.name == "src" and src.parent.name == "MMOCoreORB":
        return src.parent.parent
    return src.parent


def rel_to_root(path: Path, root: Path) -> str:
    try:
        return path.resolve().relative_to(root).as_posix()
    except ValueError:
        return path.as_posix()


def parse_register_tables(original: str, blank: str, rel: str, errors: list):
    classes = []
    assign_re = re.compile(r"Register\s*\[\s*\]\s*=")
    header_re = re.compile(
        r"Luna\s*<\s*(\w+)\s*>\s*::\s*RegType\s+(\w+)\s*::\s*Register\s*\[\s*\]\s*=\s*\{"
    )
    entry_re = re.compile(
        r'\{\s*"([^"]+)"\s*,\s*&\s*(\w+)\s*::\s*(\w+)\s*\}',
        re.S,
    )
    term_re = re.compile(
        r"\{\s*(?:0|NULL|nullptr)\s*,\s*(?:0|NULL|nullptr)\s*\}|\{\s*(?:0|NULL|nullptr)\s*\}"
    )
    for match in assign_re.finditer(blank):
        header_start = max(0, match.start() - 240)
        brace = blank.find("{", match.end() - 1, match.end() + 80)
        header = header_re.search(blank, header_start, (brace + 1) if brace >= 0 else match.end() + 80)
        if header is None or brace < 0 or header.end() - 1 != brace:
            errors.append(
                {
                    "kind": "register_table",
                    "file": rel,
                    "line": line_of(original, match.start()),
                    "detail": "Register[] assignment is not a Luna<T>::RegType table",
                }
            )
            continue
        open_at = header.end() - 1
        close_at = match_brace(blank, open_at)
        if close_at is None:
            errors.append(
                {
                    "kind": "register_table",
                    "file": rel,
                    "line": line_of(original, open_at),
                    "detail": "Register[] initializer is missing its closing brace",
                }
            )
            continue
        body = blank[open_at + 1 : close_at]
        entries = []
        consumed = body
        for entry in entry_re.finditer(body):
            entries.append(
                {
                    "lua_name": entry.group(1),
                    "cpp_class": entry.group(2),
                    "cpp_method": entry.group(3),
                    "line": line_of(original, open_at + 1 + entry.start()),
                }
            )
            consumed = consumed[: entry.start()] + (" " * (entry.end() - entry.start())) + consumed[entry.end() :]
        consumed = term_re.sub(lambda m: " " * (m.end() - m.start()), consumed)
        consumed = re.sub(r"(?m)^\s*#(?:if|ifdef|ifndef|else|elif|endif|define|undef).*$", " ", consumed)
        leftover = re.sub(r"[\s,;]+", "", consumed)
        if leftover:
            errors.append(
                {
                    "kind": "register_table",
                    "file": rel,
                    "line": line_of(original, open_at),
                    "detail": "Unparsed Register[] text: %s" % leftover[:80],
                }
            )
        luna_name, owner = header.group(1), header.group(2)
        classes.append(
            {
                "cpp_class": owner,
                "luna_class": luna_name,
                "file": rel,
                "line": line_of(original, header.start()),
                "methods": entries,
                "binding": "cpp",
            }
        )
    return classes


def parse_register_functions(original: str, blank: str, rel: str, errors: list):
    found = []
    call_re = re.compile(r"\bregisterFunction\s*\(")
    good_re = re.compile(
        r'registerFunction\s*\(\s*"([^"]+)"\s*,\s*&?\s*(?:(\w+)\s*::\s*)?(\w+)\s*\)'
    )
    for match in call_re.finditer(blank):
        window = blank[match.start() : match.start() + 240]
        parsed = good_re.match(window)
        if not parsed:
            errors.append(
                {
                    "kind": "register_function",
                    "file": rel,
                    "line": line_of(original, match.start()),
                    "detail": "registerFunction call could not be parsed",
                }
            )
            continue
        found.append(
            {
                "lua_name": parsed.group(1),
                "cpp_class": parsed.group(2) or "DirectorManager",
                "cpp_method": parsed.group(3),
                "file": rel,
                "line": line_of(original, match.start()),
                "description": comment_before(original, match.start()),
            }
        )
    return found


def _split_args_expr(text: str, start: int):
    """Read a balanced parenthesized argument list starting at text[start] == '('."""
    if start >= len(text) or text[start] != "(":
        return None
    depth = 0
    i = start
    while i < len(text):
        ch = text[i]
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return text[start + 1 : i], i
        i += 1
    return None


def parse_constants(original: str, blank: str, rel: str):
    constants = []
    call_re = re.compile(r"\bsetGlobal(Int|Long)\s*\(")
    for match in call_re.finditer(blank):
        args = _split_args_expr(blank, match.end() - 1)
        if args is None:
            constants.append(
                {
                    "name": None,
                    "dynamic": True,
                    "kind": match.group(1).lower(),
                    "expression": None,
                    "file": rel,
                    "line": line_of(original, match.start()),
                    "note": "setGlobal%s call could not be split; the name was not invented."
                    % match.group(1),
                    "arguments_uncertain": True,
                }
            )
            continue
        raw, _end = args
        parts = []
        depth = 0
        buf = []
        for ch in raw:
            if ch == "," and depth == 0:
                parts.append("".join(buf).strip())
                buf = []
                continue
            if ch in "([{":
                depth += 1
            elif ch in ")]}":
                depth -= 1
            buf.append(ch)
        parts.append("".join(buf).strip())
        kind = match.group(1).lower()
        if not parts or not parts[0].startswith('"'):
            constants.append(
                {
                    "name": None,
                    "dynamic": True,
                    "kind": kind,
                    "expression": parts[1] if len(parts) > 1 else None,
                    "name_expression": parts[0] if parts else None,
                    "file": rel,
                    "line": line_of(original, match.start()),
                    "note": "The Lua name is computed at runtime. No name was invented.",
                    "arguments_uncertain": True,
                }
            )
            continue
        name = parts[0][1:-1] if parts[0].endswith('"') else parts[0].strip('"')
        constants.append(
            {
                "name": name,
                "dynamic": False,
                "kind": kind,
                "expression": parts[1] if len(parts) > 1 else None,
                "file": rel,
                "line": line_of(original, match.start()),
                "description": parts[1] if len(parts) > 1 else None,
            }
        )
    return constants


def parse_luna_registers(blank: str, original: str, rel: str):
    found = []
    pattern = re.compile(r"\bLuna\s*<\s*(\w+)\s*>\s*::\s*Register\s*\(")
    for match in pattern.finditer(blank):
        found.append(
            {
                "luna_class": match.group(1),
                "file": rel,
                "line": line_of(original, match.start()),
            }
        )
    return found


def parse_class_names(blank: str, original: str, rel: str):
    names = {}
    pattern = re.compile(r'\bconst\s+char\s+(\w+)\s*::\s*className\s*\[\s*\]\s*=\s*"([^"]+)"')
    for match in pattern.finditer(blank):
        names[match.group(1)] = {
            "lua_name": match.group(2),
            "file": rel,
            "line": line_of(original, match.start()),
        }
    return names


def parse_function_bodies(blank: str, original: str, rel: str):
    bodies = {}
    pattern = re.compile(
        r"\bint\s+(\w+)\s*::\s*(\w+)\s*\(\s*lua_State\s*\*\s*\w+\s*\)\s*(?:const\s*)?\{"
    )
    for match in pattern.finditer(blank):
        open_at = match.end() - 1
        close_at = match_brace(blank, open_at)
        if close_at is None:
            continue
        key = (match.group(1), match.group(2))
        record = {
            "cpp_class": match.group(1),
            "cpp_method": match.group(2),
            "file": rel,
            "line": line_of(original, match.start()),
            "body": mask_literals(blank[open_at + 1 : close_at]),
            "description": comment_before(original, match.start()),
        }
        bodies.setdefault(key, []).append(record)
    ctors = {}
    ctor_re = re.compile(
        r"\b(\w+)\s*::\s*\1\s*\(\s*lua_State\s*\*\s*\w+\s*\)\s*(?::[^{]*)?\{"
    )
    for match in ctor_re.finditer(blank):
        open_at = match.end() - 1
        close_at = match_brace(blank, open_at)
        if close_at is None:
            continue
        ctors.setdefault(match.group(1), []).append(
            {
                "file": rel,
                "line": line_of(original, match.start()),
            "body": mask_literals(blank[open_at + 1 : close_at]),
        }
        )
    return bodies, ctors


def _if_condition(body: str, var: str):
    token = re.search(r"\bif\s*\(", body)
    while token:
        args = _split_args_expr(body, token.end() - 1)
        if args and re.search(r"\b%s\b" % re.escape(var), args[0]):
            cond, end = args
            return cond, token.start(), end
        token = re.search(r"\bif\s*\(", body[token.end() :])
        if token:
            # re.search on a slice; adjust by adding offset. Redo with pos.
            break
    # Second pass with an explicit position.
    pos = 0
    while True:
        token = re.search(r"\bif\s*\(", body[pos:])
        if not token:
            return None
        abs_paren = pos + token.end() - 1
        args = _split_args_expr(body, abs_paren)
        if args and re.search(r"\b%s\b" % re.escape(var), args[0]):
            return args[0], pos + token.start(), args[1]
        if args:
            pos = args[1] + 1
        else:
            pos = pos + token.end()


def accepted_counts(body: str):
    """Return (counts, certain)."""
    from_check = [
        int(n)
        for n in re.findall(r"checkArgumentCount\s*\(\s*L\s*,\s*(\d+)\s*\)", body)
    ]
    var_m = re.search(r"(\w+)\s*=\s*lua_gettop\s*\(\s*L\s*\)", body)
    from_top = []
    top_certain = True
    if var_m:
        var = var_m.group(1)
        found = _if_condition(body, var)
        if not found:
            top_certain = False
        else:
            cond, _start, end = found
            after = body[end + 1 : end + 1 + 400]
            rejection = ("return 0" in after) or ("INCORRECT_ARGUMENTS" in after) or (
                "printTraceError" in after
            )
            ne = [int(n) for n in re.findall(r"\b%s\s*!=\s*(\d+)" % re.escape(var), cond)]
            lt = re.search(r"\b%s\s*<\s*(\d+)" % re.escape(var), cond)
            gt = re.search(r"\b%s\s*>\s*(\d+)" % re.escape(var), cond)
            if rejection and ne and not lt and not gt:
                from_top = sorted(set(ne))
            elif rejection and lt and gt:
                lo = int(lt.group(1))
                hi = int(gt.group(1))
                if lo <= hi:
                    from_top = list(range(lo, hi + 1))
                else:
                    top_certain = False
            else:
                top_certain = False
    counts = sorted(set(from_check + from_top))
    certain = True
    if from_check and from_top and set(from_check) != set(from_top):
        certain = False
    if var_m and not top_certain:
        certain = False
    if len(set(from_check)) > 1:
        certain = False
    return counts, certain and (bool(counts) or var_m is None)


def _reads(body: str):
    reads = []
    pattern = re.compile(
        r"\b(lua_tointegerx|lua_tointeger|lua_tounsigned|lua_tonumberx|lua_tonumber|"
        r"lua_tolstring|lua_tostring|lua_toboolean|lua_touserdata)\s*\(\s*L\s*,\s*(-?\d+)\s*\)"
    )
    for match in pattern.finditer(body):
        reads.append(
            {
                "type": READ_TYPES[match.group(1)],
                "index": int(match.group(2)),
                "pos": match.start(),
            }
        )
    return reads


def _branch_spans(body: str, var: str, counts):
    spans = []
    pattern = re.compile(r"\bif\s*\(\s*%s\s*==\s*(\d+)\s*\)\s*\{" % re.escape(var))
    for match in pattern.finditer(body):
        open_at = match.end() - 1
        close_at = match_brace(body, open_at)
        if close_at is None:
            continue
        spans.append((int(match.group(1)), open_at, close_at))
        rest = body[close_at + 1 :]
        else_m = re.match(r"\s*else\s*\{", rest)
        else_if = re.match(r"\s*else\s+if\b", rest)
        if else_m and not else_if:
            else_open = close_at + 1 + else_m.end() - 1
            else_close = match_brace(body, else_open)
            others = [c for c in counts if c != int(match.group(1))]
            if else_close is not None and len(others) == 1:
                spans.append((others[0], else_open, else_close))
    return spans


def _signature_for(reads, count, is_method: bool):
    positions = {}
    uncertain = False
    notes = []
    for read in reads:
        index = read["index"]
        if index < 0:
            if abs(index) > count:
                uncertain = True
                notes.append("Stack index %s does not fit an argument count of %s." % (index, count))
                continue
            pos = count + index + 1
        else:
            pos = index - 1 if is_method else index
            if is_method and index == 1:
                continue
            if pos < 1 or pos > count:
                uncertain = True
                notes.append("Stack index %s is outside 1..%s." % (index, count))
                continue
        positions.setdefault(pos, set()).add(read["type"])
    arguments = []
    for pos in range(1, count + 1):
        types = positions.get(pos)
        if not types:
            arguments.append({"position": pos, "type": "unread", "uncertain": True})
            uncertain = True
        elif len(types) == 1:
            arguments.append({"position": pos, "type": next(iter(types)), "uncertain": False})
        else:
            arguments.append(
                {
                    "position": pos,
                    "type": "uncertain",
                    "candidates": sorted(types),
                    "uncertain": True,
                }
            )
            uncertain = True
    if any(a["uncertain"] for a in arguments):
        uncertain = True
        if any(a["type"] == "unread" for a in arguments):
            notes.append("At least one argument position is never passed to lua_to*.")
    return {"count": count, "arguments": arguments, "uncertain": uncertain, "notes": notes}


def extract_signature(body: str, is_method: bool):
    notes = []
    non_literal = re.search(
        r"\blua_to(?:integerx|integer|unsigned|numberx|number|lstring|string|boolean|userdata)\s*\(\s*L\s*,\s*[^-0-9\s]",
        body,
    )
    has_helper = ("getStringParameter" in body) or ("LuaObject" in body)
    reads = _reads(body)
    counts, counts_certain = accepted_counts(body)
    var_m = re.search(r"(\w+)\s*=\s*lua_gettop\s*\(\s*L\s*\)", body)

    if not reads and not counts and not has_helper and not non_literal and var_m is None:
        return {
            "signatures": [{"count": 0, "arguments": [], "uncertain": False, "notes": []}],
            "arguments_uncertain": False,
            "notes": [],
        }

    if has_helper:
        notes.append("The body reads arguments through a helper (getStringParameter or LuaObject); those reads are not given names.")
    if non_literal:
        notes.append("A lua_to* call uses a non-literal stack index.")

    spans = _branch_spans(body, var_m.group(1), counts) if var_m and counts else []

    def reads_for(count):
        if not spans:
            return reads
        chosen = []
        for read in reads:
            inside = [span for span in spans if span[1] <= read["pos"] <= span[2]]
            if not inside:
                chosen.append(read)
            elif any(span[0] == count for span in inside):
                chosen.append(read)
        return chosen

    signatures = []
    if counts and counts_certain:
        for count in counts:
            signatures.append(_signature_for(reads_for(count), count, is_method))
    elif counts and not counts_certain:
        notes.append("The accepted argument count could not be read from lua_gettop or checkArgumentCount.")
        for count in counts:
            sig = _signature_for(reads_for(count), count, is_method)
            sig["uncertain"] = True
            signatures.append(sig)
    elif reads:
        negative = [r["index"] for r in reads if r["index"] < 0]
        if negative and all(r["index"] < 0 for r in reads):
            guess = max(abs(i) for i in negative)
            sig = _signature_for(reads, guess, is_method)
            indexes = {abs(i) for i in negative}
            complete = indexes == set(range(1, guess + 1)) and not sig["uncertain"]
            # Arguments read by position through other calls (creatureArgument(L, 1),
            # lua_istable(L, 2)) are not lua_to* reads; with those, the negative
            # indexes are scratch space, not the argument count.
            positional = re.search(r"\(\s*L\s*,\s*[1-9]\d*\s*[,)]", body)
            if positional:
                complete = False
            if complete:
                sig["uncertain"] = False
                notes.append(
                    "The function does not check lua_gettop. The accepted count is every literal negative lua_to* index from -1 through -%s."
                    % guess
                )
            else:
                sig["uncertain"] = True
                notes.append(
                    "No checkArgumentCount or lua_gettop test was found, and the lua_to* indexes are not a contiguous set ending at -1. The count was not guessed."
                )
            signatures.append(sig)
        else:
            notes.append("Argument indexes are not a simple negative stack sequence.")
            signatures.append(
                {
                    "count": None,
                    "arguments": [{"position": None, "type": r["type"], "index": r["index"], "uncertain": True} for r in reads],
                    "uncertain": True,
                    "notes": [],
                }
            )
    else:
        signatures.append({"count": None, "arguments": [], "uncertain": True, "notes": []})

    if has_helper or non_literal:
        for sig in signatures:
            sig["uncertain"] = True

    # getStringParameter alone with a known count of 1 is a single string.
    if "getStringParameter" in body and not reads and counts == [1]:
        signatures = [
            {
                "count": 1,
                "arguments": [{"position": 1, "type": "string", "uncertain": False}],
                "uncertain": False,
                "notes": ["Read by Lua::getStringParameter."],
            }
        ]
        notes.append("The only argument is read by Lua::getStringParameter.")

    uncertain = (not signatures) or any(sig["uncertain"] for sig in signatures) or (not counts_certain and bool(counts))
    if not counts and not reads and has_helper:
        uncertain = True
    return {
        "signatures": signatures,
        "arguments_uncertain": uncertain,
        "notes": notes,
    }


def extract_returns(body: str):
    pushes = []
    push_re = re.compile(
        r"\b(lua_pushnil|lua_pushinteger|lua_pushunsigned|lua_pushnumber|lua_pushboolean|"
        r"lua_pushstring|lua_pushlstring|lua_pushlightuserdata|lua_pushcfunction|"
        r"lua_pushvalue|lua_newtable)\s*\("
    )
    for match in push_re.finditer(body):
        pushes.append(PUSH_TYPES[match.group(1)])
    counts = sorted({int(n) for n in re.findall(r"\breturn\s+(\d+)\s*;", body)})
    unique = []
    for item in pushes:
        if item not in unique:
            unique.append(item)
    uncertain = False
    notes = []
    if len(unique) > 1:
        uncertain = True
        notes.append("Different lua_push* calls appear in the body, so the returned type depends on the path taken.")
    if counts and counts != [0] and counts != [1]:
        uncertain = True
        notes.append("The function returns more than one count: %s." % ", ".join(str(c) for c in counts))
    if 0 in counts and unique:
        uncertain = True
        notes.append("Some paths push a value and some return 0.")
    if not counts and unique:
        uncertain = True
        notes.append("A value is pushed but no return count was found.")
    return {
        "types": unique,
        "counts": counts,
        "uncertain": uncertain,
        "notes": notes,
    }


def mechanical_safety(body: str):
    safety = {
        "dereferences_before_null_test": False,
        "takes_locker": bool(re.search(r"\bLocker\b", body)),
        "destroys_database_rows": ("destroyObjectFromDatabase" in body) or ("DestroyStructureTask" in body),
    }
    deref = body.find("realObject->")
    if deref >= 0:
        null_at = -1
        for pattern in (
            "realObject == nullptr",
            "realObject != nullptr",
            "realObject == NULL",
            "if (realObject)",
        ):
            at = body.find(pattern)
            if at >= 0 and (null_at < 0 or at < null_at):
                null_at = at
        safety["dereferences_before_null_test"] = null_at < 0 or deref < null_at
    return safety


def blank_safety():
    return {
        "dereferences_before_null_test": None,
        "takes_locker": None,
        "destroys_database_rows": None,
        "evaluated": False,
    }


def merge_safety(mechanical, override):
    safety = {
        "dereferences_before_null_test": mechanical.get("dereferences_before_null_test"),
        "takes_locker": mechanical.get("takes_locker"),
        "destroys_database_rows": mechanical.get("destroys_database_rows"),
        "evaluated": mechanical.get("evaluated", True),
        "mechanical": {
            "dereferences_before_null_test": mechanical.get("dereferences_before_null_test"),
            "takes_locker": mechanical.get("takes_locker"),
            "destroys_database_rows": mechanical.get("destroys_database_rows"),
        },
        "notes": [],
    }
    if not override:
        return safety
    extra = {}
    for key, value in override.items():
        if key == "notes":
            safety["notes"].append(value)
        elif key in (
            "dereferences_before_null_test",
            "takes_locker",
            "destroys_database_rows",
        ):
            safety[key] = value
            extra[key] = value
        else:
            safety[key] = value
            extra[key] = value
    if extra:
        safety["override"] = extra
    return safety


def idl_type_to_lua(type_str: str):
    text = re.sub(r"\s+", " ", type_str).strip()
    text = re.sub(r"\b(const|final|unsigned)\b", "", text)
    text = re.sub(r"\s+", " ", text).strip()
    if type_str.strip().startswith("unsigned") or " unsigned " in " %s " % type_str:
        if text in ("int", "long", "short", "byte", "char") or text == "":
            return "integer"
    if text in ("int", "long", "short", "byte", "char", "uint32", "uint64", "int32", "int64"):
        return "integer"
    if text in ("float", "double"):
        return "number"
    if text in ("boolean", "bool"):
        return "boolean"
    if text in ("string", "String"):
        return "string"
    if text == "void":
        return None
    return "userdata"


def parse_idl_classes(original: str, blank: str, rel: str, errors: list):
    classes = []
    pattern = re.compile(r"\bclass\s+(\w+)\b[^{;]*\{")
    for match in pattern.finditer(blank):
        prefix = blank[max(0, match.start() - 80) : match.start()]
        if "@lua" not in re.findall(r"@\w+", prefix):
            continue
        open_at = match.end() - 1
        close_at = match_brace(blank, open_at)
        if close_at is None:
            errors.append(
                {
                    "kind": "idl_class",
                    "file": rel,
                    "line": line_of(original, match.start()),
                    "detail": "IDL class %s body was not closed" % match.group(1),
                }
            )
            continue
        body = blank[open_at + 1 : close_at]
        methods, unparsed = parse_idl_methods(body, original, open_at + 1, rel, match.group(1))
        if unparsed:
            errors.append(
                {
                    "kind": "idl_method",
                    "file": rel,
                    "line": line_of(original, match.start()),
                    "detail": "Unparsed IDL methods on %s: %s" % (match.group(1), "; ".join(unparsed[:5])),
                }
            )
        classes.append(
            {
                "idl_class": match.group(1),
                "luna_class": "Lua" + match.group(1),
                "cpp_class": "Lua" + match.group(1),
                "file": rel,
                "line": line_of(original, match.start()),
                "methods": methods,
                "binding": "idl",
            }
        )
    return classes


def parse_idl_methods(body: str, original: str, body_offset: int, rel: str, class_name: str):
    methods = []
    unparsed = []
    # Walk top-level declarations inside the class.
    i = 0
    n = len(body)
    while i < n:
        while i < n and body[i] in " \t\r\n":
            i += 1
        if i >= n:
            break
        if body[i] == "{":
            close = match_brace(body, i)
            i = n if close is None else close + 1
            continue
        start = i
        depth = 0
        while i < n:
            ch = body[i]
            if ch == "{":
                if depth == 0:
                    break
                depth += 1
            elif ch == "}":
                depth -= 1
            elif ch == ";" and depth == 0:
                break
            elif ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            i += 1
        chunk = body[start:i].strip()
        end_kind = body[i] if i < n else ""
        if end_kind == "{":
            close = match_brace(body, i)
            i = n if close is None else close + 1
        elif end_kind == ";":
            i += 1
        if not chunk.startswith("public") and "@" not in chunk[:20]:
            # Annotations may precede public. Keep chunks that contain "public ".
            if "public " not in chunk:
                continue
        if "(" not in chunk:
            continue
        parsed = parse_one_idl_method(chunk, class_name)
        if parsed is None:
            if "public" in chunk and "(" in chunk:
                unparsed.append(re.sub(r"\s+", " ", chunk)[:100])
            continue
        if parsed.get("skip"):
            continue
        parsed["line"] = line_of(original, body_offset + start)
        parsed["file"] = rel
        methods.append(parsed)
    return methods, unparsed


def parse_one_idl_method(chunk: str, class_name: str):
    text = re.sub(r"\s+", " ", chunk).strip()
    annotations = re.findall(r"@\w+", text)
    if "local" in [item[1:] for item in annotations]:
        return {"skip": True}
    text_wo = re.sub(r"@\w+\s*", "", text).strip()
    if not text_wo.startswith("public "):
        return None
    rest = text_wo[len("public ") :]
    if rest.startswith("static "):
        return {"skip": True}
    for word in ("native ", "abstract ", "virtual "):
        if rest.startswith(word):
            rest = rest[len(word) :]
    paren = rest.find("(")
    if paren < 0:
        return None
    head = rest[:paren].strip()
    params_raw = rest[paren + 1 : rest.rfind(")")]
    parts = head.split()
    if not parts:
        return None
    if parts[-1] == class_name:
        return {"skip": True}
    if len(parts) < 2:
        return None
    name = parts[-1]
    type_str = " ".join(parts[:-1])
    params = []
    uncertain = False
    notes = ["Arguments are the IDL parameter list. idlc generates the C++ binding, which is not checked in."]
    raw_params = [part.strip() for part in split_top_level(params_raw) if part.strip()]
    saw_required_after_default = False
    had_default = False
    for raw in raw_params:
        has_default = "=" in raw
        left = raw.split("=", 1)[0].strip()
        left = re.sub(r"\bfinal\s+", "", left)
        bits = left.split()
        if len(bits) < 2:
            uncertain = True
            notes.append("Could not split IDL parameter %r." % raw)
            params.append({"type": "uncertain", "optional": has_default, "uncertain": True})
            continue
        ptype = " ".join(bits[:-1])
        lua_t = idl_type_to_lua(ptype)
        if has_default and any(not p.get("optional") and params and False for p in []):
            pass
        if had_default and not has_default:
            saw_required_after_default = True
        had_default = had_default or has_default
        params.append(
            {
                "type": lua_t or "uncertain",
                "idl_type": ptype,
                "optional": has_default,
                "uncertain": lua_t is None,
            }
        )
    if saw_required_after_default:
        uncertain = True
        notes.append("A required parameter follows a defaulted one; accepted counts were not guessed.")
    required = [p for p in params if not p["optional"]]
    signatures = []
    if not uncertain:
        for count in range(len(required), len(params) + 1):
            signatures.append(
                {
                    "count": count,
                    "arguments": [
                        {"position": i + 1, "type": params[i]["type"], "uncertain": False}
                        for i in range(count)
                    ],
                    "uncertain": False,
                    "notes": [],
                }
            )
    else:
        signatures.append(
            {
                "count": None,
                "arguments": [
                    {"position": i + 1, "type": p["type"], "uncertain": True}
                    for i, p in enumerate(params)
                ],
                "uncertain": True,
                "notes": notes,
            }
        )
    ret = idl_type_to_lua(type_str)
    returns = {
        "types": [] if ret is None else [ret],
        "counts": [0] if ret is None else [1],
        "uncertain": False,
        "notes": ["Return type is the IDL return type."],
    }
    return {
        "skip": False,
        "lua_name": name,
        "cpp_class": "Lua" + class_name,
        "cpp_method": name,
        "signature": {
            "signatures": signatures,
            "arguments_uncertain": uncertain,
            "notes": notes,
        },
        "returns": returns,
        "safety": merge_safety(
            blank_safety(),
            None,
        ),
        "generated": True,
    }


def split_top_level(text: str):
    parts = []
    buf = []
    depth = 0
    for ch in text:
        if ch == "," and depth == 0:
            parts.append("".join(buf))
            buf = []
            continue
        if ch in "([{<":
            depth += 1
        elif ch in ")]}>":
            depth = max(0, depth - 1)
        buf.append(ch)
    parts.append("".join(buf))
    return parts


def load_overrides(path: Path):
    if path is None or not path.is_file():
        return {"notes": [], "globals": {}, "methods": {}, "classes": {}}
    with path.open(encoding="utf-8") as handle:
        data = json.load(handle)
    data.setdefault("notes", [])
    data.setdefault("globals", {})
    data.setdefault("methods", {})
    data.setdefault("classes", {})
    return data


def analyze_tree(src: Path, overrides_path: Path):
    src = src.resolve()
    root = repo_root_from_src(src)
    errors = []
    classes = []
    functions = []
    constants = []
    luna_calls = []
    class_names = {}
    bodies = {}
    ctors = {}
    idl_classes = []
    for dirpath, dirnames, filenames in os.walk(src):
        # autogen holds the C++ the build generates from the .idl files. Those
        # classes are read from the .idl files themselves, and the directory only
        # exists after a compile, so reading it would make the output depend on
        # whether the tree was built.
        dirnames[:] = [name for name in dirnames if name not in (".git", "engine3", "autogen")]
        for filename in filenames:
            if not filename.endswith((".cpp", ".h", ".idl")):
                continue
            path = Path(dirpath) / filename
            try:
                original = path.read_text(encoding="utf-8", errors="replace")
            except OSError as exc:
                errors.append({"kind": "io", "file": str(path), "line": 0, "detail": str(exc)})
                continue
            blank = mask_comments(original)
            rel = rel_to_root(path, root)
            init_span = None
            init_match = re.search(
                r"void\s+DirectorManager::initializeLuaEngine\s*\([^)]*\)\s*\{",
                blank,
            )
            if init_match:
                init_close = match_brace(original, init_match.end() - 1)
                if init_close is not None:
                    init_span = (
                        line_of(original, init_match.start()),
                        line_of(original, init_close),
                    )
            if filename.endswith(".idl"):
                idl_classes.extend(parse_idl_classes(original, blank, rel, errors))
                continue
            classes.extend(parse_register_tables(original, blank, rel, errors))
            for func in parse_register_functions(original, blank, rel, errors):
                func["scope"] = _scope_for(func["line"], init_span)
                functions.append(func)
            for const in parse_constants(original, blank, rel):
                const["scope"] = _scope_for(const["line"], init_span)
                constants.append(const)
            luna_calls.extend(parse_luna_registers(blank, original, rel))
            class_names.update(parse_class_names(blank, original, rel))
            file_bodies, file_ctors = parse_function_bodies(blank, original, rel)
            for key, items in file_bodies.items():
                bodies.setdefault(key, []).extend(items)
            for key, items in file_ctors.items():
                ctors.setdefault(key, []).extend(items)

    overrides = load_overrides(overrides_path)
    model_classes = []
    seen = set()
    for table in classes:
        seen.add(table["cpp_class"])
        seen.add(table["luna_class"])
        model_classes.append(finish_cpp_class(table, class_names, bodies, ctors, overrides))

    idl_by_luna = {item["luna_class"]: item for item in idl_classes}
    registered = {call["luna_class"] for call in luna_calls}
    for luna_name in sorted(registered):
        if luna_name in seen:
            continue
        idl = idl_by_luna.get(luna_name)
        if idl is None:
            errors.append(
                {
                    "kind": "luna_register",
                    "file": next(c["file"] for c in luna_calls if c["luna_class"] == luna_name),
                    "line": next(c["line"] for c in luna_calls if c["luna_class"] == luna_name),
                    "detail": "Luna<%s>::Register has no Register[] table and no @lua IDL class" % luna_name,
                }
            )
            continue
        model_classes.append(finish_idl_class(idl, overrides))

    globals_ = []
    for func in functions:
        globals_.append(finish_global(func, bodies, overrides))

    # Duplicate constant names are kept and marked. The later registration wins at runtime.
    seen_names = {}
    for const in constants:
        if const.get("name"):
            seen_names.setdefault(const["name"], 0)
            seen_names[const["name"]] += 1
    for const in constants:
        if const.get("name") and seen_names[const["name"]] > 1:
            const["duplicate_name"] = True
            const.setdefault("note", "")
            extra = "This name is registered more than once. The later call wins at runtime."
            const["note"] = (const["note"] + " " + extra).strip()

    model_classes.sort(key=lambda item: item["lua_name"])
    globals_.sort(key=lambda item: item["lua_name"])
    return {
        "classes": model_classes,
        "globals": globals_,
        "constants": constants,
        "constant_notes": overrides.get("notes") or [],
        "errors": errors,
        "root": root.as_posix(),
    }


def finish_cpp_class(table, class_names, bodies, ctors, overrides):
    naming = class_names.get(table["cpp_class"])
    lua_name = naming["lua_name"] if naming else table["cpp_class"]
    methods = []
    for entry in table["methods"]:
        defs = bodies.get((entry["cpp_class"], entry["cpp_method"]), [])
        method = {
            "lua_name": entry["lua_name"],
            "cpp_function": "%s::%s" % (entry["cpp_class"], entry["cpp_method"]),
            "registered_file": table["file"],
            "registered_line": entry["line"],
        }
        if not defs:
            method.update(
                {
                    "file": table["file"],
                    "line": entry["line"],
                    "function_found": False,
                    "signature": {
                        "signatures": [],
                        "arguments_uncertain": True,
                        "notes": ["The C++ function body was not found, so arguments were not guessed."],
                    },
                    "returns": {"types": [], "counts": [], "uncertain": True, "notes": ["No function body."]},
                    "safety": merge_safety(blank_safety(), overrides.get("methods", {}).get(
                        "%s.%s" % (entry["cpp_class"], entry["lua_name"])
                    )),
                    "description": phrase_from_name(entry["lua_name"]),
                    "description_source": "name",
                }
            )
        else:
            primary = defs[0]
            signature = extract_signature(primary["body"], is_method=True)
            returns = extract_returns(primary["body"])
            if len(defs) > 1:
                signature["arguments_uncertain"] = True
                signature["notes"] = list(signature["notes"]) + [
                    "More than one C++ definition was found; the first body was read."
                ]
            key = "%s.%s" % (table["cpp_class"], entry["lua_name"])
            # Overrides are keyed by the Lua class that owns the method, and also by the implementing class.
            override = overrides.get("methods", {}).get(key) or overrides.get("methods", {}).get(
                "%s.%s" % (entry["cpp_class"], entry["lua_name"])
            )
            owner_key = "%s.%s" % (lua_name, entry["lua_name"])
            override = overrides.get("methods", {}).get(owner_key) or override
            method.update(
                {
                    "file": primary["file"],
                    "line": primary["line"],
                    "function_found": True,
                    "alternate_definitions": [
                        {"file": item["file"], "line": item["line"]} for item in defs[1:]
                    ],
                    "signature": signature,
                    "returns": returns,
                    "safety": merge_safety(mechanical_safety(primary["body"]), override),
                    "description": primary["description"] or phrase_from_name(entry["lua_name"]),
                    "description_source": "comment" if primary["description"] else "name",
                }
            )
        methods.append(method)
    ctor_defs = ctors.get(table["cpp_class"], [])
    constructor = None
    if ctor_defs:
        primary = ctor_defs[0]
        signature = extract_signature(primary["body"], is_method=False)
        constructor = {
            "lua_name": lua_name,
            "cpp_function": "%s::%s" % (table["cpp_class"], table["cpp_class"]),
            "file": primary["file"],
            "line": primary["line"],
            "signature": signature,
            "returns": {"types": ["userdata"], "counts": [1], "uncertain": False, "notes": ["Luna constructor returns the wrapper table."]},
            "safety": merge_safety(
                mechanical_safety(primary["body"]),
                overrides.get("classes", {}).get(lua_name) or overrides.get("classes", {}).get(table["cpp_class"]),
            ),
        }
    class_override = overrides.get("classes", {}).get(lua_name) or overrides.get("classes", {}).get(table["cpp_class"])
    return {
        "lua_name": lua_name,
        "cpp_class": table["cpp_class"],
        "binding": "cpp",
        "file": naming["file"] if naming else table["file"],
        "line": naming["line"] if naming else table["line"],
        "register_file": table["file"],
        "register_line": table["line"],
        "description": phrase_from_name(lua_name),
        "description_source": "name",
        "methods": methods,
        "constructor": constructor,
        "safety": merge_safety(blank_safety(), class_override) if class_override else None,
    }


def finish_idl_class(idl, overrides):
    lua_name = idl["luna_class"]
    methods = []
    for entry in idl["methods"]:
        owner_key = "%s.%s" % (lua_name, entry["lua_name"])
        safety = merge_safety(blank_safety(), overrides.get("methods", {}).get(owner_key))
        safety["evaluated"] = False
        if "C++ body is generated" not in " ".join(safety["notes"]):
            safety["notes"].append(
                "Mechanical safety was not evaluated because idlc generates the C++ body and it is not in the source tree."
            )
        methods.append(
            {
                "lua_name": entry["lua_name"],
                "cpp_function": "%s::%s" % (lua_name, entry["cpp_method"]),
                "file": entry["file"],
                "line": entry["line"],
                "function_found": False,
                "generated_from_idl": True,
                "signature": entry["signature"],
                "returns": entry["returns"],
                "safety": safety,
                "description": phrase_from_name(entry["lua_name"]),
                "description_source": "name",
            }
        )
    class_override = overrides.get("classes", {}).get(lua_name)
    return {
        "lua_name": lua_name,
        "cpp_class": lua_name,
        "idl_class": idl["idl_class"],
        "binding": "idl",
        "file": idl["file"],
        "line": idl["line"],
        "description": phrase_from_name(lua_name) + " (@lua IDL; C++ binding is generated)",
        "description_source": "name",
        "methods": methods,
        "constructor": {
            "lua_name": lua_name,
            "cpp_function": "%s::%s" % (lua_name, lua_name),
            "file": idl["file"],
            "line": idl["line"],
            "generated_from_idl": True,
            "signature": {
                "signatures": [
                    {
                        "count": 1,
                        "arguments": [{"position": 1, "type": "userdata", "uncertain": False}],
                        "uncertain": False,
                        "notes": [],
                    }
                ],
                "arguments_uncertain": False,
                "notes": ["Luna constructors take the object pointer. The generated body is not in the tree."],
            },
            "returns": {"types": ["userdata"], "counts": [1], "uncertain": False, "notes": []},
            "safety": merge_safety(blank_safety(), class_override),
        },
        "safety": merge_safety(blank_safety(), class_override) if class_override else {
            "evaluated": False,
            "notes": ["Generated from @lua IDL."],
        },
    }


# A binding whose whole body is "return Other::fn(L);" hands the Lua state to
# another function (DirectorManager::spawnCompanion -> CompanionManager::
# luaSpawnCompanion). Its arguments are that function's.
FORWARD_RE = re.compile(r"^\s*\{?\s*return\s+(\w+)::(\w+)\s*\(\s*L\s*\)\s*;\s*\}?\s*$", re.S)


def follow_forward(defs, bodies):
    if len(defs) != 1:
        return defs, None
    match = FORWARD_RE.match(defs[0]["body"])
    if not match:
        return defs, None
    target = bodies.get((match.group(1), match.group(2)), [])
    if len(target) != 1:
        return defs, None
    return target, "%s::%s" % (match.group(1), match.group(2))


def finish_global(func, bodies, overrides):
    defs = bodies.get((func["cpp_class"], func["cpp_method"]), [])
    defs, forwarded_to = follow_forward(defs, bodies)
    record = {
        "lua_name": func["lua_name"],
        "cpp_function": "%s::%s" % (func["cpp_class"], func["cpp_method"]),
        "registered_file": func["file"],
        "registered_line": func["line"],
        "description": func["description"] or phrase_from_name(func["lua_name"]),
        "description_source": "comment" if func["description"] else "name",
        "scope": func.get("scope") or "other",
    }
    override = overrides.get("globals", {}).get(func["lua_name"])
    if not defs:
        record.update(
            {
                "file": func["file"],
                "line": func["line"],
                "function_found": False,
                "signature": {
                    "signatures": [],
                    "arguments_uncertain": True,
                    "notes": ["The C++ function body was not found, so arguments were not guessed."],
                },
                "returns": {"types": [], "counts": [], "uncertain": True, "notes": ["No function body."]},
                "safety": merge_safety(blank_safety(), override),
            }
        )
        return record
    primary = defs[0]
    signature = extract_signature(primary["body"], is_method=False)
    if len(defs) > 1:
        signature = dict(signature)
        signature["arguments_uncertain"] = True
        signature["notes"] = list(signature["notes"]) + ["More than one C++ definition was found."]
    if forwarded_to:
        signature = dict(signature)
        signature["notes"] = list(signature["notes"]) + ["Read from %s, which this binding forwards the Lua state to." % forwarded_to]
    record.update(
        {
            "file": primary["file"],
            "line": primary["line"],
            "function_found": True,
            "signature": signature,
            "returns": extract_returns(primary["body"]),
            "safety": merge_safety(mechanical_safety(primary["body"]), override),
        }
    )
    return record


def uncertain_entries(model):
    count = 0
    for cls in model["classes"]:
        for method in cls["methods"]:
            if method.get("signature", {}).get("arguments_uncertain"):
                count += 1
        ctor = cls.get("constructor")
        if ctor and ctor.get("signature", {}).get("arguments_uncertain"):
            count += 1
    for glob in model["globals"]:
        if glob.get("signature", {}).get("arguments_uncertain"):
            count += 1
    return count


def summary_of(model):
    methods = sum(len(cls["methods"]) for cls in model["classes"])
    screenplay_globals = sum(1 for item in model["globals"] if item.get("scope") == "screenplay")
    screenplay_constants = sum(1 for item in model["constants"] if item.get("scope") == "screenplay")
    return {
        "classes": len(model["classes"]),
        "methods": methods,
        "globals": screenplay_globals,
        "globals_other_lua_states": len(model["globals"]) - screenplay_globals,
        "constants": screenplay_constants,
        "constants_other_lua_states": len(model["constants"]) - screenplay_constants,
        "uncertain_arguments": uncertain_entries(model),
        "idl_classes": sum(1 for cls in model["classes"] if cls.get("binding") == "idl"),
        "parse_errors": len(model["errors"]),
    }


def fmt_signature(signature):
    if not signature or not signature.get("signatures"):
        return "uncertain"
    parts = []
    for sig in signature["signatures"]:
        if sig.get("count") is None:
            parts.append("uncertain")
            continue
        types = ", ".join(arg.get("type") or "?" for arg in sig.get("arguments") or [])
        mark = " (uncertain)" if sig.get("uncertain") else ""
        parts.append("%s: %s%s" % (sig["count"], types or "(none)", mark))
    return "; ".join(parts)


def fmt_returns(returns):
    if not returns:
        return ""
    types = ", ".join(returns.get("types") or []) or "(none)"
    counts = ",".join(str(c) for c in returns.get("counts") or [])
    mark = " (uncertain)" if returns.get("uncertain") else ""
    return "count %s; %s%s" % (counts or "?", types, mark)


def fmt_safety(safety):
    if not safety:
        return ""
    bits = []
    for key in ("dereferences_before_null_test", "takes_locker", "destroys_database_rows"):
        value = safety.get(key)
        if value is True:
            bits.append(key)
    for key in ("cross_lock", "can_fatal", "persistence", "nil_dereference", "unchecked_cast"):
        if safety.get(key):
            bits.append("%s=%s" % (key, safety.get(key)))
    if safety.get("evaluated") is False:
        bits.append("not-evaluated")
    return ", ".join(bits)


def write_class_md(cls, path: Path):
    lines = ["# %s" % cls["lua_name"], ""]
    lines.append(cls.get("description") or "")
    lines.append("")
    lines.append("- C++ class: `%s`" % cls.get("cpp_class"))
    lines.append("- Binding: %s" % cls.get("binding"))
    lines.append("- Source: `%s:%s`" % (cls.get("file"), cls.get("line")))
    if cls.get("safety") and cls["safety"].get("notes"):
        lines.append("- Safety: %s" % " ".join(cls["safety"]["notes"]))
    lines.append("")
    ctor = cls.get("constructor")
    if ctor:
        lines.append("## Constructor")
        lines.append("")
        lines.append("`%s(...)` → `%s`" % (cls["lua_name"], ctor.get("cpp_function")))
        lines.append("")
        lines.append("- Arguments: %s" % fmt_signature(ctor.get("signature")))
        lines.append("- File: `%s:%s`" % (ctor.get("file"), ctor.get("line")))
        if ctor.get("safety") and ctor["safety"].get("notes"):
            for note in ctor["safety"]["notes"]:
                lines.append("- %s" % note)
        lines.append("")
    lines.append("## Methods")
    lines.append("")
    lines.append("| Lua | Arguments | Returns | C++ | File:line | Safety |")
    lines.append("|---|---|---|---|---|---|")
    for method in cls["methods"]:
        uncertain = " yes" if method.get("signature", {}).get("arguments_uncertain") else ""
        lines.append(
            "| `%s` | %s%s | %s | `%s` | `%s:%s` | %s |"
            % (
                method["lua_name"],
                fmt_signature(method.get("signature")).replace("|", "\\|"),
                uncertain and "" or "",
                fmt_returns(method.get("returns")).replace("|", "\\|"),
                method.get("cpp_function"),
                method.get("file"),
                method.get("line"),
                fmt_safety(method.get("safety")).replace("|", "\\|"),
            )
        )
        if method.get("signature", {}).get("arguments_uncertain"):
            for note in method["signature"].get("notes") or []:
                lines.append("")
                lines.append("Uncertain arguments for `%s`: %s" % (method["lua_name"], note))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_globals_md(globals_, path: Path):
    lines = ["# Lua globals", "", "Registered with `registerFunction` in C++.", ""]
    lines.append("| Name | Arguments | Returns | C++ | File:line | Safety |")
    lines.append("|---|---|---|---|---|---|")
    for glob in globals_:
        lines.append(
            "| `%s` | %s | %s | `%s` | `%s:%s` | %s |"
            % (
                glob["lua_name"],
                fmt_signature(glob.get("signature")).replace("|", "\\|"),
                fmt_returns(glob.get("returns")).replace("|", "\\|"),
                glob.get("cpp_function"),
                glob.get("file"),
                glob.get("line"),
                fmt_safety(glob.get("safety")).replace("|", "\\|"),
            )
        )
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_constants_md(constants, notes, path: Path):
    lines = ["# Lua constants", ""]
    for note in notes:
        lines.append("- %s" % note)
    lines.append("")
    lines.append("Names with scope `screenplay` are set from `DirectorManager::initializeLuaEngine`. Other scopes belong to a different Lua state (templates, AI config, the client) and are not screenplay globals.")
    lines.append("")
    lines.append("| Name | Scope | Kind | Expression | File:line |")
    lines.append("|---|---|---|---|---|")
    for const in constants:
        name = const["name"] if const.get("name") else "(dynamic)"
        expr = (const.get("expression") or const.get("name_expression") or "").replace("|", "\\|")
        lines.append(
            "| `%s` | %s | %s | `%s` | `%s:%s` |"
            % (name, const.get("scope") or "other", const.get("kind"), expr, const.get("file"), const.get("line"))
        )
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_index(model, path_md: Path, path_json: Path):
    classes = []
    for cls in model["classes"]:
        classes.append(
            {
                "name": cls["lua_name"],
                "description": cls.get("description"),
                "description_source": cls.get("description_source"),
                "methods": len(cls["methods"]),
                "binding": cls.get("binding"),
                "file": "classes/%s.md" % cls["lua_name"],
            }
        )
    globals_ = []
    for glob in model["globals"]:
        globals_.append(
            {
                "name": glob["lua_name"],
                "description": glob.get("description"),
                "description_source": glob.get("description_source"),
                "scope": glob.get("scope") or "other",
                "file": glob.get("registered_file"),
                "line": glob.get("registered_line"),
            }
        )
    payload = {"classes": classes, "globals": globals_, "constants": summary_of(model)["constants"]}
    path_json.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    lines = ["# Lua API index", "", "One line per class and global. Descriptions are derived from a comment or from the identifier.", ""]
    lines.append("## Classes")
    lines.append("")
    for cls in classes:
        lines.append(
            "- `%s` — %s (%s methods, %s). [details](%s)"
            % (cls["name"], cls["description"], cls["methods"], cls["binding"], cls["file"])
        )
    lines.append("")
    lines.append("## Globals")
    lines.append("")
    lines.append("Screenplay globals are registered in `DirectorManager::initializeLuaEngine`.")
    lines.append("")
    for glob in globals_:
        if glob.get("scope") != "screenplay":
            continue
        lines.append("- `%s` — %s (`%s:%s`)" % (glob["name"], glob["description"], glob["file"], glob["line"]))
    others = [glob for glob in globals_ if glob.get("scope") != "screenplay"]
    if others:
        lines.append("")
        lines.append("## Globals on other Lua states")
        lines.append("")
        for glob in others:
            lines.append("- `%s` — %s (`%s:%s`)" % (glob["name"], glob["description"], glob["file"], glob["line"]))
    lines.append("")
    lines.append("## Constants")
    lines.append("")
    lines.append("%s constants are listed in [constants.md](constants.md)." % payload["constants"])
    lines.append("")
    path_md.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_output(model, out_dir: Path):
    out_dir.mkdir(parents=True, exist_ok=True)
    classes_dir = out_dir / "classes"
    classes_dir.mkdir(exist_ok=True)
    for cls in model["classes"]:
        (classes_dir / ("%s.json" % cls["lua_name"])).write_text(
            json.dumps(cls, indent=2) + "\n", encoding="utf-8"
        )
        write_class_md(cls, classes_dir / ("%s.md" % cls["lua_name"]))
    (out_dir / "globals.json").write_text(json.dumps(model["globals"], indent=2) + "\n", encoding="utf-8")
    write_globals_md(model["globals"], out_dir / "globals.md")
    (out_dir / "constants.json").write_text(
        json.dumps({"notes": model["constant_notes"], "constants": model["constants"]}, indent=2) + "\n",
        encoding="utf-8",
    )
    write_constants_md(model["constants"], model["constant_notes"], out_dir / "constants.md")
    write_index(model, out_dir / "index.md", out_dir / "index.json")
    summary = summary_of(model)
    (out_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def default_src() -> Path:
    here = Path(__file__).resolve()
    return here.parents[2] / "src"


def default_overrides() -> Path:
    return Path(__file__).resolve().parent / "safety_overrides.json"


def build_parser():
    parser = argparse.ArgumentParser(description="Generate the Core3 Lua API reference.")
    parser.add_argument("--src", type=Path, default=default_src(), help="C++ / IDL source root (MMOCoreORB/src)")
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="Output directory. Image path: /core3/bin/doc/lua-api/",
    )
    parser.add_argument("--overrides", type=Path, default=default_overrides(), help="Hand-written safety overrides JSON")
    parser.add_argument("--check", action="store_true", help="Parse and self-check. With --out, also write.")
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    model = analyze_tree(args.src, args.overrides)
    summary = summary_of(model)
    if model["errors"]:
        for error in model["errors"]:
            print(
                "lua-api: %s:%s: %s (%s)"
                % (error.get("file"), error.get("line"), error.get("detail"), error.get("kind")),
                file=sys.stderr,
            )
        print("lua-api: %s parse error(s)" % len(model["errors"]), file=sys.stderr)
        return 1
    if args.out:
        written = write_output(model, args.out)
        print(json.dumps(written))
    else:
        print(json.dumps(summary))
    return 0


if __name__ == "__main__":
    sys.exit(main())
