#!/usr/bin/env python3
"""Generate the Clipper2 corpus of spec 006 (T018, FR-022) in core/tests/clipper2-corpus/.

Usage:
  python tools/gen_clipper2_corpus.py                 write the corpus (one case file per case)
  python tools/gen_clipper2_corpus.py --manifest F    also write the review manifest (per test: cases and stops) to F
  python tools/gen_clipper2_corpus.py --out DIR       write elsewhere (for the reproducibility check)

Standard library only (Python 3.8+). Output is deterministic: sorted file names, LF line endings, no
timestamps. Running it twice writes the same bytes. The format of a case file is the one of
docs/implementation/specs/006-path-computation/contracts/clipper2-port-acceptance.md ("Corpus case file"):

  case <name>
  in <number of paths>
  path <number of vertices> <closed 0|1>      (one block per input path, vertices in integer micrometers)
  <x> <y>
  op <operation>

The operation text (the rest of the `op` line) is one of, every key always written, in this order:

  op Clip <ClipType> <FillRule> subjects=<n> open=<m> reverse=<0|1> preserve=<0|1> tree=<0|1>
      inputs: n closed subjects, then m open subjects, then the clips (their count is the rest).
      ClipType: NoClip, Intersection, Union, Difference, Xor. FillRule: EvenOdd, NonZero, Positive, Negative.
      tree=1: the official test executed into a PolyTree64 (the dumper is to do the same).
  op Inflate delta=<d> join=<Square|Bevel|Round|Miter> end=<Polygon|Joined|Butt|Square|Round>
             miter=<m> arc=<a> reverse=<0|1> preserve=<0|1> tree=<0|1>
      ClipperOffset(miter, arc, preserve, reverse) with AddPaths(inputs, join, end) then Execute(delta).
      Numbers are written as Python floats (for example 10.0). The closed flag of an input is 1 when end=Polygon.
  op RectClip left=<l> top=<t> right=<r> bottom=<b>        (RectClip(rect, inputs))
  op SimplifyPath epsilon=<e> closed=<0|1>                  (one input path)
  op TrimCollinear open=<0|1>                               (one input path)

Sources of the cases (one prefix each):
  official.<TestName>.<k>   the TEST bodies of the official suite (CPP/Tests) at the fork's base commit
                            (BASE_COMMIT below), read with `git show` in the fork C:/r/Clipper2-c11, which is
                            never modified. Each TEST is interpreted: literal inputs, Clipper objects and the
                            calls that change their state; each library call that produces paths is one case.
                            A TEST whose input cannot be known statically (files, random data, computed values
                            used as input) keeps the cases found before that point and is reported as stopped.
  boundary.<name>           the boundary cases of contracts/clipper2-port-acceptance.md (built here).
  reference.<name>          the reference cases: the outline minus exclusions of the reference project (T045)
                            and the rectangles of core/tests/vectors-006.json (T014). Skipped with
                            "not yet generated" while those are absent.
"""
import argparse
import json
import os
import re
import subprocess
import sys

BASE_COMMIT = "884ba821abc002d895ce72dcc21fe139c207229f"  # port base of the owner's fork: fork main head (validated 2026-11-25)
FORK_DIR = "C:/r/Clipper2-c11"
TESTS_DIR = "CPP/Tests"
REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(REPO_ROOT, "core", "tests", "clipper2-corpus")
VECTORS_PATH = os.path.join(REPO_ROOT, "core", "tests", "vectors-006.json")
REFERENCE_FIXTURE = os.path.join(REPO_ROOT, "core", "tests", "path", "fixtures", "reference_project.hpp")

INT64_MIN = -(2 ** 63)
INT64_MAX = 2 ** 63 - 1
CLIP_TYPES = ("NoClip", "Intersection", "Union", "Difference", "Xor")
FILL_RULES = ("EvenOdd", "NonZero", "Positive", "Negative")
JOIN_TYPES = ("Square", "Bevel", "Round", "Miter")
END_TYPES = ("Polygon", "Joined", "Butt", "Square", "Round")
ENUM_TYPES = {"ClipType": CLIP_TYPES, "FillRule": FILL_RULES, "JoinType": JOIN_TYPES, "EndType": END_TYPES}
LOOP_LIMIT = 10000
CLIPPER_EFFECTS = {"Execute", "AddSubject", "AddOpenSubject", "AddClip", "AddPath", "AddPaths", "Union",
                   "Intersect", "Difference", "Xor", "InflatePaths", "RectClip", "SimplifyPath", "TrimCollinear",
                   "ReverseSolution", "PreserveCollinear"}
LIBRARY_NOT_CONVERTED = {"RectClipLines", "Minkowski", "MinkowskiSum", "MinkowskiDiff", "PolyTreeToPaths64",
                         "PolyTreeToPathsD", "Triangulate", "SimplifyPaths"}
DECL_EXCLUDE = {"return", "else", "delete", "throw", "new", "case", "goto", "break", "continue", "using", "do",
                "if", "for", "while", "sizeof", "typedef", "namespace", "template", "class", "struct", "typename"}
CAST_NAMES = {"static_cast", "const_cast", "reinterpret_cast", "dynamic_cast"}
SPECIFIERS = {"const", "static", "constexpr", "volatile", "inline", "extern", "register", "thread_local"}
# Library calls that are not converted (double precision or C API): noted in the manifest, never a case.
LIBRARY_PREFIXES = ("BooleanOp", "Inflate", "RectClip", "Union", "Intersect", "Difference", "Xor",
                    "SimplifyPath", "TrimCollinear", "Triangulate", "PolyTree", "Minkowski", "CreateCPaths",
                    "ConvertCPaths")
NAME_OK = re.compile(r"^[A-Za-z0-9._-]+$")


# ---------------------------------------------------------------- errors and control signals

class ParseError(Exception):
    pass


class Stop(Exception):
    """The converter cannot know a value needed by a case: the rest of the TEST is not converted."""

    def __init__(self, reason):
        super().__init__(reason)
        self.reason = reason


class UnknownCondition(Exception):
    pass


class BreakSignal(Exception):
    pass


class ContinueSignal(Exception):
    pass


class ReturnSignal(Exception):
    pass


# ---------------------------------------------------------------- values

class _Unknown(object):
    def __repr__(self):
        return "UNKNOWN"


UNKNOWN = _Unknown()


class Enum(object):
    def __init__(self, typ, name):
        self.typ = typ
        self.name = name


class PathV(list):
    """A path: a list of (x, y) tuples of ints."""


class PathsV(list):
    """A list of PathV."""


class BraceV(list):
    """A braced initializer whose type is decided by its use."""


class RectV(object):
    def __init__(self, left, top, right, bottom):
        self.left, self.top, self.right, self.bottom = left, top, right, bottom


class ClipperV(object):
    def __init__(self):
        self.subj = PathsV()
        self.open = PathsV()
        self.clip = PathsV()
        self.reverse = False
        self.preserve = True


class OffsetV(object):
    def __init__(self, miter=2.0, arc=0.0, preserve=False, reverse=False):
        self.groups = []  # (PathsV, join name, end name)
        self.miter = miter
        self.arc = arc
        self.preserve = preserve
        self.reverse = reverse


class RectClipV(object):
    def __init__(self, rect):
        self.rect = rect


class TreeV(object):
    """A PolyTree64 output variable: an Execute into it is a tree=1 case."""


class Var(object):
    def __init__(self, value, typ, const=False):
        self.value = value
        self.typ = typ
        self.const = const


def is_num(v):
    return isinstance(v, (int, float)) and not isinstance(v, bool)


def to_int_coord(v):
    if isinstance(v, bool) or not is_num(v):
        raise Stop("a coordinate is not a number")
    if isinstance(v, float):
        if not v.is_integer():
            raise Stop("a coordinate is not an integer (double-precision input is not converted)")
        v = int(v)
    if not (INT64_MIN <= v <= INT64_MAX):
        raise Stop("a coordinate is outside int64")
    return v


def to_point(v):
    if isinstance(v, tuple) and len(v) == 2:
        return v
    if isinstance(v, BraceV) and len(v) == 2 and all(is_num(x) for x in v):
        return (to_int_coord(v[0]), to_int_coord(v[1]))
    raise Stop("a point is not known")


