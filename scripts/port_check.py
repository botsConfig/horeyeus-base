#!/usr/bin/env python3
"""port_check.py - find mistakes in the Windows and macOS ports without a Windows or macOS machine.

Usage (from anywhere; Python 3 standard library only):
    python3 scripts/port_check.py                      # both ports, checks A-C (about 2 s, no build, no network)
    python3 scripts/port_check.py --port windows       # one port (windows | macos | all)
    python3 scripts/port_check.py --repo PATH          # another checkout (default: the repo this script is in)
    python3 scripts/port_check.py --compile            # also run the real compiler pass (D), see below
    python3 scripts/port_check.py --setup-compiler     # one-time download of the Windows toolchain into
                                                       # ~/.cache/horeyeus-port-check (never into the repo)
    python3 scripts/port_check.py --list-checks        # explain every check id
    python3 scripts/port_check.py --werror             # warnings fail the run too

Output: one line per finding, `file:line: [check] message`, errors first, warnings after; exit code 1 when
there is any error (or any warning with --werror). Findings can be silenced in the port file itself with a
comment `// port-check: hidden palette, pin_tab` (any action id, message name, route or struct field):
use it where a port deliberately has no such feature.

Checks (details in --list-checks):
  A  parity with the shared headers   keybind actions (keybinds.hpp), page messages (page_messages.hpp),
                                      horeyeus:// routes and cfg_* fields the Linux port has
  B  calls into shared code           function names and argument counts against src/*.hpp, members of shared
                                      structs (UserConfig, ThemePalette, ...)
  C  structure                        braces/parens/brackets, #if/#endif, ObjC @interface/@implementation/@end
                                      at global scope, conflict markers
  D  real compiler (--compile)        Windows: zig c++ (clang, mingw headers) -fsyntax-only with the WebView2 SDK.
                                      macOS: needs the Apple SDK (see --list-checks); not available on Linux.

Not checkable (the report says so as well): anything that needs real type information (overload resolution
across implicit conversions, templates, macros, ObjC message sends, members reached through `auto`), runtime
behaviour, linking. A clean run means "no mistake of the kinds above", never "it builds".
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.request
import zipfile
from collections import defaultdict
from pathlib import Path

PORTS = {
    "windows": {"file": "src/browser_ui_windows.cpp", "bit": 4, "label": "Windows"},
    "macos": {"file": "src/browser_ui_macos.mm", "bit": 2, "label": "macOS"},
}
LINUX_FILE = "src/browser_ui.cpp"
CACHE_HOME = Path.home() / ".cache" / "horeyeus-port-check"
OLD_CACHE_HOME = Path.home() / ".cache" / "prowseir-wincheck"  # an earlier, hand-made copy of the same toolchain
CROSS_PLATFORM_EXCLUDE = re.compile(r"gtk|libsecret|openssl|go_native_linux")  # Linux-only headers
LOCK_FILE = Path.home() / ".cache" / "horeyeus-build.lock"

CHECK_HELP = {
    "action-missing": "A: an action in keybinds.hpp is not dispatched in the port (and not marked hidden).",
    "message-missing": "A: a page message flagged for the port in page_messages.hpp has no handler in the port.",
    "message-extra": "A (warning): the port handles a message that page_messages.hpp does not flag for it.",
    "route-missing": "A (warning): a horeyeus:// route served by the Linux port is not served by the port.",
    "cfg-field": "A (warning): a cfg_* handler of the Linux port writes a UserConfig field the port never touches.",
    "shared-unused": "A (warning): a shared page/art builder the Linux port calls, the port does not.",
    "call-args": "B: a call to shared code does not fit any declared overload (argument count).",
    "call-unknown": "B: ns::name(...) where ns is a shared namespace but the header declares no such function.",
    "member-unknown": "B: member access on a shared/port struct that the struct does not have.",
    "struct": "C: unbalanced or misplaced braces/parens/brackets/strings.",
    "objc-scope": "C: @interface/@implementation/@protocol inside a namespace or function, or a missing/extra @end.",
    "objc-selector": "C: duplicate ObjC method definition; (warning) [self sel] to a selector no class of the file defines.",
    "preproc": "C: #if/#endif balance, #else/#elif without #if.",
    "conflict": "C: leftover merge conflict markers.",
    "compile": "D: a diagnostic from the real compiler.",
}

# ----------------------------------------------------------------------------------------------------------------
# Findings
# ----------------------------------------------------------------------------------------------------------------


class Report:
    def __init__(self):
        self.stats = defaultdict(int)
        self.items = []  # (severity, file, line, check, message)
        self.notes = []
        self.counts = defaultdict(int)
        self.seen = set()

    def add(self, sev, file, line, check, msg):
        key = (sev, file, line, check, msg)
        if key in self.seen:
            return
        self.seen.add(key)
        self.items.append(key)
        self.counts[(sev, check)] += 1

    def error(self, file, line, check, msg):
        self.add("error", file, line, check, msg)

    def warn(self, file, line, check, msg):
        self.add("warning", file, line, check, msg)

    def note(self, msg):
        self.notes.append(msg)


# ----------------------------------------------------------------------------------------------------------------
# Lexer: C++ / Objective-C++ to tokens (comments, strings, preprocessor handled)
# ----------------------------------------------------------------------------------------------------------------

TOKEN_RE = re.compile(
    r"""
    (?P<nl>\n)
  | (?P<dir>(?<![^\n])[ \t]*\#(?:[^\n\\/]|\\\n|\\.|/(?!/|\*)|/\*.*?\*/)*)
  | (?P<ws>[ \t\r\f\v]+)
  | (?P<lc>//[^\n]*)
  | (?P<bc>/\*.*?\*/)
  | (?P<raw>(?:u8|u|U|L)?R"(?P<delim>[^()\\\s"]{0,16})\(.*?\)(?P=delim)")
  | (?P<str>(?:u8|u|U|L)?@?"(?:[^"\\\n]|\\.)*")
  | (?P<chr>(?:u8|u|U|L)?'(?:[^'\\\n]|\\.)+')
  | (?P<num>0[xX][0-9a-fA-F']+[a-zA-Z_]*|\d[\d']*(?:\.[\d']*)?(?:[eE][+-]?\d+)?[a-zA-Z_]*|\.\d[\d']*(?:[eE][+-]?\d+)?[a-zA-Z_]*)
  | (?P<at>@[A-Za-z_]\w*)
  | (?P<id>[A-Za-z_$]\w*)
  | (?P<p>::|->|\.\.\.|==|!=|<=|>=|&&|\|\||\+\+|--|\+=|-=|\*=|/=|%=|&=|\|=|\^=|.)
    """,
    re.X | re.S,
)

OPEN = {"(": ")", "[": "]", "{": "}"}
CLOSE = {")": "(", "]": "[", "}": "{"}


class Tok:
    __slots__ = ("k", "t", "line")

    def __init__(self, k, t, line):
        self.k = k  # id num str chr p at
        self.t = t
        self.line = line

    def __repr__(self):
        return "%s:%s@%d" % (self.k, self.t, self.line)


class Source:
    """One lexed file: tokens, preprocessor directives, structural findings."""

    def __init__(self, path, display):
        self.path = Path(path)
        self.display = display
        self.text = self.path.read_text(encoding="utf-8", errors="replace")
        self.toks = []
        self.directives = []  # (line, text)
        self.lex_errors = []  # (line, msg)
        self.pair = []
        self.pair_errors = []  # (line, msg)
        self.ignores = set()
        self.indent_hints = []
        self._lex()
        self._pairs()
        for m in re.finditer(r"port-check:\s*(?:hidden|ignore)\s+([^\n*]*)", self.text):
            for name in re.split(r"[\s,]+", m.group(1).strip()):
                if name:
                    self.ignores.add(name)

    def _lex(self):
        src, line, pos, n = self.text, 1, 0, len(self.text)
        skip_stack = []  # '#if 0' frames: True while the branch is inactive
        toks = self.toks
        while pos < n:
            m = TOKEN_RE.match(src, pos)
            if not m:  # cannot happen: '.' matches anything except an unterminated construct handled below
                pos += 1
                continue
            kind = m.lastgroup
            if kind == "delim":
                kind = "raw"
            text = m.group(0)
            if kind == "nl":
                pass  # counted below
            elif kind == "dir":
                d = re.sub(r"\\\n", " ", text)
                d = re.sub(r"/\*.*?\*/", " ", d, flags=re.S).strip()
                self.directives.append((line, d))
                word = re.match(r"#\s*(\w+)\s*(.*)", d)
                if word:
                    w, rest = word.group(1), word.group(2).strip()
                    if w in ("if", "ifdef", "ifndef"):
                        skip_stack.append([w == "if" and rest in ("0", "false"), False])
                    elif w in ("else", "elif") and skip_stack:
                        fr = skip_stack[-1]
                        fr[0] = (not fr[0]) if not fr[1] and w == "else" else False
                        fr[1] = True
                    elif w == "endif" and skip_stack:
                        skip_stack.pop()
            elif kind in ("ws", "lc", "bc"):
                pass
            elif any(f[0] for f in skip_stack):
                pass
            elif kind == "raw":
                toks.append(Tok("str", text[text.index("(") + 1: text.rindex(")")], line))
            elif kind == "str":
                toks.append(Tok("str", text[text.index('"') + 1:-1], line))
            elif kind == "chr":
                toks.append(Tok("chr", text, line))
            elif kind == "num":
                toks.append(Tok("num", text, line))
            elif kind == "at":
                toks.append(Tok("at", text, line))
            elif kind == "id":
                toks.append(Tok("id", text, line))
            elif kind == "p":
                if text == '"':
                    self.lex_errors.append((line, "unterminated string literal"))
                toks.append(Tok("p", text, line))
            line += text.count("\n")
            pos = m.end()

    def _starts_statement(self, j):
        """True when the line of toks[j] begins a statement (the token before its first token ends one)."""
        toks = self.toks
        k = j
        while k > 0 and toks[k - 1].line == toks[j].line:
            k -= 1
        return k == 0 or toks[k - 1].t in (";", "{", "}")

    def _indent(self, line, must_start):
        if not hasattr(self, "_lines"):
            self._lines = self.text.split("\n")
        text = self._lines[line - 1] if 0 < line <= len(self._lines) else ""
        stripped = text.lstrip(" \t")
        if must_start and not stripped.startswith("}"):
            return None
        if "\t" in text[: len(text) - len(stripped)]:
            return None
        return len(text) - len(stripped)

    def _pairs(self):
        toks = self.toks
        self.pair = [-1] * len(toks)
        stack = []
        for i, t in enumerate(toks):
            if t.k != "p":
                continue
            if t.t in OPEN:
                stack.append(i)
            elif t.t in CLOSE:
                if stack and toks[stack[-1]].t == CLOSE[t.t]:
                    j = stack.pop()
                    self.pair[j] = i
                    self.pair[i] = j
                    if t.t == "}" and len(self.indent_hints) < 3:
                        ci, oi = self._indent(t.line, True), self._indent(toks[j].line, False)
                        if ci is not None and oi is not None and ci != oi and self._starts_statement(j):
                            self.indent_hints.append((t.line, "'}' (indent %d) closes the '{' of line %d (indent %d): a brace is probably missing or extra between these lines" % (ci, toks[j].line, oi)))
                elif any(toks[j].t == CLOSE[t.t] for j in stack):
                    while stack and toks[stack[-1]].t != CLOSE[t.t]:
                        j = stack.pop()
                        self.pair_errors.append((toks[j].line, "'%s' opened here is never closed (found '%s' at line %d)" % (toks[j].t, t.t, t.line)))
                    j = stack.pop()
                    self.pair[j] = i
                    self.pair[i] = j
                else:
                    self.pair_errors.append((t.line, "unexpected '%s' with no matching '%s'" % (t.t, CLOSE[t.t])))
        for j in stack:
            self.pair_errors.append((toks[j].line, "'%s' opened here is never closed" % toks[j].t))


# ----------------------------------------------------------------------------------------------------------------
# Declaration parser (namespaces, structs, functions with parameter counts)
# ----------------------------------------------------------------------------------------------------------------

KEYWORDS_BEFORE_CALL = {"return", "else", "case", "co_return", "co_await", "throw", "new", "delete", "sizeof", "do", "goto",
                        "and", "or", "not", "typeid", "in"}
NOT_FUNC_NAMES = {"if", "while", "for", "switch", "catch", "sizeof", "decltype", "alignas", "alignof", "noexcept", "static_assert",
                  "__attribute__", "defined", "return", "throw", "typeid", "requires", "operator", "static_cast", "dynamic_cast",
                  "reinterpret_cast", "const_cast", "__declspec", "_Alignas", "asm", "__asm", "__asm__", "NS_ASSUME_NONNULL_BEGIN"}
TYPE_WORDS = {"const", "volatile", "unsigned", "signed", "static", "inline", "constexpr", "extern", "struct", "class", "enum", "union",
               "typename", "mutable", "register", "thread_local", "virtual", "explicit", "friend", "constinit", "consteval", "__strong",
               "__weak", "__unsafe_unretained", "__autoreleasing"}


class Struct:
    def __init__(self, qual, name, kind, line, src):
        self.qual = qual
        self.name = name
        self.kind = kind
        self.line = line
        self.src = src
        self.members = {}  # name -> type token list (precise)
        self.liberal = set()  # every identifier at body level (never reports a real member as missing)
        self.methods = {}  # name -> list of (min, max, return type tokens)
        self.bases = []  # unqualified base names
        self.complete = True  # False when a base class is unknown / macro-generated members suspected

    def merge(self, other):
        self.members.update(other.members)
        self.liberal |= other.liberal
        for k, v in other.methods.items():
            self.methods.setdefault(k, []).extend(v)
        self.bases = list(dict.fromkeys(self.bases + other.bases))
        self.complete = self.complete and other.complete


class Index:
    def __init__(self):
        self.funcs = defaultdict(list)  # qualified name -> [(min, max|None, file, line)]
        self.symbols = set()  # every qualified name declared (types, vars, enumerators, aliases, functions)
        self.structs = {}  # simple name -> Struct (merged across namespaces)
        self.structs_by_qual = {}
        self.namespaces = set()
        self.aliases = {}  # alias -> qualified target
        self.func_files = {}  # qualified name -> set(files)

    def add_func(self, qual, mn, mx, file, line):
        self.funcs[qual].append((mn, mx, file, line))
        self.symbols.add(qual)
        self.func_files.setdefault(qual, set()).add(file)


def split_commas(toks, pair, a, b):
    """Top-level comma split of toks[a:b]; angle brackets that clearly close are kept together."""
    out, cur, i = [], [], a
    while i < b:
        t = toks[i]
        if t.k == "p" and t.t in OPEN and pair[i] != -1:
            cur.extend(toks[i: pair[i] + 1])
            i = pair[i] + 1
            continue
        if t.k == "p" and t.t == "<" and i > a and toks[i - 1].k == "id":
            j = angle_close(toks, pair, i, b)
            if j != -1:
                cur.extend(toks[i: j + 1])
                i = j + 1
                continue
        if t.k == "p" and t.t == ",":
            out.append(cur)
            cur = []
        else:
            cur.append(t)
        i += 1
    out.append(cur)
    return out


ANGLE_OK = {"::", ",", "*", "&", "&&", "<", ">", "...", ".", "-", "+", "!"}


def angle_close(toks, pair, i, limit):
    """Index of the '>' closing the '<' at i when what lies between looks like template arguments, else -1."""
    depth, j = 0, i
    while j < limit:
        t = toks[j]
        if t.k == "p":
            if t.t == "<":
                depth += 1
            elif t.t == ">":
                depth -= 1
                if depth == 0:
                    return j
            elif t.t in OPEN:
                if pair[j] == -1:
                    return -1
                j = pair[j]
            elif t.t not in ANGLE_OK:
                return -1
        elif t.k == "str":
            pass
        j += 1
        if j - i > 400:
            return -1
    return -1


def param_range(toks, pair, popen, pclose):
    """(min, max|None) argument counts for the declaration parameter list toks[popen+1:pclose]."""
    parts = split_commas(toks, pair, popen + 1, pclose)
    if len(parts) == 1 and (not parts[0] or (len(parts[0]) == 1 and parts[0][0].t == "void")):
        return 0, 0
    mn, mx, var = 0, 0, False
    for p in parts:
        if not p:
            continue
        txt = [t.t for t in p]
        if "..." in txt:
            var = True
            if len(p) == 1:
                continue
            # "Args&&... a" is a pack: zero or more
            continue
        has_default = False
        depth = 0
        for k, t in enumerate(p):
            if t.k == "p" and t.t in OPEN and depth == 0:
                continue
            if t.k == "p" and t.t == "=":
                has_default = True
                break
        mx += 1
        if not has_default:
            mn += 1
    return mn, (None if var else mx)


class DeclParser:
    """Collects namespace/struct/function declarations from one token stream into an Index."""

    def __init__(self, src, index, full=True):
        self.src = src
        self.toks = src.toks
        self.pair = src.pair
        self.index = index
        self.file = src.display

    # -- helpers
    def skip_template(self, i):
        toks = self.toks
        if i + 1 < len(toks) and toks[i + 1].t == "<":
            depth, j = 0, i + 1
            while j < len(toks):
                if toks[j].t == "<":
                    depth += 1
                elif toks[j].t == ">":
                    depth -= 1
                    if depth == 0:
                        return j + 1
                elif toks[j].k == "p" and toks[j].t in OPEN and self.pair[j] != -1:
                    j = self.pair[j]
                elif toks[j].t in (";", "{"):
                    return j
                j += 1
        return i + 1

    def stmt_end(self, i, end):
        """First ';' or '{' at depth 0 from i; returns (index, char)."""
        toks, pair = self.toks, self.pair
        while i < end:
            t = toks[i]
            if t.k == "p":
                if t.t == ";":
                    return i, ";"
                if t.t == "{":
                    return i, "{"
                if t.t in "([" and pair[i] != -1:
                    i = pair[i]
            i += 1
        return end, ""

    # -- main loop
    def parse(self, i, end, scope, kind, st):
        toks, pair, idx = self.toks, self.pair, self.index
        while i < end:
            t = toks[i]
            if t.k == "at":
                if t.t in ("@interface", "@implementation", "@protocol"):
                    if t.t == "@protocol" and i + 1 < end and toks[i + 1].t == "(":
                        i += 1
                        continue
                    j = i + 1
                    while j < end and not (toks[j].k == "at" and toks[j].t == "@end"):
                        j += 1
                    i = j + 1
                    continue
                i += 1
                continue
            if t.k == "p" and t.t in (";", "}", ")"):
                i += 1
                continue
            if t.k == "p" and t.t == "{":  # stray block
                i = pair[i] + 1 if pair[i] != -1 else i + 1
                continue
            if st is not None and t.k == "id" and t.t in ("public", "private", "protected") and i + 1 < end and toks[i + 1].t == ":":
                i += 2
                continue
            if t.k == "id" and t.t == "namespace":
                j = i + 1
                names = []
                while j < end and toks[j].k == "id" or (j < end and toks[j].t == "::"):
                    if toks[j].k == "id":
                        names.append(toks[j].t)
                    j += 1
                if j < end and toks[j].t == "=":
                    k = j + 1
                    parts = []
                    while k < end and toks[k].t != ";":
                        parts.append(toks[k].t)
                        k += 1
                    if names:
                        idx.aliases[names[0]] = "".join(parts)
                    i = k + 1
                    continue
                if j < end and toks[j].t == "{":
                    q = scope + names
                    for z in range(1, len(q) + 1):
                        idx.namespaces.add("::".join(q[:z]))
                    self.parse(j + 1, pair[j] if pair[j] != -1 else end, q, "ns", None)
                    i = (pair[j] + 1) if pair[j] != -1 else end
                    continue
                i = j + 1
                continue
            if t.k == "id" and t.t == "inline" and i + 1 < end and toks[i + 1].t == "namespace":
                i += 1
                continue
            if t.k == "id" and t.t == "extern" and i + 2 < end and toks[i + 1].k == "str" and toks[i + 2].t == "{":
                j = i + 2
                self.parse(j + 1, pair[j] if pair[j] != -1 else end, scope, kind, st)
                i = (pair[j] + 1) if pair[j] != -1 else end
                continue
            if t.k == "id" and t.t == "template":
                i = self.skip_template(i)
                continue
            if t.k == "id" and t.t == "using":
                j = i + 1
                if toks[j].t == "namespace":
                    k = j + 1
                    while k < end and toks[k].t != ";":
                        k += 1
                    i = k + 1
                    continue
                k = j
                while k < end and toks[k].t != ";":
                    k += 1
                if j + 1 < k and toks[j + 1].t == "=" and toks[j].k == "id":
                    idx.symbols.add("::".join(scope + [toks[j].t]))
                    if st is not None:
                        st.liberal.add(toks[j].t)
                else:
                    last = [x.t for x in toks[j:k] if x.k == "id"]
                    if last:
                        idx.symbols.add("::".join(scope + [last[-1]]))
                i = k + 1
                continue
            if t.k == "id" and t.t in ("typedef",):
                k = i
                while k < end and toks[k].t != ";":
                    k = pair[k] if toks[k].t in "({[" and pair[k] != -1 else k
                    k += 1
                ids = [x.t for x in toks[i:k] if x.k == "id"]
                if ids:
                    idx.symbols.add("::".join(scope + [ids[-1]]))
                    if st is not None:
                        st.liberal.add(ids[-1])
                i = k + 1
                continue
            if t.k == "id" and t.t in ("struct", "class", "union", "enum"):
                i = self.parse_type(i, end, scope, kind, st)
                continue
            if t.k == "id" and t.t in ("static_assert",):
                j = i + 1
                if j < end and toks[j].t == "(" and pair[j] != -1:
                    i = pair[j] + 1
                else:
                    i = j
                continue
            i = self.parse_stmt(i, end, scope, kind, st)

    def parse_type(self, i, end, scope, kind, st):
        toks, pair, idx = self.toks, self.pair, self.index
        kw = toks[i].t
        j = i + 1
        if kw == "enum" and j < end and toks[j].t in ("class", "struct"):
            j += 1
        # attributes like __attribute__((x)) / alignas(N) / [[...]]
        while j < end and toks[j].k == "id" and toks[j].t in ("alignas", "__attribute__", "__declspec") and j + 1 < end and toks[j + 1].t == "(":
            j = pair[j + 1] + 1 if pair[j + 1] != -1 else j + 2
        name_parts = []
        while j < end and (toks[j].k == "id" or toks[j].t == "::"):
            if toks[j].k == "id":
                if toks[j].t == "final" and name_parts and j + 1 < end and toks[j + 1].t in (":", "{"):
                    j += 1
                    continue
                name_parts.append(toks[j].t)
            j += 1
        # stop at first non-name; elaborated type in a declaration (struct stat s;) or forward declaration
        if j < end and toks[j].t == ";" or (j < end and toks[j].t not in (":", "{")):
            if name_parts and j < end and toks[j].t == ";":
                idx.symbols.add("::".join(scope + [name_parts[-1]]))
                if st is not None:
                    st.liberal.add(name_parts[-1])
                return j + 1
            # `struct X var;` / `struct X f(...)` : an ordinary declaration
            return self.parse_stmt(i, end, scope, kind, st)
        # header: [: bases] {
        bases = []
        if toks[j].t == ":":
            k = j + 1
            while k < end and toks[k].t != "{":
                k += 1
            for part in split_commas(toks, pair, j + 1, k):
                names = [x.t for x in part if x.k == "id" and x.t not in ("public", "private", "protected", "virtual")]
                # drop template args: keep ids before '<'
                nm = []
                for x in part:
                    if x.t == "<":
                        break
                    if x.k == "id" and x.t not in ("public", "private", "protected", "virtual"):
                        nm.append(x.t)
                if nm:
                    bases.append(nm[-1])
            j = k
        if j >= end or toks[j].t != "{":
            return self.parse_stmt(i, end, scope, kind, st)
        close = pair[j] if pair[j] != -1 else end
        qual_scope = scope
        simple = name_parts[-1] if name_parts else ""
        if len(name_parts) > 1:  # struct BrowserApp::Impl {
            qual_scope = scope + name_parts[:-1]
        if kw == "enum":
            qn = "::".join(qual_scope + [simple]) if simple else ""
            if simple:
                idx.symbols.add(qn)
            scoped = toks[i + 1].t in ("class", "struct")
            k = j + 1
            while k < close:
                if toks[k].k == "id" and (k == j + 1 or toks[k - 1].t == ","):
                    nm = toks[k].t
                    if not scoped:
                        idx.symbols.add("::".join(qual_scope + [nm]))
                    if simple:
                        idx.symbols.add("::".join(qual_scope + [simple, nm]))
                    if st is not None and not scoped:
                        st.liberal.add(nm)
                    # skip initializer
                    while k < close and toks[k].t != ",":
                        k = pair[k] if toks[k].t in "({[" and pair[k] != -1 else k
                        k += 1
                    continue
                k += 1
            if st is not None and simple:
                st.liberal.add(simple)
            k = close + 1
            while k < end and toks[k].t != ";":
                if toks[k].k == "id" and st is not None:
                    st.liberal.add(toks[k].t)
                k += 1
            return k + 1
        if not simple:  # anonymous struct/union: its members belong to the enclosing struct
            self.parse(j + 1, close, scope, "struct" if st is not None else "ns", st)
            k = close + 1
            while k < end and toks[k].t != ";":
                if toks[k].k == "id" and st is not None:
                    st.liberal.add(toks[k].t)
                    st.members.setdefault(toks[k].t, [])
                k += 1
            return k + 1
        sq = "::".join(qual_scope + [simple])
        s = idx.structs_by_qual.get(sq)
        new = Struct(sq, simple, kw, toks[i].line, self.file)
        new.bases = bases
        idx.symbols.add(sq)
        if st is not None and len(name_parts) == 1:
            st.liberal.add(simple)
        self.parse(j + 1, close, qual_scope + [simple], "struct", new)
        if s:
            s.merge(new)
        else:
            idx.structs_by_qual[sq] = new
            s = new
        if simple in idx.structs and idx.structs[simple] is not s:
            idx.structs[simple].merge(s)
        else:
            idx.structs[simple] = s
        k = close + 1
        while k < end and toks[k].t != ";":
            if st is not None and toks[k].k == "id":
                st.liberal.add(toks[k].t)
                st.members.setdefault(toks[k].t, [])
            k += 1
        return k + 1

    def parse_stmt(self, i, end, scope, kind, st):
        toks, pair, idx = self.toks, self.pair, self.index
        j, ch = self.stmt_end(i, end)
        stmt_end = j
        body_close = None
        if ch == "{":
            # function definition / brace initialiser / ctor-init list
            before = toks[i:j]
            depth0_eq = False
            first_paren = None
            k = i
            while k < j:
                tk = toks[k]
                if tk.k == "p" and tk.t == "=" and first_paren is None:
                    depth0_eq = True
                    break
                if tk.k == "p" and tk.t == "(" and first_paren is None:
                    first_paren = k
                if tk.k == "p" and tk.t in "([" and pair[k] != -1:
                    k = pair[k]
                k += 1
            if first_paren is not None and not depth0_eq:
                body_close = pair[j] if pair[j] != -1 else end
                stmt_end = j
                nxt = body_close + 1
            else:  # initialiser: skip the braces, then to ';'
                k = (pair[j] + 1) if pair[j] != -1 else end
                while k < end and toks[k].t != ";":
                    if toks[k].t == "{" and pair[k] != -1:
                        k = pair[k]
                    k += 1
                nxt = k + 1
                if st is not None or kind == "ns":
                    stmt_end = k  # keep every declarator: `RECT a{}, b{};`
        else:
            nxt = j + 1
        decl = toks[i:stmt_end]
        if st is not None:
            self.collect_liberal(decl, st)
        self.record_decl(decl, i, scope, kind, st)
        return max(nxt, i + 1)

    def collect_liberal(self, decl, st):
        for t in decl:
            if t.k == "id":
                st.liberal.add(t.t)

    def record_decl(self, decl, base_i, scope, kind, st):
        toks, pair, idx = self.toks, self.pair, self.index
        if not decl:
            return
        # locate the first '(' at depth 0 before any '='
        first_paren, eq = None, None
        k = 0
        n = len(decl)
        local = {id(t): j for j, t in enumerate(decl)}
        while k < n:
            t = decl[k]
            if t.k == "p" and t.t == "=" and eq is None:
                eq = k
            if t.k == "p" and t.t == "<" and k > 0 and decl[k - 1].k == "id":
                # skip template args
                a = base_i + k
                c = angle_close(toks, pair, a, base_i + n)
                if c != -1:
                    k += c - a + 1
                    continue
            if t.k == "p" and t.t == "(":
                first_paren = k
                break
            if t.k == "p" and t.t == "[" and base_i + k < len(pair) and pair[base_i + k] != -1:
                k += pair[base_i + k] - (base_i + k)
            k += 1
        if first_paren is not None and (eq is None or eq > first_paren) and first_paren > 0:
            nm = decl[first_paren - 1]
            if nm.k == "id" and nm.t not in NOT_FUNC_NAMES:
                prev = decl[first_paren - 2].t if first_paren >= 2 else ""
                if prev == "operator":
                    return
                qual = []
                z = first_paren - 2
                while z >= 1 and decl[z].t == "::" and decl[z - 1].k == "id":
                    qual.insert(0, decl[z - 1].t)
                    z -= 2
                if nm.t == "operator":
                    return
                close = pair[base_i + first_paren]
                if close != -1:
                    mn, mx = param_range(toks, pair, base_i + first_paren, close)
                    full = "::".join(scope + qual + [nm.t])
                    # Type x(args); inside a namespace is a variable: treat as function anyway (harmless)
                    idx.add_func(full, mn, mx, self.file, nm.line)
                    if st is not None:
                        ret = [t for t in decl[: first_paren - 1] if t.t not in TYPE_WORDS]
                        st.methods.setdefault(nm.t, []).append((mn, mx, ret))
                        st.liberal.add(nm.t)
                return
        # variable / field declarators
        ids = decl
        if st is not None:
            if ids and ids[0].t in ("friend", "using", "static_assert"):
                return
            parts = split_commas(toks, pair, base_i, base_i + n)
            for pi, part in enumerate(parts):
                # strip initialiser
                cut = len(part)
                depth = 0
                for z, t in enumerate(part):
                    if t.k == "p" and t.t in "=[{:" and (t.t != ":" or True):
                        cut = z
                        break
                head = part[:cut]
                names = [t for t in head if t.k == "id" and t.t not in TYPE_WORDS]
                if not names:
                    continue
                nm = names[-1]
                if pi == 0:
                    typ = [t for t in head if t is not nm and t.t not in TYPE_WORDS]
                else:
                    typ = list(parts[0][: max(0, len(parts[0]) - 1)]) if False else []
                st.members[nm.t] = [t.t for t in typ] if pi == 0 else []
                idx.symbols.add("::".join(scope + [nm.t]))
        else:
            names = [t for t in decl if t.k == "id" and t.t not in TYPE_WORDS]
            cut = len(decl)
            for z, t in enumerate(decl):
                if t.k == "p" and t.t in "=[{":
                    cut = z
                    break
            head = [t for t in decl[:cut] if t.k == "id" and t.t not in TYPE_WORDS]
            if head:
                idx.symbols.add("::".join(scope + [head[-1].t]))


def build_index(repo, report):
    idx = Index()
    srcs = {}
    files = sorted((repo / "src").glob("*.hpp")) + sorted((repo / "src").glob("*.cpp"))
    port_files = {repo / p["file"] for p in PORTS.values()} | {repo / LINUX_FILE}
    for f in files:
        if f in port_files or f.name in ("main.cpp", "launcher.cpp") or CROSS_PLATFORM_EXCLUDE.search(f.name):
            continue
        s = Source(f, "src/" + f.name)
        srcs[f.name] = s
        if s.pair_errors:
            report.note("shared header %s has unbalanced brackets (line %d): its declarations may be incomplete" % (f.name, s.pair_errors[0][0]))
        try:
            DeclParser(s, idx).parse(0, len(s.toks), [], "ns", None)
        except Exception as e:  # a header the parser cannot read must not stop the run
            report.note("could not parse %s: %s" % (f.name, e))
    return idx, srcs


# ----------------------------------------------------------------------------------------------------------------
# C: structure
# ----------------------------------------------------------------------------------------------------------------


def check_structure(src, report, is_objc):
    d = src.display
    for line, msg in src.lex_errors:
        report.error(d, line, "struct", msg)
    for line, msg in src.pair_errors:
        report.error(d, line, "struct", msg)
    if src.pair_errors:
        for line, msg in src.indent_hints:
            report.warn(d, line, "struct", "indentation hint: " + msg)
    # conflict markers
    for n, text in enumerate(src.text.split("\n"), 1):
        if re.match(r"(<{7}|>{7})( |$)", text) or re.match(r"={7}$", text):
            report.error(d, n, "conflict", "leftover merge conflict marker: " + text[:40])
    # preprocessor balance
    stack = []
    for line, dtext in src.directives:
        m = re.match(r"#\s*(\w+)", dtext)
        if not m:
            continue
        w = m.group(1)
        if w in ("if", "ifdef", "ifndef"):
            stack.append((line, w))
        elif w in ("else", "elif", "elifdef", "elifndef"):
            if not stack:
                report.error(d, line, "preproc", "#%s without a matching #if" % w)
        elif w == "endif":
            if not stack:
                report.error(d, line, "preproc", "#endif without a matching #if")
            else:
                stack.pop()
    for line, w in stack:
        report.error(d, line, "preproc", "#%s is never closed by #endif" % w)
    # Objective-C scope: walk the braces with a scope stack
    toks, pair = src.toks, src.pair
    scope = []  # entries: ('namespace'|'block', line)
    objc = None
    for i, t in enumerate(toks):
        if t.k == "at":
            w = t.t
            if w in ("@interface", "@implementation", "@protocol"):
                if w == "@protocol" and i + 1 < len(toks) and toks[i + 1].t == "(":
                    continue
                if w == "@protocol":
                    j = i + 2
                    if j < len(toks) and toks[j].t in (";", ","):
                        continue  # forward declaration @protocol A;
                if not is_objc:
                    report.error(d, t.line, "objc-scope", "%s in a C++ file" % w)
                    continue
                if objc is not None:
                    report.error(d, t.line, "objc-scope", "%s inside %s opened at line %d (missing @end?)" % (w, objc[0], objc[1]))
                    objc = None
                if scope:
                    kinds = ", ".join("%s (line %d)" % s for s in scope)
                    report.error(d, t.line, "objc-scope", "%s must be at global scope but is inside %s" % (w, kinds))
                objc = (w, t.line, len(scope))
            elif w == "@end":
                if objc is None:
                    report.error(d, t.line, "objc-scope", "@end without @interface/@implementation/@protocol")
                else:
                    if len(scope) != objc[2]:
                        report.error(d, t.line, "objc-scope", "@end while %d brace(s) opened inside %s (line %d) are still open" % (len(scope) - objc[2], objc[0], objc[1]))
                    objc = None
            continue
        if t.k == "p" and t.t == "{":
            # classify: namespace / extern "C" / other
            j = i - 1
            kind = "block"
            while j >= 0 and toks[j].t not in (";", "{", "}"):
                if toks[j].k == "id" and toks[j].t == "namespace":
                    kind = "namespace"
                if toks[j].t == ")":
                    break
                j -= 1
            if kind == "block" and i >= 2 and toks[i - 1].k == "str" and toks[i - 2].t == "extern":
                kind = "extern"
            scope.append((kind, t.line))
        elif t.k == "p" and t.t == "}":
            if scope:
                scope.pop()
    if objc is not None:
        report.error(d, objc[1], "objc-scope", "%s is never closed by @end" % objc[0])
    # extern "C" is not a namespace for the purposes of the rule above: re-run the cheap check for it
    if is_objc:
        check_objc_selectors(src, report)


OBJC_ROOT_METHODS = {"init", "alloc", "new", "class", "superclass", "self", "copy", "mutableCopy", "description", "hash", "isEqual", "isKindOfClass",
                     "isMemberOfClass", "respondsToSelector", "performSelector", "retain", "release", "autorelease", "dealloc", "debugDescription",
                     "conformsToProtocol", "retainCount", "zone", "isProxy", "performSelectorOnMainThread", "performSelectorInBackground",
                     "valueForKey", "setValue", "observeValueForKeyPath", "addObserver", "removeObserver", "willChangeValueForKey",
                     "didChangeValueForKey", "forwardingTargetForSelector", "doesNotRecognizeSelector", "methodForSelector",
                     "instanceMethodForSelector", "load", "initialize", "mutableArrayValueForKey", "setNilValueForKey"}


def check_objc_selectors(src, report):
    """Duplicate method definitions inside one @implementation; [self sel] to selectors nobody in the file defines."""
    toks, d = src.toks, src.display
    impls = {}  # class name -> {selector: line}
    iface = {}  # class name -> superclass
    declared = defaultdict(set)  # class name -> selectors declared in any @interface/category/@implementation
    cur = None
    i, n = 0, len(toks)
    while i < n:
        t = toks[i]
        if t.k == "at" and t.t in ("@interface", "@implementation") and i + 1 < n and toks[i + 1].k == "id":
            name = toks[i + 1].t
            cat = None
            j = i + 2
            sup = None
            if t.t == "@interface" and j < n and toks[j].t == ":" and j + 1 < n:
                sup = toks[j + 1].t
            if j < n and toks[j].t == "(" and src.pair[j] != -1:
                cat = "".join(x.t for x in toks[j + 1: src.pair[j]])
            if t.t == "@interface" and sup and not cat:
                iface[name] = sup
            cur = (t.t, name)
            i = j
            continue
        if t.k == "at" and t.t == "@end":
            cur = None
            i += 1
            continue
        if cur and t.k == "p" and t.t in ("-", "+") and i + 1 < n and toks[i + 1].t == "(" and (i == 0 or toks[i - 1].t in (";", "}", "{", ")", ">") or toks[i - 1].k == "at" or toks[i - 1].k == "id" or True):
            # method head at statement start: '-' '(' type ')' name [':' '(' type ')' arg [label ':' ...]]
            prev = toks[i - 1] if i else None
            if prev is not None and prev.k == "p" and prev.t not in (";", "}", "{", ")", ">", ":"):
                i += 1
                continue
            j = src.pair[i + 1] + 1 if src.pair[i + 1] != -1 else i + 2
            sel = []
            ok = False
            while j < n:
                if toks[j].k == "id":
                    if j + 1 < n and toks[j + 1].t == ":":
                        sel.append(toks[j].t + ":")
                        j += 2
                        if j < n and toks[j].t == "(" and src.pair[j] != -1:
                            j = src.pair[j] + 1
                        if j < n and toks[j].k == "id":
                            j += 1
                        continue
                    if not sel:
                        sel.append(toks[j].t)
                        j += 1
                        continue
                    break
                if toks[j].t == ":" :  # unnamed label  ': (type)arg'
                    sel.append(":")
                    j += 1
                    if j < n and toks[j].t == "(" and src.pair[j] != -1:
                        j = src.pair[j] + 1
                    if j < n and toks[j].k == "id":
                        j += 1
                    continue
                break
            if sel and j < n and toks[j].t in ("{", ";"):
                s = "".join(sel)
                kind = toks[i].t
                declared[cur[1]].add(s)
                if cur[0] == "@implementation" and toks[j].t == "{":
                    key = (cur[1], kind + s)
                    if key in impls:
                        report.error(d, toks[i].line, "objc-selector", "method %s%s is defined twice in @implementation %s (first at line %d)" % (kind, s, cur[1], impls[key]))
                    else:
                        impls[key] = toks[i].line
                i = j
                continue
        if cur and t.k == "at" and t.t == "@property":
            # @property (...) type name;  -> accessor selectors
            j = i + 1
            while j < n and toks[j].t != ";":
                j += 1
            ids = [x.t for x in toks[i:j] if x.k == "id"]
            if ids:
                declared[cur[1]].add(ids[-1])
                declared[cur[1]].add("set" + ids[-1][:1].upper() + ids[-1][1:] + ":")
            for x in toks[i:j]:
                if x.k == "id" and x.t in ("getter", "setter") and False:
                    pass
            # getter=/setter= names
            for z in range(i, j):
                if toks[z].t in ("getter", "setter") and z + 2 < j and toks[z + 1].t == "=":
                    declared[cur[1]].add(toks[z + 2].t + (":" if toks[z].t == "setter" else ""))
            i = j
            continue
        i += 1
    # [self sel ...] inside an @implementation whose class derives from NSObject only
    cur = None
    for i, t in enumerate(toks):
        if t.k == "at" and t.t == "@implementation" and i + 1 < n and toks[i + 1].k == "id":
            cur = toks[i + 1].t
            continue
        if t.k == "at" and t.t == "@end":
            cur = None
            continue
        if not cur or iface.get(cur) != "NSObject":
            continue
        if t.k == "p" and t.t == "[" and i + 2 < n and toks[i + 1].t == "self" and toks[i + 2].k == "id" and src.pair[i] != -1:
            # selector parts: first ident; then 'label:' pairs at depth 1
            sel = []
            j = i + 2
            close = src.pair[i]
            first = True
            ok = True
            while j < close:
                tk = toks[j]
                if tk.k == "p" and tk.t in OPEN and src.pair[j] != -1:
                    j = src.pair[j] + 1
                    continue
                if tk.k == "id" and j + 1 < close and toks[j + 1].t == ":" and (first or toks[j - 1].k in ("id", "num", "str", "chr") or toks[j - 1].t in (")", "]", ">", "*", "&")):
                    sel.append(tk.t + ":")
                    j += 2
                    first = False
                    continue
                if first and tk.k == "id" and j == i + 2:
                    # no-arg selector, e.g. [self reload]; but "[self foo:x]" handled above
                    if not (j + 1 < close and toks[j + 1].t == ":"):
                        sel.append(tk.t)
                        break
                j += 1
            s = "".join(sel)
            if not s:
                continue
            if s in declared[cur] or s.rstrip(":") in OBJC_ROOT_METHODS or s.split(":")[0] in OBJC_ROOT_METHODS:
                continue
            # categories/extensions of the same class are collected in `declared` under the class name
            report.warn(d, t.line, "objc-selector", "[self %s] in @implementation %s: no method of that name is declared anywhere in this file" % (s, cur))


# ----------------------------------------------------------------------------------------------------------------
# B: calls into shared code, members of shared structs
# ----------------------------------------------------------------------------------------------------------------


def fits(overloads, n):
    return any(mn <= n and (mx is None or n <= mx) for mn, mx, *_ in overloads)


def sig_text(overloads):
    out = []
    for mn, mx, *_ in overloads:
        out.append("%d" % mn if mx == mn else ("%d+" % mn if mx is None else "%d-%d" % (mn, mx)))
    return ", ".join(sorted(set(out)))


def call_args(src, popen):
    pclose = src.pair[popen]
    if pclose == -1:
        return None
    parts = split_commas(src.toks, src.pair, popen + 1, pclose)
    if len(parts) == 1 and not parts[0]:
        return 0
    return len(parts)


def defined_in_file(src):
    """Names the port file defines itself (functions, lambdas, variables, members): never checked against shared code."""
    toks = src.toks
    names = set()
    n = len(toks)
    for i, t in enumerate(toks):
        if t.k != "id" or i == 0 or i + 1 >= n:
            continue
        nxt = toks[i + 1].t
        if nxt not in ("(", "=", ";", "{", ",", ")", "[", ":"):
            continue
        p = toks[i - 1]
        if p.t == "::" and nxt == "(" and i >= 2 and toks[i - 2].k == "id":
            names.add(t.t)  # out-of-line member definition  Class::name(
            continue
        if p.t in (".", "->", "::", "@"):
            continue
        if (p.k == "id" and p.t not in KEYWORDS_BEFORE_CALL) or p.t in (">", "&", "*", "&&"):
            names.add(t.t)
        elif p.k == "p" and p.t == ")" and False:
            pass
    return names


def resolve_qualified(chain, idx, aliases):
    """chain: ['port', 'apply_setting'] -> candidate qualified names present in the index."""
    first = chain[0]
    exp = aliases.get(first)
    parts = (exp.split("::") if exp else [first]) + chain[1:]
    parts = [p for p in parts if p]
    q = "::".join(parts)
    cands = [k for k in idx.funcs if k == q or k.endswith("::" + q)]
    return q, parts, cands


def check_calls(src, idx, report, local_structs):
    toks, pair, d = src.toks, src.pair, src.display
    n = len(toks)
    aliases = dict(idx.aliases)
    # namespace aliases of the port file: namespace fc = horeyeus::favicon_cache;
    for i, t in enumerate(toks):
        if t.k == "id" and t.t == "namespace" and i + 3 < n and toks[i + 1].k == "id" and toks[i + 2].t == "=":
            j = i + 3
            parts = []
            while j < n and toks[j].t != ";":
                parts.append(toks[j].t)
                j += 1
            aliases[toks[i + 1].t] = "".join(parts)
    own = defined_in_file(src)
    ns_roots = {q.split("::")[0] for q in idx.namespaces} | {q for q in idx.namespaces}
    shared_ns = set(idx.namespaces)
    short_ns = {q.split("::")[-1] for q in shared_ns}
    # simple-name free functions of shared headers: name -> overloads (only namespace-scope entries)
    by_simple = defaultdict(list)
    for q, ov in idx.funcs.items():
        parent = q.rsplit("::", 1)[0] if "::" in q else ""
        if parent in idx.structs_by_qual:
            continue
        by_simple[q.rsplit("::", 1)[-1]].extend(ov)
    method_names = {m for st in idx.structs_by_qual.values() for m in st.methods}
    ignored = src.ignores
    for i, t in enumerate(toks):
        if t.k != "id" or i + 1 >= n or toks[i + 1].t != "(" or pair[i + 1] == -1:
            continue
        if t.t in NOT_FUNC_NAMES or t.t in KEYWORDS_BEFORE_CALL:
            continue
        # qualifier chain
        chain = [t.t]
        j = i
        while j >= 2 and toks[j - 1].t == "::" and toks[j - 2].k == "id":
            chain.insert(0, toks[j - 2].t)
            j -= 2
        leading = toks[j - 1].t if j >= 1 else ""
        if leading in (".", "->", "@"):
            continue
        if leading == "::" and j >= 1 and (j < 2 or toks[j - 2].k != "id"):
            leading = ""
        # declaration, not a call: "Type name(" / "Type* name(" / "Type& name(" / "> name("
        prev = toks[j - 1] if j >= 1 else None
        if prev is not None and ((prev.k == "id" and prev.t not in KEYWORDS_BEFORE_CALL and prev.t not in ("case",)) or prev.t in (">", "*", "&", "&&", "~")):
            continue
        n_args = call_args(src, i + 1)
        if n_args is None:
            continue
        name = t.t
        if name in ignored:
            continue
        if len(chain) > 1:
            q, parts, cands = resolve_qualified(chain, idx, aliases)
            if parts[0] in ("std", "this", "self") or parts[0] in local_structs:
                continue
            if cands:
                report.stats[d + " calls"] += 1
                ov = [o for c in cands for o in idx.funcs[c]]
                if not fits(ov, n_args):
                    report.error(d, t.line, "call-args", "%s called with %d argument(s); declared with %s (%s)" % (
                        "::".join(chain), n_args, sig_text(ov), ", ".join(sorted({"%s:%d" % (o[2], o[3]) for o in ov})[:2])))
                continue
            # no function of that name: is the qualifier a shared namespace (or struct) that does not have it?
            qual_only = "::".join(parts[:-1])
            ns_hit = any(s == qual_only or s.endswith("::" + qual_only) for s in shared_ns | set(idx.structs_by_qual))
            known_sym = any(s == q or s.endswith("::" + q) for s in idx.symbols)
            if ns_hit and not known_sym and name not in own and parts[0] != "horeyeus" or (ns_hit and not known_sym and parts[0] == "horeyeus" and name not in own and len(parts) == 2 and not local_has(src, name)):
                report.error(d, t.line, "call-unknown", "%s: the shared headers declare no function '%s' in '%s'" % ("::".join(chain), name, qual_only))
            continue
        # unqualified: only snake_case project names that the file does not define itself
        if "_" not in name or name.startswith("_") or name in own or name.endswith("_s") or name.endswith("_r"):
            continue
        ov = by_simple.get(name)
        if not ov or name in method_names:
            continue
        if name in idx.structs:
            continue
        report.stats[d + " calls"] += 1
        if not fits(ov, n_args):
            report.error(d, t.line, "call-args", "%s called with %d argument(s); declared with %s (%s)" % (
                name, n_args, sig_text(ov), ", ".join(sorted({"%s:%d" % (o[2], o[3]) for o in ov})[:2])))


def local_has(src, name):
    return any(t.k == "id" and t.t == name and i > 0 and src.toks[i - 1].t not in (".", "->", "::") and i + 1 < len(src.toks) and src.toks[i + 1].t in ("(", "=") and i > 1 and (src.toks[i - 1].k == "id" or src.toks[i - 1].t in ("&", "*", ">")) for i, t in enumerate(src.toks))


def type_name(type_toks):
    """Simple struct name when the type tokens are just [qualifiers::]Name[&*]; else None."""
    ids = [t for t in type_toks if t not in ("const", "&", "*", "&&", "volatile", "struct", "class", "static", "inline", "constexpr", "mutable")]
    # remove qualifier prefix "a :: b ::"
    out = []
    for t in ids:
        out.append(t)
    names = [t for t in out if t not in ("::",)]
    if not names:
        return None
    if any(re.match(r"^\W+$", t) for t in out if t != "::"):
        return None
    return names[-1] if re.match(r"^[A-Za-z_]\w*$", names[-1]) else None


def check_members(src, idx, report, own_structs, port_label):
    """Member accesses `var.member` / `var->member` on variables whose declared type is a shared or port-local struct."""
    toks, pair, d = src.toks, src.pair, src.display
    n = len(toks)
    structs = dict(idx.structs)
    for k, v in own_structs.items():
        if k in structs:
            m = Struct(v.qual, v.name, v.kind, v.line, v.src)
            m.merge(structs[k])
            m.merge(v)
            m.bases = list(v.bases)
            structs[k] = m
        else:
            structs[k] = v
    # variable declarations: [const] [ns::]Type [&|*] name followed by ; = ( { , ) :
    # events[var] = [(token index, type name or None)]; a use takes the nearest declaration above it (any type, so a
    # same-named variable of an unrelated type in another function makes the use unknown instead of wrong).
    events = defaultdict(list)
    for i, t in enumerate(toks):
        if t.k != "id" or i < 2 or i + 1 >= n or toks[i + 1].t not in (";", "=", "(", "{", ",", ")", ":", "[", "in"):
            continue
        if toks[i - 1].t in (".", "->", "::", "@"):
            continue
        j = i - 1
        while j >= 0 and toks[j].t in ("&", "*", "&&", "const"):
            j -= 1
        if j < 0:
            continue
        p = toks[j]
        if j == i - 1 and p.k == "p" and p.t not in (">",):
            # ObjC "(Type*)name" parameter: ')' preceded by [*] ident '(' that follows a selector label or - / +
            if p.t == ")" and pair[j] != -1:
                o = pair[j]
                inner = [x for x in toks[o + 1:j] if x.t not in ("*", "const")]
                before = toks[o - 1].t if o else ""
                if len(inner) == 1 and inner[0].k == "id" and (before in (":", "-", "+") or (toks[o - 1].k == "id" and o >= 2 and toks[o - 2].t in ("-", "+", ":"))):
                    events[t.t].append((i, inner[0].t))
            continue
        if p.k == "id" and (p.t in KEYWORDS_BEFORE_CALL or p.t in ("default", "typename", "namespace", "using")):
            continue
        if p.k == "id":
            events[t.t].append((i, p.t))
        elif p.t == ">":
            events[t.t].append((i, None))
    for i, t in enumerate(toks):
        if t.k != "id":
            continue
        if t.t == "impl" and "Impl" in structs and (i == 0 or toks[i - 1].t not in ("::", "@")) and i + 1 < n and toks[i + 1].t in (".", "->"):
            ty = "Impl"  # BrowserApp::Impl: reached as impl-> / self.impl->
        elif t.t in events:
            if i and toks[i - 1].t in ("::", ".", "->", "@"):
                continue  # a member of something else, not the variable
            ev = [e for e in events[t.t] if e[0] <= i]
            if not ev:
                continue
            ty = ev[-1][1]
            if ty is None or ty not in structs:
                continue
        else:
            continue
        cur = structs.get(ty)
        j = i + 1
        while cur is not None and j + 1 < n and toks[j].t in (".", "->") and toks[j + 1].k == "id":
            m = toks[j + 1]
            if m.t in src.ignores:
                break
            report.stats[d + " members"] += 1
            if not has_member(cur, m.t, structs):
                if cur.complete or True:
                    sev_all = known_complete(cur, structs)
                    if sev_all:
                        report.error(d, m.line, "member-unknown", "%s has no member '%s' (variable '%s' of type %s, declared in %s:%d)" % (
                            cur.name, m.t, t.t, cur.name, cur.src, cur.line))
                break
            # follow the chain through a data member of a known struct type, or a method's return type
            nxt = None
            if toks[j + 2].t == "(" if j + 2 < n else False:
                if pair[j + 2] != -1:
                    ov = [o for ms in methods_of(cur, m.t, structs) for o in ms]
                    cnt = call_args(src, j + 2)
                    if ov and cnt is not None and not fits(ov, cnt) and known_complete(cur, structs) and cur.src.startswith("src/") and not cur.src.endswith(PORTS[port_label]["file"].split("/")[-1]):
                        report.error(d, m.line, "call-args", "%s.%s called with %d argument(s); declared with %s" % (t.t, m.t, cnt, sig_text(ov)))
                    rets = {type_name([x.t for x in o[2]]) for o in ov}
                    if len(rets) == 1 and None not in rets:
                        nxt = next(iter(rets))
                    j = pair[j + 2]
            else:
                ty = member_type(cur, m.t, structs)
                nxt = type_name(ty) if ty else None
            cur = structs.get(nxt) if nxt else None
            j += 2


def has_member(st, name, structs, depth=0):
    if name in st.members or name in st.methods or name in st.liberal or name == st.name:
        return True
    if depth > 6:
        return True
    for b in st.bases:
        bs = structs.get(b)
        if bs is None:
            return True  # unknown base: it may have the member
        if has_member(bs, name, structs, depth + 1):
            return True
    return False


def known_complete(st, structs, depth=0):
    if depth > 6:
        return False
    for b in st.bases:
        bs = structs.get(b)
        if bs is None or not known_complete(bs, structs, depth + 1):
            return False
    return st.kind != "union" and st.complete


def member_type(st, name, structs, depth=0):
    if name in st.members and st.members[name]:
        return st.members[name]
    if depth > 6:
        return None
    for b in st.bases:
        bs = structs.get(b)
        if bs:
            r = member_type(bs, name, structs, depth + 1)
            if r:
                return r
    return None


def methods_of(st, name, structs, depth=0):
    out = []
    if name in st.methods:
        out.append(st.methods[name])
    if depth <= 6:
        for b in st.bases:
            bs = structs.get(b)
            if bs:
                out.extend(methods_of(bs, name, structs, depth + 1))
    return out


# ----------------------------------------------------------------------------------------------------------------
# A: parity
# ----------------------------------------------------------------------------------------------------------------


def string_set(src):
    return {t.t for t in src.toks if t.k == "str"}


def first_line_of_string(src, text):
    for t in src.toks:
        if t.k == "str" and t.t == text:
            return t.line
    return 1


def parse_actions(repo):
    text = (repo / "src/keybinds.hpp").read_text()
    m = re.search(r"actions\(\)\s*\{(.*?)return k;", text, re.S)
    ids = re.findall(r'\{\s*"([a-z_]+)"\s*,\s*"', m.group(1)) if m else []
    return ids


def parse_messages(repo):
    text = (repo / "src/page_messages.hpp").read_text()
    m = re.search(r"all\(\)\s*\{(.*?)return list;", text, re.S)
    out = []
    flags = {"kLinux": 1, "kMac": 2, "kWindows": 4, "kAll": 7}
    for name, fl in re.findall(r'\{\s*"([^"]+)"\s*,\s*((?:k\w+\s*\|?\s*)+)\}', m.group(1) if m else ""):
        out.append((name, sum(flags[f] for f in re.findall(r"k\w+", fl))))
    return out


def dispatched_actions(src, ids):
    """(in_dispatcher, elsewhere): action id -> line. An action is dispatched when it is compared (==, !=, case,
    isEqualToString, compare, strcmp) with a string literal. The dispatcher is the innermost block holding at least half
    of all such comparisons; comparisons outside it are returned separately."""
    toks = src.toks
    ids = set(ids)
    n = len(toks)
    hits = []  # (token index, id)
    for i, t in enumerate(toks):
        if t.k != "str" or t.t not in ids:
            continue
        prev = toks[i - 1].t if i else ""
        nxt = toks[i + 1].t if i + 1 < n else ""
        prev2 = toks[i - 2].t if i > 1 else ""
        if prev in ("==", "!=") or nxt in ("==", "!=") or prev == "case":
            hits.append((i, t.t))
        elif prev == "(" and prev2 in ("compare", "strcmp", "equals", "find", "rfind"):
            hits.append((i, t.t))
        elif prev == ":" and prev2 in ("isEqualToString", "isEqual"):
            hits.append((i, t.t))
    # enclosing blocks per token
    stack, encl = [], {}
    wanted = {i for i, _ in hits}
    for i, t in enumerate(toks):
        if t.k == "p" and t.t == "{":
            stack.append(i)
        elif t.k == "p" and t.t == "}" and stack:
            stack.pop()
        if i in wanted:
            encl[i] = list(stack)
    count = defaultdict(int)
    for i, _ in hits:
        for b in encl[i]:
            count[b] += 1
    block = None
    for b, c in sorted(count.items(), key=lambda kv: -kv[0]):  # innermost (latest opener) first
        if c * 2 >= len(hits) and c >= 5:
            block = b
            break
    inside, outside = {}, {}
    for i, a in hits:
        (inside if block is not None and block in encl[i] else outside).setdefault(a, toks[i].line)
    return inside, outside


def linux_routes(lin):
    toks = lin.toks
    n = len(toks)
    start = None
    for i, t in enumerate(toks):
        if t.k == "id" and t.t == "on_horeyeus_scheme" and i + 1 < n and toks[i + 1].t == "(" and i >= 2 and toks[i - 1].t == "::":
            # definition: followed by '{' after the parameter list
            c = lin.pair[i + 1]
            if c != -1 and c + 1 < n and toks[c + 1].t == "{":
                start = c + 1
                break
    routes = {}
    if start is None:
        return routes
    end = lin.pair[start] if lin.pair[start] != -1 else n
    for i in range(start, end):
        if toks[i].k == "id" and toks[i].t == "host" and i + 2 < end and toks[i + 1].t == "==" and toks[i + 2].k == "str":
            v = toks[i + 2].t
            if v:
                routes.setdefault(v, toks[i + 2].line)
        # uri.rfind("horeyeus://x", 0)
    return routes


def port_serves(src, route):
    toks = src.toks
    n = len(toks)
    pat = "horeyeus://" + route
    for i, t in enumerate(toks):
        if t.k != "str":
            continue
        if t.t == route and i >= 2 and (toks[i - 1].t == "==" and toks[i - 2].t in ("host", "h", "name", "page") or (toks[i - 1].t == ":" and toks[i - 2].t == "isEqualToString")):
            return True
        if t.t == route and i >= 1 and toks[i - 1].t == "==" and i >= 2 and toks[i - 2].k == "id" and "host" in toks[i - 2].t:
            return True
        if t.t.startswith(pat) and (len(t.t) == len(pat) or t.t[len(pat)] in "/?#"):
            prev = toks[i - 1].t if i else ""
            nxt = toks[i + 1].t if i + 1 < n else ""
            # comparison / prefix test: u == "horeyeus://x/", u.find("horeyeus://x") == 0, rfind(..., 0) == 0, hasPrefix
            if prev in ("==", "!=") or nxt in ("==", "!="):
                return True
            if prev == "(" and i >= 2 and toks[i - 2].t in ("find", "rfind", "starts_with", "compare", "hasPrefix", "isEqualToString"):
                return True
            if prev == ":" and i >= 2 and toks[i - 2].t in ("hasPrefix", "isEqualToString"):
                return True
    # host-name tables: {"home", "settings", ...} compared through a helper cannot be told apart; also accept
    # `host == "x"` split over a macro-free form: tok sequence  host == "x"
    for i, t in enumerate(toks):
        if t.k == "id" and t.t == "host" and i + 2 < n and toks[i + 1].t == "==" and toks[i + 2].k == "str" and toks[i + 2].t == route:
            return True
    return False


def linux_cfg_fields(lin):
    """cfg_* message -> [(field, line)] for the branches of the Linux message handler."""
    toks, pair = lin.toks, lin.pair
    n = len(toks)
    out = {}
    for i, t in enumerate(toks):
        if t.k != "str" or not t.t.startswith("cfg_"):
            continue
        # msg.rfind("cfg_x:", 0) == 0   |   msg == "cfg_x"
        ok = (i >= 2 and toks[i - 1].t == "(" and toks[i - 2].t == "rfind") or (i >= 1 and toks[i - 1].t == "==")
        if not ok:
            continue
        # the branch body: first '{' after the closing ')' of the enclosing 'if ('
        j = i
        while j < n and toks[j].t != "{":
            if toks[j].t == ";":
                break
            j += 1
        if j >= n or toks[j].t != "{" or pair[j] == -1 or j - i > 60:
            continue
        fields = []
        for k in range(j, pair[j]):
            if toks[k].k == "id" and toks[k].t in ("config_", "config", "cfg") and k + 3 < n and toks[k + 1].t in (".", "->") and toks[k + 2].k == "id":
                # config_.field = ...  (also config_.field.sub = ...)
                m = k + 3
                while m + 1 < n and toks[m].t == "." and toks[m + 1].k == "id":
                    m += 2
                if toks[m].t in ("=", "+=", "-=") or (toks[m].t == "." and False):
                    fields.append((toks[k + 2].t, toks[k + 2].line))
        name = t.t
        out.setdefault(name, []).extend(fields)
    return out


def port_touches_field(src, extra_srcs, field):
    for s in [src] + extra_srcs:
        toks = s.toks
        for i, t in enumerate(toks):
            if t.k == "id" and t.t == field and i and toks[i - 1].t in (".", "->"):
                return True
    return False


def check_parity(repo, srcs, ports, lin, report, which):
    actions = parse_actions(repo)
    messages = parse_messages(repo)
    route_map = linux_routes(lin)
    cfgf = linux_cfg_fields(lin)
    pc = srcs.get("port_common.hpp")
    all_msg_names = {m for m, _ in messages}
    for key in which:
        port = PORTS[key]
        src = ports[key]
        d = src.display
        # --- keybind actions
        inside, outside = dispatched_actions(src, actions)
        for a in actions:
            if a in src.ignores or a in inside:
                continue
            if a in outside:
                if inside:
                    report.warn(d, outside[a], "action-missing", "keybind action '%s' is compared only outside the main dispatcher (a block with %d other actions); check it is really run" % (a, len(inside)))
                continue
            report.error(d, 1, "action-missing", "keybind action '%s' (keybinds.hpp) is not dispatched in the %s port; dispatch it or add `// port-check: hidden %s`" % (a, port["label"], a))
        # --- page messages
        strs = string_set(src)
        shared_strs = set()
        if pc and "apply_setting(" in {t.t for t in src.toks if t.k == "id"} | set():
            pass
        uses_shared = any(t.k == "id" and t.t == "apply_setting" for t in src.toks)
        if uses_shared and pc:
            shared_strs = string_set(pc)
        data_cmd = any(t.k == "id" and t.t == "data_command" for t in src.toks)
        vault_prefix = "vault_" in strs
        for name, flags in messages:
            handled = name in strs or name in shared_strs or (name.rstrip(":") in strs)
            if name in ("save_all_session", "remove_trackers", "clear_cookies", "purge_cache") and data_cmd:
                handled = True
            if name.startswith("vault_") and vault_prefix:
                handled = True
            wanted = bool(flags & port["bit"])
            if wanted and not handled and name not in src.ignores:
                report.error(d, 1, "message-missing", "page message '%s' is flagged for %s in page_messages.hpp but %s has no handler for it" % (name, port["label"], os.path.basename(port["file"])))
            if not wanted and name in strs and name not in src.ignores:
                report.warn(d, first_line_of_string(src, name), "message-extra", "%s handles '%s' although page_messages.hpp does not flag it for %s (flag it, or remove the handler)" % (os.path.basename(port["file"]), name, port["label"]))
        # --- routes
        for route, line in sorted(route_map.items()):
            if route in src.ignores:
                continue
            if not port_serves(src, route):
                report.warn(d, 1, "route-missing", "the Linux port serves horeyeus://%s/ (browser_ui.cpp:%d) but the %s port does not" % (route, line, port["label"]))
        # --- cfg fields
        for name, fields in sorted(cfgf.items()):
            flags = dict(messages).get(name)
            if flags is None or not (flags & port["bit"]):
                continue
            for field, line in sorted(set(fields)):
                if field in src.ignores:
                    continue
                if not port_touches_field(src, [pc] if pc else [], field):
                    report.warn(d, 1, "cfg-field", "Linux handler for '%s' writes config.%s (browser_ui.cpp:%d); the %s port never uses that field" % (name, field, line, port["label"]))
        # --- shared builders the Linux port calls and this one does not
        lin_calls = shared_builder_calls(lin, srcs)
        mine = {t.t for t in src.toks if t.k == "id"}
        for fn, line in sorted(lin_calls.items()):
            if fn not in mine and fn not in src.ignores:
                report.warn(d, 1, "shared-unused", "Linux calls %s (browser_ui.cpp:%d); the %s port does not" % (fn, line, port["label"]))




def shared_builder_calls(lin, srcs):
    """Names of build_*_html/_svg style builders (declared in cross-platform shared headers) that Linux calls."""
    declared = {}
    for fname, s in srcs.items():
        if not fname.endswith(".hpp") or CROSS_PLATFORM_EXCLUDE.search(fname):
            continue
        toks = s.toks
        for i, t in enumerate(toks):
            if t.k == "id" and i + 1 < len(toks) and toks[i + 1].t == "(" and re.match(r"^build_\w+_(html|svg|css)$|^build_\w+$", t.t) and i and toks[i - 1].k in ("id",) :
                declared[t.t] = fname
    out = {}
    toks = lin.toks
    for i, t in enumerate(toks):
        if t.k == "id" and t.t in declared and i + 1 < len(toks) and toks[i + 1].t == "(" and not (i and toks[i - 1].t in (".", "->")):
            out.setdefault(t.t, t.line)
    return out


# ----------------------------------------------------------------------------------------------------------------
# D: real compiler
# ----------------------------------------------------------------------------------------------------------------

WRL_SHIM = {
    "EventToken.h": """#pragma once
// port-check shim: mingw lacks EventToken.h; the struct is the documented layout.
#ifndef HOREYEUS_PORT_CHECK_EVENT_TOKEN
#define HOREYEUS_PORT_CHECK_EVENT_TOKEN
typedef struct EventRegistrationToken { __int64 value; } EventRegistrationToken;
#endif
""",
    "wrl.h": """#pragma once
// port-check shim: wrl/client.h (ComPtr) comes from the toolchain; Callback<> is the only WRL piece the port uses besides
// Implements/RuntimeClass. The lambda's signature is still checked against the interface's Invoke().
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/implements.h>
""",
    "wrl/event.h": """#pragma once
#include <wrl/client.h>
#include <type_traits>
#include <utility>
#include <atomic>
namespace Microsoft { namespace WRL {
namespace shim {
template <typename I, typename F, typename M> struct Impl;
template <typename I, typename F, typename C, typename... A>
struct Impl<I, F, HRESULT (STDMETHODCALLTYPE C::*)(A...)> final : I {
    F f; std::atomic<ULONG> n{1};
    explicit Impl(F x) : f(std::move(x)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
        if (!p) return E_POINTER;
        if (r == __uuidof(I) || r == IID_IUnknown) { *p = static_cast<I*>(this); AddRef(); return S_OK; }
        *p = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++n; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG v = --n; if (!v) delete this; return v; }
    HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return f(a...); }
};
}
template <typename I, typename F> ComPtr<I> Callback(F f) {
    ComPtr<I> p; p.Attach(new shim::Impl<I, F, decltype(&I::Invoke)>(std::move(f))); return p;
}
}}
""",
    "wrl/implements.h": """#pragma once