def is_point_like(v):
    return isinstance(v, tuple) or (isinstance(v, BraceV) and len(v) == 2 and all(is_num(x) for x in v))


def to_path(v):
    if isinstance(v, PathV):
        return v
    if isinstance(v, BraceV):
        return PathV(to_point(x) for x in v)
    raise Stop("a path is not known")


def to_paths(v):
    if isinstance(v, PathsV):
        return v
    if isinstance(v, PathV):
        return PathsV([v])
    if isinstance(v, BraceV):
        out = PathsV()
        for item in v:
            if isinstance(item, PathsV):
                out.extend(item)
            elif isinstance(item, PathV):
                out.append(item)
            elif isinstance(item, BraceV):
                if all(is_point_like(x) for x in item):
                    out.append(to_path(item))
                else:
                    out.extend(to_paths(item))
            else:
                raise Stop("a path list is not known")
        return out
    raise Stop("paths are not known")


def truthy(v):
    if v is UNKNOWN:
        raise UnknownCondition()
    if isinstance(v, bool):
        return v
    if is_num(v):
        return v != 0
    raise Stop("a condition is not a number or a bool")


def cdiv(a, b):
    if b == 0:
        raise Stop("division by zero")
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def area_of(path):
    """Clipper2 Area (core.h): the shoelace sum with the sign convention of the library, halved."""
    cnt = len(path)
    if cnt < 3:
        return 0.0
    total = 0.0
    for i in range(cnt):
        x1, y1 = path[i - 1]
        x2, y2 = path[i]
        total += float(y1 + y2) * float(x1 - x2)
    return total * 0.5


# ---------------------------------------------------------------- op lines (shared with the boundary cases)

def clip_op(clip_type, fill_rule, subjects, open_count, reverse, preserve, tree):
    return "op Clip %s %s subjects=%d open=%d reverse=%d preserve=%d tree=%d" % (
        clip_type, fill_rule, subjects, open_count, int(reverse), int(preserve), int(tree))


def inflate_op(delta, join, end, miter, arc, reverse, preserve, tree):
    return "op Inflate delta=%s join=%s end=%s miter=%s arc=%s reverse=%d preserve=%d tree=%d" % (
        repr(float(delta)), join, end, repr(float(miter)), repr(float(arc)),
        int(reverse), int(preserve), int(tree))


def rect_op(rect):
    return "op RectClip left=%d top=%d right=%d bottom=%d" % (rect.left, rect.top, rect.right, rect.bottom)


def simplify_op(epsilon, closed):
    return "op SimplifyPath epsilon=%s closed=%d" % (repr(float(epsilon)), int(closed))


def trim_op(is_open):
    return "op TrimCollinear open=%d" % int(is_open)


# ---------------------------------------------------------------- tokenizer

TOKEN_RE = re.compile(r"""
  (?P<ws>\s+)
 |(?P<comment>//[^\n]*|/\*.*?\*/)
 |(?P<str>"(?:\\.|[^"\\\n])*")
 |(?P<chr>'(?:\\.|[^'\\\n])*')
 |(?P<num>0[xX][0-9a-fA-F]+[uUlL]*|(?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?[fFuUlL]*)
 |(?P<id>(?:::)?[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)
 |(?P<op>->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||\+=|-=|\*=|/=|%=|::|[{}()\[\];,.?:<>=!&|+\-*/%~^])
""", re.X | re.S)


class Tok(object):
    __slots__ = ("kind", "val", "line")

    def __init__(self, kind, val, line):
        self.kind = kind
        self.val = val
        self.line = line


def num_value(s):
    if s[:2] in ("0x", "0X"):
        return int(s.rstrip("uUlL"), 16)
    t = s.rstrip("uUlLfF")
    if "." in t or "e" in t or "E" in t:
        return float(t)
    return int(t)


def tokenize(text):
    toks = []
    pos = 0
    line = 1
    while pos < len(text):
        m = TOKEN_RE.match(text, pos)
        if not m:
            raise ParseError("line %d: unexpected character %r" % (line, text[pos]))
        kind = m.lastgroup
        s = m.group(kind)
        if kind not in ("ws", "comment"):
            if kind == "num":
                toks.append(Tok("num", num_value(s), line))
            else:
                toks.append(Tok(kind, s, line))
        line += s.count("\n")
        pos = m.end()
    toks.append(Tok("eof", "", line))
    return toks


DEFINED_MACROS = set()


def preprocess(text):
    """Keep the line count; drop the inactive branches of #if / #ifdef / #ifndef / #else / #endif."""
    out = []
    stack = []  # booleans: is this branch active
    for raw in text.replace("\r\n", "\n").split("\n"):
        s = raw.strip()
        active = all(stack)
        if s.startswith("#"):
            d = s[1:].strip()
            if d.startswith("ifdef"):
                stack.append(d[5:].strip() in DEFINED_MACROS)
            elif d.startswith("ifndef"):
                stack.append(d[6:].strip() not in DEFINED_MACROS)
            elif d.startswith("if"):
                stack.append(eval_pp_condition(d[2:].strip()))
            elif d.startswith("else"):
                if not stack:
                    raise ParseError("#else without #if")
                stack[-1] = not stack[-1]
            elif d.startswith("endif"):
                if not stack:
                    raise ParseError("#endif without #if")
                stack.pop()
            out.append("")
            continue
        out.append(raw if active else "")
    if stack:
        raise ParseError("unterminated #if")
    return "\n".join(out)


def eval_pp_condition(expr):
    """Only the forms of the official tests: 0, 1, NAME (undefined is 0), !NAME, !defined(NAME)."""
    m = re.match(r"^(!?)\s*(?:defined\s*\(\s*(\w+)\s*\)|(\w+))\s*$", expr)
    if not m:
        raise ParseError("unsupported #if: %s" % expr)
    neg = m.group(1) == "!"
    name = m.group(2) or m.group(3)
    if name.isdigit():
        val = int(name) != 0
    elif m.group(2):
        val = name in DEFINED_MACROS
    else:
        val = name in DEFINED_MACROS
    return (not val) if neg else val


# ---------------------------------------------------------------- parser

ASSIGN_OPS = {"=", "+=", "-=", "*=", "/=", "%="}
BIN_PREC = {"||": 1, "&&": 2, "|": 3, "^": 4, "&": 5, "==": 6, "!=": 6, "<": 7, ">": 7, "<=": 7, ">=": 7,
            "<<": 8, ">>": 8, "+": 9, "-": 9, "*": 10, "/": 10, "%": 10}


class Parser(object):
    def __init__(self, toks):
        self.t = toks
        self.i = 0

    def peek(self, k=0):
        return self.t[min(self.i + k, len(self.t) - 1)]

    def next(self):
        tk = self.t[self.i]
        if tk.kind == "eof":
            raise ParseError("line %d: unexpected end of test body" % tk.line)
        self.i += 1
        return tk

    def is_op(self, v, k=0):
        tk = self.peek(k)
        return tk.kind == "op" and tk.val == v

    def is_id(self, v, k=0):
        tk = self.peek(k)
        return tk.kind == "id" and tk.val == v

    def expect_op(self, v):
        if not self.is_op(v):
            tk = self.peek()
            raise ParseError("line %d: expected %r, found %r" % (tk.line, v, tk.val))
        return self.next()

    def skip_to_semicolon(self):
        depth = 0
        while True:
            tk = self.next()
            if tk.kind == "op":
                if tk.val in "({[":
                    depth += 1
                elif tk.val in ")}]":
                    depth -= 1
                elif tk.val == ";" and depth <= 0:
                    return

    def parse_block_body(self):
        stmts = []
        while not self.is_op("}"):
            if self.peek().kind == "eof":
                raise ParseError("unexpected end of test body")
            stmts.append(self.parse_stmt())
        self.next()
        return stmts

    def parse_arglist_until(self, close):
        args = []
        while not self.is_op(close):
            args.append(self.parse_assign())
            if self.is_op(","):
                self.next()
            elif not self.is_op(close):
                tk = self.peek()
                raise ParseError("line %d: expected ',' or %r" % (tk.line, close))
        self.next()
        return args

    def parse_stmt(self):
        tk = self.peek()
        line = tk.line
        if self.is_op("{"):
            self.next()
            return ("block", self.parse_block_body(), line)
        if self.is_op(";"):
            self.next()
            return ("block", [], line)
        if tk.kind == "id":
            v = tk.val
            if v == "if":
                self.next()
                self.expect_op("(")
                cond = self.parse_assign()
                self.expect_op(")")
                then = self.parse_stmt()
                els = None
                if self.is_id("else"):
                    self.next()
                    els = self.parse_stmt()
                return ("if", cond, then, els, line)
            if v == "for":
                return self.parse_for(line)
            if v == "while":
                self.next()
                self.expect_op("(")
                cond = self.parse_assign()
                self.expect_op(")")
                body = self.parse_stmt()
                return ("while", cond, body, line)
            if v in ("do", "switch", "try", "goto", "case", "default", "throw"):
                self.skip_to_semicolon()
                return ("unsupported", v, line)
            if v == "return":
                self.skip_to_semicolon()
                return ("return", line)
            if v in ("break", "continue"):
                self.next()
                self.expect_op(";")
                return (v, line)
            if (v.startswith("EXPECT_") or v.startswith("ASSERT_") or v in ("ADD_FAILURE", "SUCCEED", "FAIL")) \
                    and self.is_op("(", 1):
                self.next()
                self.next()
                args = self.parse_arglist_until(")")
                self.skip_to_semicolon()
                return ("macro", v, args, line)
            if v in ("std::cout", "std::cerr", "printf", "std::printf", "std::cin", "delete"):
                self.skip_to_semicolon()
                return ("block", [], line)
            d = self.try_decl()
            if d is not None:
                self.expect_op(";")
                return d
        e = self.parse_assign()
        self.expect_op(";")
        return ("expr", e, line)

    def parse_for(self, line):
        self.next()
        self.expect_op("(")
        j = self.i
        depth = 0
        colon = None
        while True:
            tk = self.t[j]
            if tk.kind == "eof":
                raise ParseError("line %d: unterminated for" % line)
            if tk.kind == "op":
                if tk.val in "([{":
                    depth += 1
                elif tk.val in ")]}":
                    if depth == 0:
                        break
                    depth -= 1
                elif tk.val == ":" and depth == 0 and colon is None:
                    colon = j
                elif tk.val == ";" and depth == 0:
                    break
            j += 1
        if colon is not None and self.t[j].val == ")":
            typ, name = self.parse_range_decl()
            self.expect_op(":")
            rng = self.parse_assign()
            self.expect_op(")")
            body = self.parse_stmt()
            return ("forrange", typ, name, rng, body, line)
        init = None
        if not self.is_op(";"):
            init = self.try_decl()
            if init is None:
                init = ("expr", self.parse_assign(), line)
        self.expect_op(";")
        cond = None if self.is_op(";") else self.parse_assign()
        self.expect_op(";")
        step = None if self.is_op(")") else self.parse_assign()
        self.expect_op(")")
        body = self.parse_stmt()
        return ("for", init, cond, step, body, line)

    def parse_range_decl(self):
        if self.is_id("const"):
            self.next()
        typ = self.next()
        if typ.kind != "id":
            raise ParseError("line %d: range-for type expected" % typ.line)
        typename = typ.val
        if self.is_op("<"):
            self.skip_template()
        while self.is_op("&") or self.is_op("*"):
            self.next()
        name = self.next()
        if name.kind != "id":
            raise ParseError("line %d: range-for variable expected" % name.line)
        return typename, name.val

    def template_follows(self):
        """True when the '<' at the current position opens template arguments of a name: the closing '>'
        is followed by '(', ')', ',' or ';' and the arguments hold only names, numbers and simple punctuation."""
        k = self.i
        depth = 0
        while True:
            tk = self.t[k]
            if tk.kind == "eof":
                return False
            if tk.kind == "op":
                if tk.val == "<":
                    depth += 1
                elif tk.val == ">":
                    depth -= 1
                    if depth == 0:
                        nxt = self.t[k + 1]
                        return nxt.kind == "op" and nxt.val in ("(", ")", ",", ";")
                elif tk.val not in (",", "*", "&"):
                    return False
            elif tk.kind not in ("id", "num"):
                return False
            k += 1

    def skip_template(self):
        depth = 0
        while True:
            tk = self.next()
            if tk.kind == "op":
                if tk.val == "<":
                    depth += 1
                elif tk.val == ">":
                    depth -= 1
                    if depth == 0:
                        return
                elif tk.val in (";", "{", "}"):
                    raise ParseError("line %d: unbalanced template" % tk.line)

    def try_decl(self):
        j = self.i
        t = self.t
        is_const = False
        while t[j].kind == "id" and t[j].val in SPECIFIERS:
            is_const = is_const or t[j].val == "const"
            j += 1
        if t[j].kind != "id" or t[j].val in DECL_EXCLUDE:
            return None
        typename = t[j].val
        j += 1
        if t[j].kind == "op" and t[j].val == "<":
            depth = 0
            k = j
            while True:
                tk = t[k]
                if tk.kind == "eof" or (tk.kind == "op" and tk.val in (";", "{", "}")):
                    return None
                if tk.kind == "op" and tk.val == "<":
                    depth += 1
                elif tk.kind == "op" and tk.val == ">":
                    depth -= 1
                    if depth == 0:
                        k += 1
                        break
                k += 1
            j = k
        while t[j].kind == "op" and t[j].val in ("&", "*"):
            j += 1
        if t[j].kind != "id" or t[j].val in DECL_EXCLUDE:
            return None
        nxt = t[j + 1]
        if not (nxt.kind == "op" and nxt.val in ("=", "(", "{", ";", ",")):
            return None
        line = t[self.i].line
        self.i = j + 1  # name consumed; position is now at the token after the name
        name = t[j].val
        decls = []
        while True:
            init = None
            if self.is_op("="):
                self.next()
                init = ("eq", self.parse_assign())
            elif self.is_op("("):
                self.next()
                init = ("paren", self.parse_arglist_until(")"))
            elif self.is_op("{"):
                init = ("brace", self.parse_primary())
            decls.append((name, init))
            if self.is_op(","):
                self.next()
                while self.is_op("&") or self.is_op("*"):
                    self.next()
                nt = self.next()
                if nt.kind != "id":
                    raise ParseError("line %d: declarator expected" % nt.line)
                name = nt.val
                continue
            break
        return ("decl", typename, decls, line, is_const)

    # expressions
    def parse_assign(self):
        lhs = self.parse_cond()
        tk = self.peek()
        if tk.kind == "op" and tk.val in ASSIGN_OPS:
            self.next()
            rhs = self.parse_assign()
            return ("assign", tk.val, lhs, rhs)
        return lhs

    def parse_cond(self):
        c = self.parse_binary(1)
        if self.is_op("?"):
            self.next()
            a = self.parse_assign()
            self.expect_op(":")
            b = self.parse_assign()
            return ("cond", c, a, b)
        return c

    def parse_binary(self, minprec):
        left = self.parse_unary()
        while True:
            tk = self.peek()
            if tk.kind != "op" or tk.val not in BIN_PREC or BIN_PREC[tk.val] < minprec:
                return left
            self.next()
            right = self.parse_binary(BIN_PREC[tk.val] + 1)
            left = ("bin", tk.val, left, right)

    def parse_unary(self):
        tk = self.peek()
        if tk.kind == "op" and tk.val in ("-", "+", "!", "~", "&", "*"):
            self.next()
            return ("un", tk.val, self.parse_unary())
        if tk.kind == "op" and tk.val in ("++", "--"):
            self.next()
            return ("preinc", tk.val, self.parse_unary())
        return self.parse_postfix()

    def parse_postfix(self):
        e = self.parse_primary()
        while True:
            tk = self.peek()
            if tk.kind != "op":
                return e
            if tk.val == "(":
                self.next()
                e = ("call", e, self.parse_arglist_until(")"))
            elif tk.val == "[":
                self.next()
                idx = self.parse_assign()
                self.expect_op("]")
                e = ("index", e, idx)
            elif tk.val in (".", "->"):
                self.next()
                nm = self.next()
                if nm.kind != "id":
                    raise ParseError("line %d: member name expected" % nm.line)
                if self.is_op("("):
                    self.next()
                    e = ("mcall", e, nm.val, self.parse_arglist_until(")"))
                else:
                    e = ("member", e, nm.val)
            elif tk.val in ("++", "--"):
                self.next()
                e = ("post", tk.val, e)
            else:
                return e

    def parse_primary(self):
        tk = self.next()
        if tk.kind == "num":
            return ("num", tk.val)
        if tk.kind in ("str", "chr"):
            return ("unk",)
        if tk.kind == "id":
            if tk.val in CAST_NAMES and self.is_op("<"):
                self.skip_template()
                self.expect_op("(")
                e = self.parse_assign()
                self.expect_op(")")
                return ("cast", e)
            if tk.val in ("true", "false"):
                return ("num", tk.val == "true")
            if tk.val == "nullptr":
                return ("unk",)
            if tk.val in ("new", "sizeof", "this"):
                raise ParseError("line %d: '%s' is not supported" % (tk.line, tk.val))
            if self.is_op("<") and self.template_follows():
                self.skip_template()
            if self.is_op("{") and tk.val.split("::")[-1] in ("Paths64", "Path64", "Point64", "Rect64"):
                return ("ctor", tk.val, self.parse_primary())
            return ("id", tk.val, tk.line)
        if tk.kind == "op":
            if tk.val == "(":
                e = self.parse_assign()
                self.expect_op(")")
                return e
            if tk.val == "{":
                items = []
                while not self.is_op("}"):
                    items.append(self.parse_assign())
                    if self.is_op(","):
                        self.next()
                    elif not self.is_op("}"):
                        nx = self.peek()
                        raise ParseError("line %d: expected ',' or '}' in a braced list" % nx.line)
                self.next()
                return ("brace", items)
        raise ParseError("line %d: unexpected token %r" % (tk.line, tk.val))