#include <wrl/client.h>
#include <atomic>
#include <utility>
namespace Microsoft { namespace WRL {
enum RuntimeClassType { ClassicCom = 2 };
template <unsigned F> struct RuntimeClassFlags {};
template <typename F, typename... I> struct Implements : I... {};
template <typename F, typename... I> struct RuntimeClass : I... {
    std::atomic<ULONG> n{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** p) override { *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++n; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG v = --n; if (!v) delete this; return v; }
    virtual ~RuntimeClass() = default;
};
template <typename T, typename... A> ComPtr<T> Make(A&&... a) { ComPtr<T> p; p.Attach(new T(std::forward<A>(a)...)); return p; }
}}
""",
}


def webview2_version(repo):
    try:
        m = re.search(r"Microsoft\.Web\.WebView2/([0-9.]+)", (repo / ".github/workflows/release.yml").read_text())
        return m.group(1) if m else "1.0.2903.40"
    except OSError:
        return "1.0.2903.40"


def find_zig():
    """Command prefix for zig, or None."""
    env = os.environ.get("HOREYEUS_ZIG")
    if env:
        return env.split()
    w = shutil.which("zig")
    if w:
        return [w]
    for home in (CACHE_HOME, OLD_CACHE_HOME):
        py = home / "venv" / "bin" / "python"
        if py.exists():
            r = subprocess.run([str(py), "-m", "ziglang", "version"], capture_output=True, text=True)
            if r.returncode == 0:
                return [str(py), "-m", "ziglang"]
    return None


def find_wv2(version):
    for home in (CACHE_HOME, OLD_CACHE_HOME):
        for cand in (home / ("webview2-" + version), home / "sdk2903", home / "webview2", home / "sdk"):
            if (cand / "build/native/include/WebView2.h").exists():
                return cand / "build/native/include"
    return None


def find_shim():
    for home in (CACHE_HOME, OLD_CACHE_HOME):
        if (home / "shim" / "wrl.h").exists() or (home / "shim" / "wrl" / "event.h").exists():
            return home / "shim"
    return None


def setup_compiler(repo):
    version = webview2_version(repo)
    CACHE_HOME.mkdir(parents=True, exist_ok=True)
    print("toolchain directory: %s (outside the repository)" % CACHE_HOME)
    if find_zig() and (CACHE_HOME / "venv" / "bin" / "python").exists():
        print("zig: already installed in %s" % (CACHE_HOME / "venv"))
    else:
        print("zig: python3 -m venv + pip install ziglang (the PyPI wheel of the zig compiler, about 90 MB)")
        subprocess.run([sys.executable, "-m", "venv", str(CACHE_HOME / "venv")], check=True)
        subprocess.run([str(CACHE_HOME / "venv" / "bin" / "python"), "-m", "pip", "install", "--quiet", "ziglang"], check=True)
    wv = CACHE_HOME / ("webview2-" + version)
    if (wv / "build/native/include/WebView2.h").exists():
        print("WebView2 SDK %s: already present" % version)
    else:
        url = "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/" + version
        print("WebView2 SDK: downloading %s (headers + loader, same version as release.yml)" % url)
        req = urllib.request.Request(url, headers={"User-Agent": "port-check"})
        pkg = CACHE_HOME / ("webview2-%s.nupkg" % version)
        with urllib.request.urlopen(req, timeout=120) as r, open(pkg, "wb") as f:
            shutil.copyfileobj(r, f)
        wv.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(pkg) as z:
            z.extractall(wv)
    shim = CACHE_HOME / "shim"
    for name, text in WRL_SHIM.items():
        p = shim / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    print("shim headers (WRL Callback/Implements, EventToken) written to %s" % shim)
    print("done: run  python3 scripts/port_check.py --compile")


def _scratch_dir():
    """Compiler runs happen here so that no stray output (a.out, caches) can land in the repository."""
    CACHE_HOME.mkdir(parents=True, exist_ok=True)
    return CACHE_HOME


def with_lock(cmd, **kw):
    LOCK_FILE.parent.mkdir(parents=True, exist_ok=True)
    flock = shutil.which("flock")
    if flock:
        cmd = [flock, str(LOCK_FILE)] + cmd
    return subprocess.run(cmd, **kw)


def compile_windows(repo, report, display):
    zig = find_zig()
    ver = webview2_version(repo)
    wv = find_wv2(ver)
    shim = find_shim()
    missing = []
    if not zig:
        missing.append("a C++ compiler for the Windows target (zig c++, i.e. clang with mingw headers)")
    if not wv:
        missing.append("the WebView2 SDK headers (Microsoft.Web.WebView2 %s)" % ver)
    if not shim:
        missing.append("the WRL shim headers")
    if missing:
        report.note("compile (Windows): NOT RUN, missing " + "; ".join(missing) + ". One command installs all of it (no sudo, nothing in the repo): python3 scripts/port_check.py --setup-compiler")
        return False
    src = repo / PORTS["windows"]["file"]
    cmd = zig + ["c++", "-target", "x86_64-windows-gnu", "-std=c++20", "-fsyntax-only", "-ferror-limit=0", "-Wall",
                 "-Wno-unknown-pragmas", "-Wno-delete-non-abstract-non-virtual-dtor", "-Wno-unused-const-variable",
                 "-DWIN32", "-D_WINDOWS", "-o", os.devnull, "-I", str(repo / "src"), "-I", str(shim), "-I", str(wv), str(src)]
    t0 = time.time()
    r = with_lock(cmd, capture_output=True, text=True, cwd=str(_scratch_dir()))
    out = r.stdout + r.stderr
    n = 0
    for m in re.finditer(r"^(.+?):(\d+):(\d+): (fatal error|error|warning): (.*)$", out, re.M):
        path, line, col, sev, msg = m.groups()
        if "failed to rename" in msg or "unused during compilation" in msg:
            continue
        try:
            rel = os.path.relpath(path, repo)
        except ValueError:
            rel = path
        (report.error if "error" in sev else report.warn)(rel, int(line), "compile", msg)
        n += 1
    # zig prints "failed to rename ...obj" after -fsyntax-only (it still tries to cache an object): not a source problem
    rest = "\n".join(l for l in out.splitlines() if l.strip() and "failed to rename" not in l and "unused during compilation" not in l)
    if r.returncode != 0 and n == 0 and rest and "error" in rest:
        report.error(display, 1, "compile", "the compiler failed without a diagnostic line: " + rest[-300:])
    report.note("compile (Windows): zig c++ -fsyntax-only, x86_64-windows-gnu (clang + mingw headers, NOT MSVC), WebView2 SDK %s, WRL shim; %.1f s, %d diagnostic(s)" % (ver, time.time() - t0, n))
    return True


def compile_macos(repo, report):
    sdk = os.environ.get("HOREYEUS_MACOS_SDK")
    zig = find_zig()
    src = repo / PORTS["macos"]["file"]
    base = ["-std=c++20", "-I", str(repo / "src"), "-x", "objective-c++", "-fobjc-arc", "-fsyntax-only", "-ferror-limit=0", "-Wall", "-Wno-unknown-pragmas"]
    cmd = None
    if sys.platform == "darwin" and shutil.which("xcrun") and shutil.which("clang++"):
        sysroot = subprocess.run(["xcrun", "--show-sdk-path"], capture_output=True, text=True).stdout.strip()
        cmd = ["clang++", "-isysroot", sysroot] + base + [str(src)]
    elif sdk and Path(sdk, "System/Library/Frameworks/Cocoa.framework").exists() and zig:
        cmd = zig + ["c++", "-target", "aarch64-macos", "-isysroot", sdk, "-iframework", str(Path(sdk) / "System/Library/Frameworks")] + base + [str(src)]
    if cmd is None:
        report.note("compile (macOS): NOT RUN. A compile needs the Apple SDK (Cocoa, WebKit, QuartzCore, Security, LocalAuthentication frameworks). "
                    "Linux has none and Apple's licence forbids redistributing it, so it cannot be downloaded here. Enable it with: "
                    "HOREYEUS_MACOS_SDK=/path/to/MacOSX.sdk python3 scripts/port_check.py --compile (SDK taken from Xcode, plus zig as for Windows), "
                    "or run the tool on a Mac, where xcrun is used. A pass with empty stand-in frameworks was tried and rejected: it reports about 2000 errors "
                    "on the unmodified file (every NS*/WK* name), which would hide real ones.")
        return False
    t0 = time.time()
    r = with_lock(cmd, capture_output=True, text=True, cwd=str(_scratch_dir()))
    out = r.stdout + r.stderr
    n = 0
    for m in re.finditer(r"^(.+?):(\d+):(\d+): (fatal error|error|warning): (.*)$", out, re.M):
        path, line, col, sev, msg = m.groups()
        try:
            rel = os.path.relpath(path, repo)
        except ValueError:
            rel = path
        (report.error if "error" in sev else report.warn)(rel, int(line), "compile", msg)
        n += 1
    report.note("compile (macOS): -fsyntax-only -fobjc-arc, %.1f s, %d diagnostic(s)" % (time.time() - t0, n))
    return True


# ----------------------------------------------------------------------------------------------------------------
# Driver
# ----------------------------------------------------------------------------------------------------------------


def run(repo, which, do_compile, report):
    idx, srcs = build_index(repo, report)
    lin = Source(repo / LINUX_FILE, LINUX_FILE)
    ports = {}
    for key in which:
        p = repo / PORTS[key]["file"]
        if not p.exists():
            report.error(PORTS[key]["file"], 1, "struct", "file not found")
            continue
        ports[key] = Source(p, PORTS[key]["file"])
    which = [k for k in which if k in ports]
    for key in which:
        src = ports[key]
        check_structure(src, report, is_objc=(key == "macos"))
        broken = bool(src.pair_errors or src.lex_errors)
        if broken:
            report.note("%s: B and parts of A skipped after structural errors (the token stream cannot be trusted)" % src.display)
            continue
        # structs defined in the port file itself (for member checks on its own variables)
        own = Index()
        try:
            DeclParser(src, own).parse(0, len(src.toks), [], "ns", None)
        except Exception as e:
            report.note("%s: could not parse its own declarations (%s); member checks limited to shared structs" % (src.display, e))
        local_structs = set(own.structs)
        check_calls(src, idx, report, local_structs - set(idx.structs))
        check_members(src, idx, report, own.structs, key)
    ok = [k for k in which if not (ports[k].pair_errors or ports[k].lex_errors)]
    check_parity(repo, srcs, {k: ports[k] for k in ok}, lin, report, ok)
    if do_compile:
        if "windows" in which:
            compile_windows(repo, report, PORTS["windows"]["file"])
        if "macos" in which:
            compile_macos(repo, report)
    return report


def print_report(report, repo, which):
    errs = sorted([i for i in report.items if i[0] == "error"], key=lambda x: (x[1], x[2], x[3], x[4]))
    warns = sorted([i for i in report.items if i[0] == "warning"], key=lambda x: (x[1], x[2], x[3], x[4]))
    if errs:
        print("== ERRORS (%d) ==" % len(errs))
        for _, f, l, c, m in errs:
            print("%s:%d: [%s] %s" % (f, l, c, m))
    if warns:
        print("== WARNINGS (%d) ==" % len(warns))
        for _, f, l, c, m in warns:
            print("%s:%d: [%s] %s" % (f, l, c, m))
    print("== SUMMARY ==")
    by = defaultdict(lambda: [0, 0])
    for (sev, check), n in sorted(report.counts.items()):
        by[check][0 if sev == "error" else 1] += n
    for check in sorted(by):
        print("  %-16s errors %-4d warnings %d" % (check, by[check][0], by[check][1]))
    print("  total: %d error(s), %d warning(s)" % (len(errs), len(warns)))
    for k in sorted(report.stats):
        print("  checked: %-40s %d" % (k, report.stats[k]))
    print("== NOT CHECKED ==")
    print("  - real types: overload resolution beyond argument counts, templates, macros, ObjC message sends, members reached through `auto`")
    print("  - runtime behaviour and linking; the compile pass (D) only runs with --compile and only for Windows (see --list-checks)")
    for n in report.notes:
        print("  - " + n)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Check the Windows/macOS ports for mistakes without building them.", formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", choices=["windows", "macos", "all"], default="all")
    ap.add_argument("--repo", default=None, help="repository root (default: the checkout this script is in)")
    ap.add_argument("--compile", action="store_true", help="also run the real compiler pass (check D)")
    ap.add_argument("--setup-compiler", action="store_true", help="download the Windows compile toolchain into ~/.cache/horeyeus-port-check")
    ap.add_argument("--list-checks", action="store_true")
    ap.add_argument("--werror", action="store_true", help="exit 1 on warnings too")
    ap.add_argument("--file", action="append", default=[], metavar="PORT=PATH", help="check PATH instead of the port's file (e.g. windows=/tmp/copy.cpp); used by the self tests")
    args = ap.parse_args(argv)
    if args.list_checks:
        for k, v in CHECK_HELP.items():
            print("%-16s %s" % (k, v))
        print()
        print("Real compiler (D): Windows works with zig c++ (clang + mingw-w64 headers, -fsyntax-only) and the WebView2 NuGet headers. "
              "It is not MSVC, so MSVC-only diagnostics are not seen and a few clang/mingw-only ones may appear. macOS needs the Apple SDK, "
              "which cannot be had on Linux; set HOREYEUS_MACOS_SDK or run on a Mac.")
        return 0
    repo = Path(args.repo).resolve() if args.repo else Path(__file__).resolve().parent.parent
    if args.setup_compiler:
        setup_compiler(repo)
        return 0
    if not (repo / "src" / "keybinds.hpp").exists():
        print("not a horeyeus-base checkout: %s" % repo, file=sys.stderr)
        return 2
    which = ["windows", "macos"] if args.port == "all" else [args.port]
    for spec in args.file:
        k, _, p = spec.partition("=")
        if k in PORTS and p:
            PORTS[k] = dict(PORTS[k])
            # an override keeps the display name of the real file but reads the given one
            PORTS[k]["file"] = os.path.relpath(Path(p).resolve(), repo)
    report = Report()
    run(repo, which, args.compile, report)
    print_report(report, repo, which)
    bad = any(i[0] == "error" for i in report.items) or (args.werror and any(i[0] == "warning" for i in report.items))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