def find_tests(toks):
    """Yield (suite, name, body tokens, line) of each TEST(suite, name) { ... } at top level."""
    i = 0
    n = len(toks)
    while i < n:
        tk = toks[i]
        if tk.kind == "id" and re.match(r"^TEST(_F|_P)?$", tk.val) and i + 1 < n and toks[i + 1].val == "(":
            j = i + 2
            args = []
            while not (toks[j].kind == "op" and toks[j].val == ")"):
                if toks[j].kind == "id":
                    args.append(toks[j].val)
                j += 1
            if len(args) < 2 or toks[j + 1].val != "{":
                raise ParseError("line %d: TEST without a body" % tk.line)
            depth = 0
            k = j + 1
            while True:
                if toks[k].kind == "eof":
                    raise ParseError("line %d: unterminated TEST body" % tk.line)
                if toks[k].kind == "op" and toks[k].val == "{":
                    depth += 1
                elif toks[k].kind == "op" and toks[k].val == "}":
                    depth -= 1
                    if depth == 0:
                        break
                k += 1
            yield args[0], args[-1], toks[j + 2:k] + [Tok("eof", "", toks[k].line)], tk.line
            i = k + 1
            continue
        i += 1


# ---------------------------------------------------------------- interpreter of one TEST

def has_effect(node):
    """True when a sub-tree contains a call that produces a case, or a control transfer."""
    if isinstance(node, tuple) and node:
        tag = node[0]
        if tag in ("break", "continue", "return", "unsupported"):
            return True
        if tag == "mcall" and node[2] in CLIPPER_EFFECTS:
            return True
        if tag == "call" and node[1][0] == "id" and short_name(node[1][1]) in CLIPPER_EFFECTS:
            return True
    if isinstance(node, (tuple, list)):
        return any(has_effect(x) for x in node)
    return False


def short_name(name):
    name = name.lstrip(":")
    for prefix in ("Clipper2Lib::", "std::"):
        while name.startswith(prefix):
            name = name[len(prefix):]
    return name


class Interpreter(object):
    def __init__(self, suite, test, cases, notes):
        self.suite = suite
        self.test = test
        self.cases = cases
        self.notes = notes
        self.count = 0
        self.scopes = [{}]
        self.lenient = 0

    # scopes
    def push(self):
        self.scopes.append({})

    def pop(self):
        self.scopes.pop()

    def find(self, name):
        for scope in reversed(self.scopes):
            if name in scope:
                return scope[name]
        return None

    def lookup(self, name, line):
        short = short_name(name)
        if "::" in short:
            prefix, last = short.split("::", 1)
            if prefix in ENUM_TYPES:
                return Enum(prefix, last)
            return UNKNOWN
        var = self.find(short)
        return UNKNOWN if var is None else var.value

    def set_var(self, name, value):
        var = self.find(name)
        if var is None:
            self.scopes[-1][name] = Var(value, None)
        else:
            var.value = value

    def invalidate(self, node):
        base = node
        while isinstance(base, tuple) and base and base[0] in ("index", "member", "mcall", "call"):
            base = base[1]
        if isinstance(base, tuple) and base and base[0] == "id":
            self.set_var(short_name(base[1]), UNKNOWN)

    # statements
    def run(self, stmts):
        for s in stmts:
            self.exec_stmt(s)

    def exec_stmt(self, st):
        tag = st[0]
        if tag == "block":
            self.push()
            try:
                self.run(st[1])
            finally:
                self.pop()
        elif tag == "expr":
            self.ev(st[1])
        elif tag == "decl":
            self.exec_decl(st)
        elif tag == "if":
            self.exec_if(st)
        elif tag == "for":
            self.exec_for(st)
        elif tag == "forrange":
            self.exec_forrange(st)
        elif tag == "while":
            self.exec_while(st)
        elif tag == "macro":
            self.exec_macro(st)
        elif tag == "break":
            raise BreakSignal()
        elif tag == "continue":
            raise ContinueSignal()
        elif tag == "return":
            raise ReturnSignal()
        elif tag == "unsupported":
            raise Stop("line %d: '%s' is not supported by the converter" % (st[2], st[1]))
        else:
            raise Stop("internal: unknown statement %s" % tag)

    def exec_decl(self, st):
        typename, decls, const = st[1], st[2], st[4]
        base = typename.split("::")[-1]
        for name, init in decls:
            self.scopes[-1][name] = Var(self.declare_value(base, init), base, const)

    def declare_value(self, base, init):
        """Value of a declared variable. A value that cannot be converted is UNKNOWN: a later use in a case stops."""
        if base in ("PathsD", "PathD", "PointD", "RectD", "PolyTreeD", "PolyTreeD64"):
            if init is not None:
                self.init_args(init)
            return UNKNOWN
        if base == "Clipper64":
            return ClipperV()
        if base == "ClipperOffset":
            if init is None:
                return OffsetV()
            args = self.init_args(init)
            if len(args) > 4:
                raise Stop("ClipperOffset constructor with more than four arguments")
            params = [2.0, 0.0, False, False]
            for i, a in enumerate(args):
                params[i] = a
            return OffsetV(float_arg(params[0]), float_arg(params[1]), truthy_arg(params[2]),
                           truthy_arg(params[3]))
        if base == "RectClip64":
            args = self.init_args(init) if init is not None else []
            if len(args) != 1:
                return UNKNOWN
            return RectClipV(args[0]) if isinstance(args[0], RectV) else UNKNOWN
        if base == "PolyTree64":
            return TreeV()
        if base in ("Paths64", "Path64"):
            if init is None:
                return PathsV() if base == "Paths64" else PathV()
            v = self.init_value(init)  # an error in the initializer's calls is not hidden here
            if v is UNKNOWN:
                return UNKNOWN
            try:
                return to_paths(v) if base == "Paths64" else to_path(v)
            except Stop:
                return UNKNOWN  # a value that is not a literal path list: a later use in a case stops
        if init is None:
            return UNKNOWN
        if base in ("Point64", "Rect64") and init[0] == "paren":
            return self.call(("id", base, 0), init[1])
        return self.init_value(init)

    def init_value(self, init):
        if init[0] in ("eq", "brace"):
            return self.ev(init[1])
        return UNKNOWN

    def init_args(self, init):
        if init[0] == "paren":
            return [self.ev(a) for a in init[1]]
        if init[0] in ("eq", "brace"):
            return [self.ev(init[1])]
        return []

    def skip_unknown(self, nodes, line, what):
        """A condition is unknown: a branch or loop that holds a case stops the TEST; otherwise it is skipped
        and every variable it may write becomes unknown."""
        if any(has_effect(n) for n in nodes if n is not None):
            raise Stop("line %d: a %s with a case depends on a value the converter does not know" % (line, what))
        for n in nodes:
            if n is not None:
                for name in written_names(n, self):
                    self.set_var(name, UNKNOWN)

    def exec_if(self, st):
        _, cond, then, els, line = st
        try:
            c = truthy(self.ev(cond))
        except UnknownCondition:
            self.skip_unknown([then, els], line, "branch")
            return
        if c:
            self.exec_stmt(then)
        elif els is not None:
            self.exec_stmt(els)

    def exec_for(self, st):
        _, init, cond, step, body, line = st
        self.push()
        try:
            if init is not None:
                self.exec_stmt(init)
            count = 0
            while True:
                if cond is not None:
                    try:
                        if not truthy(self.ev(cond)):
                            break
                    except UnknownCondition:
                        self.skip_unknown([body, step], line, "loop")
                        return
                try:
                    self.exec_stmt(body)
                except BreakSignal:
                    break
                except ContinueSignal:
                    pass
                if step is not None:
                    self.ev(step)
                count += 1
                if count > LOOP_LIMIT:
                    raise Stop("line %d: loop limit reached" % line)
        finally:
            self.pop()

    def exec_while(self, st):
        _, cond, body, line = st
        count = 0
        while True:
            try:
                if not truthy(self.ev(cond)):
                    return
            except UnknownCondition:
                self.skip_unknown([body], line, "loop")
                return
            try:
                self.exec_stmt(body)
            except BreakSignal:
                return
            except ContinueSignal:
                pass
            count += 1
            if count > LOOP_LIMIT:
                raise Stop("line %d: loop limit reached" % line)

    def exec_forrange(self, st):
        _, typ, name, rng, body, line = st
        seq = self.ev(rng)
        if seq is UNKNOWN or not isinstance(seq, (PathsV, PathV)):
            self.skip_unknown([body], line, "loop")
            return
        for item in list(seq):
            self.push()
            try:
                self.scopes[-1][name] = Var(item, typ)
                try:
                    self.exec_stmt(body)
                except BreakSignal:
                    return
                except ContinueSignal:
                    pass
            finally:
                self.pop()

    def exec_macro(self, st):
        _, name, args, line = st
        for a in args:
            try:
                self.ev(a)
            except Stop as s:
                self.notes.append("line %d: inside %s, not converted: %s" % (line, name, s.reason))
            except UnknownCondition:
                pass

    # expressions
    def ev(self, n):
        tag = n[0]
        if tag == "num":
            return n[1]
        if tag == "unk":
            return UNKNOWN
        if tag == "id":
            return self.lookup(n[1], n[2])
        if tag == "brace":
            return BraceV(self.ev(x) for x in n[1])
        if tag == "ctor":
            return self.ev(n[2])
        if tag == "cast":
            return self.ev(n[1])
        if tag == "un":
            v = self.ev(n[2])
            if n[1] == "&" or n[1] == "+":
                return v
            if v is UNKNOWN:
                return UNKNOWN
            if n[1] == "-" and is_num(v):
                return -v
            if n[1] == "!":
                return not truthy(v)
            return UNKNOWN
        if tag == "preinc":
            return self.update(n[2], 1 if n[1] == "++" else -1, prefix=True)
        if tag == "post":
            return self.update(n[2], 1 if n[1] == "++" else -1, prefix=False)
        if tag == "bin":
            return self.binary(n[1], n[2], n[3])
        if tag == "assign":
            return self.assign(n[1], n[2], n[3])
        if tag == "cond":
            return self.ev(n[2]) if truthy(self.ev(n[1])) else self.ev(n[3])
        if tag == "index":
            obj = self.ev(n[1])
            idx = self.ev(n[2])
            if obj is UNKNOWN or idx is UNKNOWN:
                return UNKNOWN
            if isinstance(obj, (PathsV, PathV)) and is_num(idx) and 0 <= idx < len(obj):
                return obj[int(idx)]
            return UNKNOWN
        if tag == "member":
            obj = self.ev(n[1])
            if isinstance(obj, tuple) and n[2] in ("x", "y"):
                return obj[0] if n[2] == "x" else obj[1]
            return UNKNOWN
        if tag == "call":
            return self.call(n[1], n[2])
        if tag == "mcall":
            obj = self.ev(n[1])
            return self.method(obj, n[2], n[3])
        raise Stop("internal: unknown expression %s" % tag)

    def binary(self, op, ln, rn):
        if op == "&&":
            left = self.ev(ln)
            if left is UNKNOWN:
                return UNKNOWN
            if not truthy(left):
                return False
            right = self.ev(rn)
            return UNKNOWN if right is UNKNOWN else truthy(right)
        if op == "||":
            left = self.ev(ln)
            if left is UNKNOWN:
                return UNKNOWN
            if truthy(left):
                return True
            right = self.ev(rn)
            return UNKNOWN if right is UNKNOWN else truthy(right)
        a = self.ev(ln)
        b = self.ev(rn)
        if a is UNKNOWN or b is UNKNOWN:
            return UNKNOWN
        if isinstance(a, Enum) or isinstance(b, Enum):
            if op in ("==", "!="):
                same = isinstance(a, Enum) and isinstance(b, Enum) and a.name == b.name and a.typ == b.typ
                return same if op == "==" else not same
            return UNKNOWN
        if not (is_num(a) or isinstance(a, bool)) or not (is_num(b) or isinstance(b, bool)):
            return UNKNOWN
        a = int(a) if isinstance(a, bool) else a
        b = int(b) if isinstance(b, bool) else b
        ints = isinstance(a, int) and isinstance(b, int)
        try:
            if op == "+":
                return a + b
            if op == "-":
                return a - b
            if op == "*":
                return a * b
            if op == "/":
                return cdiv(a, b) if ints else a / b
            if op == "%":
                return (a - cdiv(a, b) * b) if ints else UNKNOWN
            if op in ("<", ">", "<=", ">=", "==", "!="):
                return {"<": a < b, ">": a > b, "<=": a <= b, ">=": a >= b, "==": a == b, "!=": a != b}[op]
            if op in ("&", "|", "^", "<<", ">>") and ints:
                if op in ("<<", ">>") and not (0 <= b < 64):
                    return UNKNOWN
                return {"&": a & b, "|": a | b, "^": a ^ b, "<<": a << b if 0 <= b < 64 else 0,
                        ">>": a >> b if 0 <= b < 64 else 0}[op]
        except ZeroDivisionError:
            raise Stop("division by zero")
        return UNKNOWN

    def update(self, node, delta, prefix):
        if node[0] != "id":
            self.invalidate(node)
            return UNKNOWN
        name = short_name(node[1])
        var = self.find(name)
        if var is None or not isinstance(var.value, int) or isinstance(var.value, bool):
            if var is not None:
                var.value = UNKNOWN
            return UNKNOWN
        old = var.value
        var.value = old + delta
        return var.value if prefix else old

    def assign(self, op, lhs, rhs):
        value = self.ev(rhs)
        if lhs[0] != "id":
            self.invalidate(lhs)
            return UNKNOWN
        name = short_name(lhs[1])
        if op != "=":
            cur = self.lookup(name, 0)
            if cur is UNKNOWN or value is UNKNOWN:
                value = UNKNOWN
            else:
                value = self.binary(op[:-1], ("num", cur), ("num", value))
        self.set_var(name, value)
        return value

    # calls
    def call(self, callee, arg_nodes):
        if callee[0] != "id":
            return UNKNOWN
        name = short_name(callee[1])
        if name in ("swap", "std::swap") and len(arg_nodes) == 2 and all(a[0] == "id" for a in arg_nodes):
            va = self.find(short_name(arg_nodes[0][1]))
            vb = self.find(short_name(arg_nodes[1][1]))
            if va is not None and vb is not None:
                va.value, vb.value = vb.value, va.value
            return UNKNOWN
        args = [self.ev(a) for a in arg_nodes]
        if "::" in name:
            prefix, last = name.split("::", 1)
            if prefix in ENUM_TYPES:
                return Enum(prefix, last)
            return UNKNOWN
        if name == "MakePath":
            return make_path(args)
        if name in ("Point64", "Point"):
            if len(args) != 2:
                return UNKNOWN
            return (to_int_coord(args[0]), to_int_coord(args[1]))
        if name == "Rect64":
            if len(args) != 4:
                return UNKNOWN
            return RectV(*[to_int_coord(a) for a in args])
        if name in ("Union", "Intersect", "Difference", "Xor"):
            return self.free_clip(name, args, arg_nodes)
        if name == "InflatePaths":
            return self.free_inflate(args)
        if name == "RectClip":
            if len(args) != 2:
                return UNKNOWN
            return self.emit_rect(rect_arg(args[0]), args[1], line_of(arg_nodes))
        if name == "SimplifyPath":
            if len(args) not in (2, 3):
                return UNKNOWN
            closed = truthy(args[2]) if len(args) == 3 else True
            path = to_path(args[0])
            self.emit([(int(closed), path)], simplify_op(float_arg(args[1]), closed), line_of(arg_nodes))
            return UNKNOWN
        if name == "TrimCollinear":
            if len(args) not in (1, 2):
                return UNKNOWN
            is_open = truthy(args[1]) if len(args) == 2 else False
            path = to_path(args[0])
            self.emit([(int(not is_open), path)], trim_op(is_open), line_of(arg_nodes))
            return UNKNOWN
        if name == "IsPositive":
            if len(args) == 1 and isinstance(args[0], PathV):
                return area_of(args[0]) >= 0
            return UNKNOWN
        if name == "Area":
            if len(args) == 1 and isinstance(args[0], PathV):
                return area_of(args[0])
            return UNKNOWN
        if name in LIBRARY_NOT_CONVERTED or name.startswith(LIBRARY_PREFIXES):
            self.notes.append("line %d: library call %s not converted" % (line_of(arg_nodes), name))
        # an unknown function may write its non-const arguments (out-parameters such as LoadTestNum)
        for a in arg_nodes:
            if a[0] == "id":
                var = self.find(short_name(a[1]))
                if var is not None and not var.const:
                    var.value = UNKNOWN
        return UNKNOWN

    def free_clip(self, name, args, arg_nodes):
        ct = {"Intersect": "Intersection", "Union": "Union", "Difference": "Difference", "Xor": "Xor"}[name]
        if len(args) == 2:
            subjects, fr = args
            clips = PathsV()
        elif len(args) == 3:
            subjects, clips, fr = args
        else:
            return UNKNOWN
        fr = enum_arg(fr, "FillRule", FILL_RULES)
        subj = to_paths(subjects)
        clip_paths = to_paths(clips)
        inputs = [(1, p) for p in subj] + [(1, p) for p in clip_paths]
        self.emit(inputs, clip_op(ct, fr, len(subj), 0, False, True, False), line_of(arg_nodes))
        return UNKNOWN

    def free_inflate(self, args):
        if len(args) not in (4, 5, 6):
            return UNKNOWN
        paths = to_paths(args[0])
        delta = float_arg(args[1])
        join = enum_arg(args[2], "JoinType", JOIN_TYPES)
        end = enum_arg(args[3], "EndType", END_TYPES)
        miter = float_arg(args[4]) if len(args) >= 5 else 2.0
        arc = float_arg(args[5]) if len(args) == 6 else 0.0
        closed = 1 if end == "Polygon" else 0
        self.emit([(closed, p) for p in paths],
                  inflate_op(delta, join, end, miter, arc, False, False, False), None)
        return UNKNOWN

    def emit_rect(self, rect, paths_value, line):
        paths = to_paths(paths_value)
        self.emit([(1, p) for p in paths], rect_op(rect), line)
        return UNKNOWN

    def method(self, obj, name, arg_nodes):
        if obj is UNKNOWN:
            for a in arg_nodes:
                self.ev(a)
            return UNKNOWN
        if isinstance(obj, ClipperV):
            return self.clipper_method(obj, name, arg_nodes)
        if isinstance(obj, OffsetV):
            return self.offset_method(obj, name, arg_nodes)
        if isinstance(obj, RectClipV):
            if name == "Execute" and len(arg_nodes) == 1:
                paths = to_paths(self.ev(arg_nodes[0]))
                self.emit([(1, p) for p in paths], rect_op(obj.rect), arg_line(arg_nodes))
                return UNKNOWN
            raise Stop("line %d: RectClip64::%s not supported" % (arg_line(arg_nodes), name))
        if isinstance(obj, (PathsV, PathV)):
            args = [self.ev(a) for a in arg_nodes]
            if name in ("push_back", "emplace_back") and len(args) == 1 and isinstance(obj, PathsV):
                obj.append(to_path(args[0]))
                return UNKNOWN
            if name == "clear":
                del obj[:]
                return UNKNOWN
            if name == "size":
                return len(obj)
            if name == "empty":
                return len(obj) == 0
            if name == "reserve":
                return UNKNOWN
            return UNKNOWN
        if isinstance(obj, RectV):
            for a in arg_nodes:
                self.ev(a)
            if name == "AsPath":
                return PathV([(obj.left, obj.top), (obj.right, obj.top), (obj.right, obj.bottom),
                              (obj.left, obj.bottom)])
            if name == "Width":
                return obj.right - obj.left
            if name == "Height":
                return obj.bottom - obj.top
            return UNKNOWN
        for a in arg_nodes:
            self.ev(a)
        return UNKNOWN

    def clipper_method(self, obj, name, arg_nodes):
        line = arg_line(arg_nodes)
        if name in ("AddSubject", "AddOpenSubject", "AddClip"):
            if len(arg_nodes) != 1:
                raise Stop("line %d: %s with %d arguments" % (line, name, len(arg_nodes)))
            paths = to_paths(self.ev(arg_nodes[0]))
            target = {"AddSubject": obj.subj, "AddOpenSubject": obj.open, "AddClip": obj.clip}[name]
            target.extend(paths)
            return UNKNOWN
        if name in ("ReverseSolution", "PreserveCollinear"):
            val = truthy(self.ev(arg_nodes[0]))
            if name == "ReverseSolution":
                obj.reverse = val
            else:
                obj.preserve = val
            return UNKNOWN
        if name == "Clear":
            obj.subj, obj.open, obj.clip = PathsV(), PathsV(), PathsV()
            return UNKNOWN
        if name == "Execute":
            if len(arg_nodes) not in (3, 4):
                raise Stop("line %d: Clipper Execute with %d arguments" % (line, len(arg_nodes)))
            ct = enum_arg(self.ev(arg_nodes[0]), "ClipType", CLIP_TYPES)
            fr = enum_arg(self.ev(arg_nodes[1]), "FillRule", FILL_RULES)
            tree = isinstance(self.ev(arg_nodes[2]), TreeV)
            for a in arg_nodes[2:]:
                if a[0] == "id":
                    self.set_var(short_name(a[1]), UNKNOWN)
            inputs = [(1, p) for p in obj.subj] + [(0, p) for p in obj.open] + [(1, p) for p in obj.clip]
            self.emit(inputs, clip_op(ct, fr, len(obj.subj), len(obj.open), obj.reverse, obj.preserve, tree), line)
            return UNKNOWN
        raise Stop("line %d: Clipper method %s not supported" % (line, name))

    def offset_method(self, obj, name, arg_nodes):
        line = arg_line(arg_nodes)
        if name in ("AddPath", "AddPaths"):
            if len(arg_nodes) != 3:
                raise Stop("line %d: %s with %d arguments" % (line, name, len(arg_nodes)))
            value = self.ev(arg_nodes[0])
            paths = to_path(value) if name == "AddPath" else to_paths(value)
            if name == "AddPath":
                paths = PathsV([paths])
            join = enum_arg(self.ev(arg_nodes[1]), "JoinType", JOIN_TYPES)
            end = enum_arg(self.ev(arg_nodes[2]), "EndType", END_TYPES)
            obj.groups.append((paths, join, end))
            return UNKNOWN
        if name in ("ReverseSolution", "PreserveCollinear"):
            val = truthy(self.ev(arg_nodes[0]))
            if name == "ReverseSolution":
                obj.reverse = val
            else:
                obj.preserve = val
            return UNKNOWN
        if name == "Clear":
            obj.groups = []
            return UNKNOWN
        if name == "Execute":
            if len(arg_nodes) != 2:
                raise Stop("line %d: ClipperOffset::Execute with %d arguments" % (line, len(arg_nodes)))
            delta = float_arg(self.ev(arg_nodes[0]))
            out = self.ev(arg_nodes[1])
            tree = isinstance(out, TreeV)
            if arg_nodes[1][0] == "id":
                self.set_var(short_name(arg_nodes[1][1]), UNKNOWN)
            joins = set((j, e) for _, j, e in obj.groups)
            if len(joins) > 1:
                raise Stop("line %d: ClipperOffset with mixed join or end types" % line)
            if not obj.groups:
                join, end = "Round", "Polygon"
                inputs = []
            else:
                _, join, end = obj.groups[0]
                inputs = []
                for paths, _j, _e in obj.groups:
                    closed = 1 if end == "Polygon" else 0
                    inputs.extend((closed, p) for p in paths)
            self.emit(inputs, inflate_op(delta, join, end, obj.miter, obj.arc, obj.reverse, obj.preserve, tree),
                      line)
            return UNKNOWN
        raise Stop("line %d: ClipperOffset method %s not supported" % (line, name))

    def emit(self, inputs, op, line):
        self.count += 1
        name = "official.%s.%d" % (self.test, self.count)
        self.cases.append((name, [(closed, list(path)) for closed, path in inputs], op))


def written_names(node, interp):
    """Names of the non-const variables a sub-tree may write: assignment targets, ++/--, non-const call
    arguments and receivers of method calls."""
    names = []

    def base_name(n):
        while isinstance(n, tuple) and n and n[0] in ("index", "member"):
            n = n[1]
        return short_name(n[1]) if isinstance(n, tuple) and n and n[0] == "id" else None

    def visit(n):
        if isinstance(n, list):
            for x in n:
                visit(x)
            return
        if not isinstance(n, tuple) or not n:
            return
        tag = n[0]
        if tag == "assign":
            names.append(base_name(n[2]))
        elif tag in ("preinc", "post"):
            names.append(base_name(n[2]))
        elif tag == "call":
            for a in n[2]:
                if a[0] == "id":
                    names.append(short_name(a[1]))
        elif tag == "mcall":
            names.append(base_name(n[1]))
            for a in n[3]:
                if a[0] == "id":
                    names.append(short_name(a[1]))
        for x in n[1:]:
            visit(x)

    visit(node)
    out = []
    for name in names:
        if name is None:
            continue
        var = interp.find(name)
        if var is not None and not var.const:
            out.append(name)
    return out


def line_of(arg_nodes):
    return arg_line(arg_nodes) if arg_nodes else 0


def arg_line(arg_nodes):
    for a in arg_nodes:
        found = find_line(a)
        if found:
            return found
    return 0


def find_line(node):
    if isinstance(node, tuple) and node:
        if node[0] == "id" and len(node) == 3:
            return node[2]
        for x in node[1:]:
            found = find_line(x)
            if found:
                return found
    if isinstance(node, list):
        for x in node:
            found = find_line(x)
            if found:
                return found
    return 0


def make_path(args):
    if len(args) != 1 or not isinstance(args[0], BraceV):
        raise Stop("MakePath argument is not a literal list")
    flat = args[0]
    if len(flat) % 2:
        raise Stop("MakePath with an odd number of coordinates")
    vals = [to_int_coord(v) for v in flat]
    return PathV([(vals[i], vals[i + 1]) for i in range(0, len(vals), 2)])


def enum_arg(v, typ, allowed):
    if isinstance(v, Enum) and v.typ == typ and v.name in allowed:
        return v.name
    raise Stop("a %s value is not known" % typ)


def float_arg(v):
    if v is UNKNOWN:
        raise Stop("a number is not known")
    if isinstance(v, bool) or not is_num(v):
        raise Stop("a number is expected")
    return float(v)


def truthy_arg(v):
    if v is UNKNOWN:
        raise Stop("a flag is not known")
    return truthy(v)


def rect_arg(v):
    if isinstance(v, RectV):
        return v
    raise Stop("a rectangle is not known")


def recover(parser):
    """Skip the rest of a statement that did not parse (to its ';' or its closing '}' at depth 0)."""
    depth = 0
    while True:
        tk = parser.t[parser.i]
        if tk.kind == "eof":
            return
        parser.i += 1
        if tk.kind != "op":
            continue
        if tk.val in ("(", "[", "{"):
            depth += 1
        elif tk.val in (")", "]"):
            depth -= 1
        elif tk.val == "}":
            depth -= 1
            if depth <= 0:
                return
        elif tk.val == ";" and depth <= 0:
            return


def convert_test(suite, test, body, notes):
    """Interpret one TEST. Returns (cases, status); the cases found before a stop are kept.
    A top-level statement that does not parse is noted and skipped; the others are still converted."""
    cases = []
    interp = Interpreter(suite, test, cases, notes)
    parser = Parser(body)
    stmts = []
    unparsed = 0
    while parser.peek().kind != "eof":
        start = parser.i
        try:
            stmts.append(parser.parse_stmt())
        except ParseError as e:
            unparsed += 1
            notes.append("statement not converted: %s" % e)
            parser.i = start
            recover(parser)
    if unparsed:
        notes.append("%d statement(s) of the TEST could not be parsed and were skipped" % unparsed)
    try:
        interp.run(stmts)
        status = "complete"
    except Stop as s:
        status = "stopped: %s" % s.reason
    except ReturnSignal:
        status = "complete (return)"
    except (BreakSignal, ContinueSignal):
        status = "stopped: break or continue outside a loop"
    except UnknownCondition:
        status = "stopped: a condition depends on a value the converter does not know"
    return cases, status


def official_cases(fork_dir, base, manifest):
    listing = git(fork_dir, ["ls-tree", "-r", "--name-only", base, TESTS_DIR]).decode("utf-8", "replace")
    files = sorted(p for p in listing.split("\n") if p.endswith(".cpp"))
    if not files:
        raise SystemExit("no test file in %s at %s" % (TESTS_DIR, base))
    all_cases = []
    seen = set()
    for path in files:
        text = git(fork_dir, ["show", "%s:%s" % (base, path)]).decode("utf-8", "replace")
        file_name = os.path.basename(path)
        try:
            pre = preprocess(text)
            toks = tokenize(pre)
            tests = list(find_tests(toks))
        except ParseError as e:
            manifest.append("%s: not converted: %s" % (file_name, e))
            continue
        if not tests:
            manifest.append("%s: no TEST" % file_name)
            continue
        for suite, test, body, line in tests:
            if test in seen:
                raise SystemExit("duplicate TEST name %s" % test)
            seen.add(test)
            notes = []
            cases, status = convert_test(suite, test, body, notes)
            all_cases.extend(cases)
            manifest.append("%s %s (line %d): %d case(s); %s" % (file_name, test, line, len(cases), status))
            for note in notes:
                manifest.append("    note: %s" % note)
    return all_cases


def git(repo, args):
    """Run a read-only git command in the fork; returns its standard output as bytes."""
    proc = subprocess.run(["git", "-C", repo] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if proc.returncode != 0:
        raise SystemExit("git %s failed: %s" % (" ".join(args), proc.stderr.decode("utf-8", "replace").strip()))
    return proc.stdout


# ---------------------------------------------------------------- boundary and reference cases

def boundary_cases():
    sq = lambda x0, y0, x1, y1: [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    out = []
    out.append(("boundary.empty-input.clip-union", [], clip_op("Union", "NonZero", 0, 0, False, True, False)))
    out.append(("boundary.empty-input.inflate-round",
                [], inflate_op(10.0, "Round", "Polygon", 2.0, 0.0, False, False, False)))
    out.append(("boundary.single-point.inflate-round",
                [(1, [(0, 0)])], inflate_op(1000.0, "Round", "Polygon", 2.0, 0.0, False, False, False)))
    out.append(("boundary.single-point.clip-union",
                [(1, [(0, 0)])], clip_op("Union", "NonZero", 1, 0, False, True, False)))
    rep = [(0, 0), (0, 0), (1000, 0), (1000, 0), (1000, 1000), (1000, 1000), (0, 1000), (0, 1000)]
    over = [(500, 500), (500, 500), (1500, 500), (1500, 1500), (500, 1500)]
    out.append(("boundary.repeated-vertices.clip-union",
                [(1, rep), (1, over)], clip_op("Union", "NonZero", 1, 0, False, True, False)))
    out.append(("boundary.repeated-vertices.clip-difference",
                [(1, rep), (1, over)], clip_op("Difference", "NonZero", 1, 0, False, True, False)))
    out.append(("boundary.touching-one-vertex.clip-union",
                [(1, sq(0, 0, 1000, 1000)), (1, sq(1000, 1000, 2000, 2000))],
                clip_op("Union", "NonZero", 1, 0, False, True, False)))
    out.append(("boundary.touching-one-vertex.clip-intersection",
                [(1, sq(0, 0, 1000, 1000)), (1, sq(1000, 1000, 2000, 2000))],
                clip_op("Intersection", "NonZero", 1, 0, False, True, False)))
    big = 500000000  # a 1,000 m frame centered on the origin, in micrometers
    out.append(("boundary.frame-1000m.clip-difference",
                [(1, sq(-big, -big, big, big)), (1, sq(-big, -big, 0, 0))],
                clip_op("Difference", "NonZero", 1, 0, False, True, False)))
    top = 1000000000  # the frame from 0 to 1,000 m: its far corner is at the limit of the frame
    out.append(("boundary.frame-1000m.corner-intersection",
                [(1, sq(0, 0, top, top)), (1, sq(top - 1000, top - 1000, top, top))],
                clip_op("Intersection", "NonZero", 1, 0, False, True, False)))
    out.append(("boundary.frame-1000m.inflate-miter",
                [(1, sq(0, 0, top, top))], inflate_op(1000.0, "Miter", "Polygon", 2.0, 0.0, False, False, False)))
    out.append(("boundary.open-butt-zero.inflate-polyline",
                [(0, [(0, 0), (1000, 0), (1000, 1000)])],
                inflate_op(0.0, "Round", "Butt", 2.0, 0.0, False, False, False)))
    out.append(("boundary.open-butt-zero.inflate-segment",
                [(0, [(0, 0), (1000, 0)])],
                inflate_op(0.0, "Miter", "Butt", 2.0, 0.0, False, False, False)))
    return out


def mm_to_um(v):
    """A millimeter value of vectors-006.json as an integer number of micrometers (exact, or refused)."""
    if isinstance(v, bool) or not is_num(v):
        raise Stop("a coordinate is not a number")
    scaled = float(v) * 1000.0
    rounded = round(scaled)
    if abs(scaled - rounded) > 1e-6:
        raise Stop("a coordinate is not a whole number of micrometers")
    return int(rounded)


def reference_cases(vectors_path, notes):
    """Reference cases of the path computation (contract "Corpus"), in two parts:

    - the outline minus exclusions of the reference project (T045): not generated, the project is not built;
    - the region of each case of core/tests/vectors-006.json (T014): outline minus exclusions, as a difference
      of the frame outline (subject) and of its exclusions (clips), in micrometers. The file holds no
      rectangles: the widened tangent segments of the steps are not in it and are not generated here.
    """
    out = []
    if os.path.isfile(REFERENCE_FIXTURE):
        notes.append("reference.outline-minus-exclusions: skipped: the reference project of T045 is present but its "
                     "outline is not read by this generator yet")
    else:
        notes.append("reference.outline-minus-exclusions: skipped: not yet generated (needs the reference project of "
                     "T045, core/tests/path/fixtures/reference_project.hpp is absent)")
    if not os.path.isfile(vectors_path):
        notes.append("reference.vectors-006: skipped: not yet generated (core/tests/vectors-006.json is absent, T014)")
        return out
    with open(vectors_path, "r", encoding="utf-8") as fh:
        data = json.load(fh)
    cases = data.get("cases") if isinstance(data, dict) else None
    if not isinstance(cases, list):
        notes.append("reference.vectors-006: skipped: layout not recognized (no top-level list 'cases')")
        return out
    notes.append("reference.vectors-006: the file holds no rectangle; widened tangent segments are not generated")
    for index, case in enumerate(cases):
        try:
            label = str(case["id"])
            frame = case["input"]["frame"]
            outline = PathV(((mm_to_um(p[0]), mm_to_um(p[1])) for p in frame["outline_mm"]))
            clips = []
            for poly in frame.get("exclusions_mm") or []:
                clips.append(PathV(((mm_to_um(p[0]), mm_to_um(p[1])) for p in poly)))
        except (Stop, KeyError, TypeError, IndexError) as s:
            notes.append("reference.vectors-006 case %d: skipped: %s" % (index, getattr(s, "reason", s)))
            continue
        inputs = [(1, list(outline))] + [(1, list(c)) for c in clips]
        out.append(("reference.%s.region" % label, inputs, clip_op("Difference", "NonZero", 1, 0, False, True, False)))
    return out


# ---------------------------------------------------------------- writing

def render(name, inputs, op):
    lines = ["case %s" % name, "in %d" % len(inputs)]
    for closed, pts in inputs:
        lines.append("path %d %d" % (len(pts), closed))
        for x, y in pts:
            lines.append("%d %d" % (x, y))
    lines.append(op)
    return "\n".join(lines) + "\n"


def write_corpus(out_dir, cases):
    names = [c[0] for c in cases]
    if len(set(names)) != len(names):
        raise SystemExit("duplicate case names")
    for name in names:
        if not NAME_OK.match(name):
            raise SystemExit("case name not usable as a file name: %s" % name)
    os.makedirs(out_dir, exist_ok=True)
    wanted = {}
    for name, inputs, op in sorted(cases, key=lambda c: c[0]):
        wanted[name + ".txt"] = render(name, inputs, op)
    for existing in os.listdir(out_dir):
        if existing.endswith(".txt") and existing not in wanted:
            os.remove(os.path.join(out_dir, existing))
    for fname in sorted(wanted):
        path = os.path.join(out_dir, fname)
        data = wanted[fname].encode("utf-8")
        if os.path.isfile(path):
            with open(path, "rb") as fh:
                if fh.read() == data:
                    continue
        with open(path, "wb") as fh:
            fh.write(data)
    return wanted


def main(argv):
    parser = argparse.ArgumentParser(description="Generate the Clipper2 corpus of spec 006 (T018).")
    parser.add_argument("--out", default=OUT_DIR, help="output directory (default core/tests/clipper2-corpus)")
    parser.add_argument("--fork", default=FORK_DIR, help="Clipper2 fork repository (read only)")
    parser.add_argument("--base", default=BASE_COMMIT, help="base commit of the fork read for CPP/Tests")
    parser.add_argument("--vectors", default=VECTORS_PATH, help="vectors-006.json (reference cases)")
    parser.add_argument("--manifest", help="also write the per-test review manifest to this file")
    args = parser.parse_args(argv)
    git(args.fork, ["rev-parse", "--verify", args.base + "^{commit}"])

    manifest = []
    cases = official_cases(args.fork, args.base, manifest)
    cases.extend(boundary_cases())
    notes = []
    cases.extend(reference_cases(args.vectors, notes))

    written = write_corpus(args.out, cases)
    counts = {"official": 0, "boundary": 0, "reference": 0}
    for fname in written:
        counts[fname.split(".", 1)[0]] += 1
    total_bytes = sum(len(v.encode("utf-8")) for v in written.values())
    print("official cases: %d" % counts["official"])
    print("boundary cases: %d" % counts["boundary"])
    print("reference cases: %d" % counts["reference"])
    print("total cases: %d, files: %d, bytes: %d" % (len(written), len(written), total_bytes))
    lines = manifest + ["reference: %s" % n for n in notes]
    text = "\n".join(lines) + "\n"
    if args.manifest:
        with open(args.manifest, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
