#!/usr/bin/env python
"""Independent checker of the PDF templates written by Loomora (spec 004, T069).

Standard library only (Python 3.8+). It shares no code with the library under test: it parses the
file itself, reports what it finds and compares it with the expectations given on the command line.

What is read
  - The classic cross-reference table (startxref, xref, trailer). Every in-use entry must point to
    "N G obj" with the same N. Only the classic table is handled (PDF 1.4 writes no object stream).
  - The page tree from /Root: /Pages nodes with /Kids and /Count, /Page leaves. The MediaBox is
    inherited from the parent nodes when the page has none.
  - The content of each page (/Contents, one stream or an array): FlateDecode or no filter. Only the
    two markers below are read; the rest of the content is not interpreted.

Markers in the content stream (the writer must emit them exactly; a marker line followed by any other
form is reported as malformed):
  - registration mark: the comment line "% registration mark", then one line made of the operators of
    a cross of two strokes, in this order:
        x1 y1 m x2 y2 l x3 y3 m x4 y4 l S
  - overlap band: the comment line "% overlap band", then one line made of a stroked rectangle:
        x y w h re S
    The width of the band is min(|w|, |h|) in points, converted to millimetres (1 pt = 25.4 / 72 mm).

Sizes: MediaBox and operands are PDF points. Tolerance on sizes and overlaps: 0.01 mm. A page size
(A4 or A3) matches in either orientation.

Output: one line per fact (page count, size, marks, bands); one line starting with "FAIL" per failed
check. Exit status: 0 when every expectation holds, 1 otherwise, 2 on a usage error.
"""
import argparse
import re
import sys
import zlib
from collections import namedtuple

TOL_MM = 0.01
PT_TO_MM = 25.4 / 72.0
PAGE_SIZES_MM = {"A4": (210.0, 297.0), "A3": (297.0, 420.0)}
MAX_DEPTH = 32
MARK_COMMENT = "% registration mark"
BAND_COMMENT = "% overlap band"

WS = frozenset(b" \t\r\n\x0c\x00")
DELIMS = frozenset(b"()<>[]{}/%")
NUM_RE = re.compile(rb"^[+-]?(\d+\.?\d*|\.\d+)$")

Expect = namedtuple("Expect", "pages page_size overlap_mm min_marks")
Ref = namedtuple("Ref", "num gen")
Page = namedtuple("Page", "number node attrs")


class PdfError(Exception):
    pass


class Name(str):
    """A PDF name, without the slash."""


class Stream(object):
    def __init__(self, dictionary, raw):
        self.dict = dictionary
        self.raw = raw

    def decoded(self):
        filt = self.dict.get("Filter")
        if filt is None:
            filters = []
        elif isinstance(filt, list):
            filters = filt
        else:
            filters = [filt]
        data = self.raw
        for name in filters:
            if name != "FlateDecode":
                raise PdfError("unsupported stream filter /%s" % name)
            try:
                data = zlib.decompress(data)
            except zlib.error as exc:
                raise PdfError("FlateDecode stream does not decompress: %s" % exc)
        return data


class Lexer(object):
    def __init__(self, data, pos=0):
        self.data = data
        self.pos = pos

    def skip_ws(self):
        d = self.data
        p = self.pos
        n = len(d)
        while p < n:
            c = d[p]
            if c in WS:
                p += 1
            elif c == 0x25:  # '%': comment to the end of the line
                while p < n and d[p] not in (0x0A, 0x0D):
                    p += 1
            else:
                break
        self.pos = p

    def token(self):
        self.skip_ws()
        d = self.data
        p = self.pos
        start = p
        while p < len(d) and d[p] not in WS and d[p] not in DELIMS:
            p += 1
        if p == start:
            raise PdfError("token expected at byte %d" % start)
        self.pos = p
        return d[start:p]

    def _name(self):
        d = self.data
        p = self.pos
        start = p
        while p < len(d) and d[p] not in WS and d[p] not in DELIMS:
            p += 1
        self.pos = p
        return d[start:p].decode("latin-1")

    def _literal(self):
        d = self.data
        start = self.pos
        p = start + 1
        depth = 1
        while p < len(d):
            c = d[p]
            if c == 0x5C:  # backslash: skip the escaped byte
                p += 2
                continue
            if c == 0x28:
                depth += 1
            elif c == 0x29:
                depth -= 1
                if depth == 0:
                    self.pos = p + 1
                    return d[start:p + 1]
            p += 1
        raise PdfError("unterminated literal string at byte %d" % start)

    def _dict(self):
        result = {}
        while True:
            self.skip_ws()
            if self.data[self.pos:self.pos + 2] == b">>":
                self.pos += 2
                return result
            key = self.value()
            if not isinstance(key, Name):
                raise PdfError("dictionary key is not a name at byte %d" % self.pos)
            result[str(key)] = self.value()

    def _array(self):
        result = []
        while True:
            self.skip_ws()
            if self.pos >= len(self.data):
                raise PdfError("unterminated array")
            if self.data[self.pos] == 0x5D:  # ']'
                self.pos += 1
                return result
            result.append(self.value())

    def value(self):
        self.skip_ws()
        d = self.data
        p = self.pos
        if p >= len(d):
            raise PdfError("unexpected end of file")
        c = d[p]
        if c == 0x2F:  # '/'
            self.pos = p + 1
            return Name(self._name())
        if c == 0x3C and d[p + 1:p + 2] == b"<":
            self.pos = p + 2
            return self._dict()
        if c == 0x3C:  # hexadecimal string, kept raw
            end = d.find(b">", p)
            if end < 0:
                raise PdfError("unterminated hexadecimal string at byte %d" % p)
            self.pos = end + 1
            return d[p:end + 1]
        if c == 0x5B:  # '['
            self.pos = p + 1
            return self._array()
        if c == 0x28:  # '('
            return self._literal()
        tok = self.token()
        if NUM_RE.match(tok):
            if b"." in tok:
                return float(tok)
            number = int(tok)
            if number >= 0:  # "num gen R" is a reference
                save = self.pos
                try:
                    gen = self.token()
                    if gen.isdigit() and self.token() == b"R":
                        return Ref(number, int(gen))
                except PdfError:
                    pass
                self.pos = save
            return number
        if tok == b"true":
            return True
        if tok == b"false":
            return False
        if tok == b"null":
            return None
        raise PdfError("unexpected keyword %r at byte %d" % (tok.decode("latin-1"), p))


class Document(object):
    def __init__(self, data):
        self.data = data
        self.offsets = {}
        self.trailer = None
        self._cache = {}
        self._read_xref()
        self._check_objects()

    def _read_xref(self):
        d = self.data
        if not d.startswith(b"%PDF-1."):
            raise PdfError("no %PDF-1. header")
        i = d.rfind(b"startxref")
        if i < 0:
            raise PdfError("startxref missing")
        lex = Lexer(d, i + len(b"startxref"))
        try:
            xref_pos = int(lex.token().decode("ascii"))
        except ValueError:
            raise PdfError("startxref offset is not a number")
        if d[xref_pos:xref_pos + 4] != b"xref":
            raise PdfError("no xref table at offset %d" % xref_pos)
        lex = Lexer(d, xref_pos + 4)
        while True:
            lex.skip_ws()
            if d[lex.pos:lex.pos + 7] == b"trailer":
                break
            try:
                first = int(lex.token().decode("ascii"))
                count = int(lex.token().decode("ascii"))
                for k in range(count):
                    offset = int(lex.token().decode("ascii"))
                    lex.token()  # generation
                    kind = lex.token()
                    if kind == b"n":
                        self.offsets[first + k] = offset
                    elif kind != b"f":
                        raise PdfError("xref entry of kind %r" % kind)
            except ValueError:
                raise PdfError("malformed xref subsection at byte %d" % lex.pos)
        lex.pos += len(b"trailer")
        self.trailer = lex.value()
        if not isinstance(self.trailer, dict):
            raise PdfError("trailer is not a dictionary")

    def _check_objects(self):
        for num in sorted(self.offsets):
            offset = self.offsets[num]
            lex = Lexer(self.data, offset)
            try:
                got = int(lex.token().decode("ascii"))
                lex.token()
                keyword = lex.token()
            except (PdfError, ValueError):
                got, keyword = None, None
            if got != num or keyword != b"obj":
                raise PdfError("xref entry %d: offset %d does not start object %d" % (num, offset, num))

    def get(self, num):
        if num in self._cache:
            return self._cache[num]
        if num not in self.offsets:
            raise PdfError("object %d is not in the xref table" % num)
        lex = Lexer(self.data, self.offsets[num])
        lex.token()
        lex.token()
        lex.token()
        obj = lex.value()
        lex.skip_ws()
        if self.data[lex.pos:lex.pos + 6] == b"stream":
            if not isinstance(obj, dict):
                raise PdfError("object %d has a stream but no dictionary" % num)
            obj = Stream(obj, self._stream_bytes(obj, lex.pos + 6))
        self._cache[num] = obj
        return obj

    def resolve(self, value):
        if isinstance(value, Ref):
            return self.get(value.num)
        return value

    def _stream_bytes(self, dictionary, pos):
        d = self.data
        p = pos
        if d[p:p + 2] == b"\r\n":
            p += 2
        elif d[p:p + 1] in (b"\n", b"\r"):
            p += 1
        else:
            raise PdfError("stream keyword not followed by an end of line")
        length = self.resolve(dictionary.get("Length"))
        if isinstance(length, int) and length >= 0:
            after = Lexer(d, p + length)
            after.skip_ws()
            if d[after.pos:after.pos + 9] == b"endstream":
                return d[p:p + length]
        end = d.find(b"endstream", p)
        if end < 0:
            raise PdfError("stream without endstream")
        raw = d[p:end]
        if raw.endswith(b"\r\n"):
            raw = raw[:-2]
        elif raw.endswith(b"\n") or raw.endswith(b"\r"):
            raw = raw[:-1]
        return raw


def collect_pages(doc):
    root = doc.trailer.get("Root")
    if not isinstance(root, Ref):
        raise PdfError("trailer has no /Root")
    catalog = doc.get(root.num)
    if not isinstance(catalog, dict) or catalog.get("Type") != "Catalog":
        raise PdfError("/Root is not a catalog")
    if not isinstance(catalog.get("Pages"), Ref):
        raise PdfError("catalog has no /Pages reference")
    pages = []

    def walk(ref, inherited, depth):
        if depth > MAX_DEPTH:
            raise PdfError("page tree deeper than %d" % MAX_DEPTH)
        node = doc.get(ref.num)
        if not isinstance(node, dict):
            raise PdfError("page tree object %d is not a dictionary" % ref.num)
        attrs = dict(inherited)
        for key in ("MediaBox", "Resources"):
            if key in node:
                attrs[key] = node[key]
        if node.get("Type") == "Pages":
            kids = node.get("Kids")
            if not isinstance(kids, list):
                raise PdfError("page tree node %d has no /Kids" % ref.num)
            before = len(pages)
            for kid in kids:
                if not isinstance(kid, Ref):
                    raise PdfError("page tree node %d: /Kids entry is not a reference" % ref.num)
                walk(kid, attrs, depth + 1)
            if node.get("Count") != len(pages) - before:
                raise PdfError("/Count of page tree node %d is %s, %d pages below"
                               % (ref.num, node.get("Count"), len(pages) - before))
        elif node.get("Type") == "Page":
            pages.append(Page(len(pages) + 1, node, attrs))
        else:
            raise PdfError("object %d is neither /Pages nor /Page" % ref.num)

    walk(catalog["Pages"], {}, 0)
    return pages


def page_content(doc, page):
    contents = page.node.get("Contents")
    if contents is None:
        return b""
    refs = contents if isinstance(contents, list) else [contents]
    parts = []
    for ref in refs:
        stream = doc.resolve(ref)
        if not isinstance(stream, Stream):
            raise PdfError("page %d: /Contents is not a stream" % page.number)
        parts.append(stream.decoded())
    return b"\n".join(parts)


def is_number(token):
    try:
        float(token)
        return True
    except ValueError:
        return False


def shape_matches(tokens, shape):
    if len(tokens) != len(shape):
        return False
    for token, kind in zip(tokens, shape):
        if kind == "n":
            if not is_number(token):
                return False
        elif token != kind:
            return False
    return True


CROSS_SHAPE = ["n", "n", "m", "n", "n", "l", "n", "n", "m", "n", "n", "l", "S"]
BAND_SHAPE = ["n", "n", "n", "n", "re", "S"]


def scan_markers(text):
    """Returns (number of registration marks, widths of the overlap bands in points, malformed lines)."""
    lines = text.split("\n")
    marks = 0
    bands = []
    malformed = []
    for index, line in enumerate(lines):
        stripped = line.strip()
        if stripped not in (MARK_COMMENT, BAND_COMMENT):
            continue
        follow = index + 1
        while follow < len(lines) and not lines[follow].strip():
            follow += 1
        tokens = lines[follow].split() if follow < len(lines) else []
        if stripped == MARK_COMMENT:
            if shape_matches(tokens, CROSS_SHAPE):
                marks += 1
            else:
                malformed.append("line %d: registration mark" % (follow + 1))
        else:
            if shape_matches(tokens, BAND_SHAPE):
                w = abs(float(tokens[2]))
                h = abs(float(tokens[3]))
                bands.append(min(w, h))
            else:
                malformed.append("line %d: overlap band" % (follow + 1))
    return marks, bands, malformed


def check_file(data, expect):
    """Returns (report lines, number of failed checks)."""
    lines = []
    failures = [0]

    def fail(message):
        failures[0] += 1
        lines.append("FAIL " + message)

    try:
        doc = Document(data)
        pages = collect_pages(doc)
    except PdfError as exc:
        fail("structure: %s" % exc)
        return lines, failures[0]
    lines.append("pages: %d" % len(pages))
    if expect.pages is not None and len(pages) != expect.pages:
        fail("pages: expected %d, found %d" % (expect.pages, len(pages)))
    for page in pages:
        try:
            box = doc.resolve(page.attrs.get("MediaBox"))
            if not isinstance(box, list) or len(box) != 4 or not all(isinstance(v, (int, float)) for v in box):
                fail("page %d: no MediaBox" % page.number)
                continue
            width_mm = abs(box[2] - box[0]) * PT_TO_MM
            height_mm = abs(box[3] - box[1]) * PT_TO_MM
            lines.append("page %d: MediaBox %.3f x %.3f pt (%.2f x %.2f mm)"
                         % (page.number, abs(box[2] - box[0]), abs(box[3] - box[1]), width_mm, height_mm))
            if expect.page_size is not None:
                want = sorted(PAGE_SIZES_MM[expect.page_size])
                got = sorted([width_mm, height_mm])
                if abs(got[0] - want[0]) > TOL_MM or abs(got[1] - want[1]) > TOL_MM:
                    fail("page %d: size %.2f x %.2f mm, expected %s %.0f x %.0f mm in either orientation"
                         % (page.number, width_mm, height_mm, expect.page_size, want[0], want[1]))
            marks, bands, malformed = scan_markers(page_content(doc, page).decode("latin-1"))
            for problem in malformed:
                fail("page %d: malformed %s" % (page.number, problem))
            lines.append("page %d: %d registration marks, %d overlap bands" % (page.number, marks, len(bands)))
            if expect.min_marks is not None and marks < expect.min_marks:
                fail("page %d: %d registration marks, expected at least %d"
                     % (page.number, marks, expect.min_marks))
            if expect.overlap_mm is not None:
                if not bands:
                    fail("page %d: no overlap band, expected %.2f mm" % (page.number, expect.overlap_mm))
                for band in bands:
                    band_mm = band * PT_TO_MM
                    lines.append("page %d: overlap band %.3f mm" % (page.number, band_mm))
                    if abs(band_mm - expect.overlap_mm) > TOL_MM:
                        fail("page %d: overlap band %.3f mm, expected %.2f mm"
                             % (page.number, band_mm, expect.overlap_mm))
        except PdfError as exc:
            fail("page %d: %s" % (page.number, exc))
    return lines, failures[0]


def build_test_pdf(page_count, overlap_mm, marks_per_page, page_mm=(210.0, 297.0)):
    """A small PDF 1.4 in memory, laid out the way the checker reads it (used by --selftest)."""
    width = page_mm[0] / PT_TO_MM
    height = page_mm[1] / PT_TO_MM
    band = overlap_mm / PT_TO_MM
    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = {}

    def add(num, body):
        offsets[num] = len(out)
        out.extend(b"%d 0 obj\n" % num + body + b"\nendobj\n")

    add(1, b"<< /Type /Catalog /Pages 2 0 R >>")
    kids = b" ".join(b"%d 0 R" % (3 + 2 * i) for i in range(page_count))
    add(2, b"<< /Type /Pages /Kids [" + kids + b"] /Count %d >>" % page_count)
    for i in range(page_count):
        page_num = 3 + 2 * i
        content_num = page_num + 1
        add(page_num, b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.4f %.4f] /Contents %d 0 R >>"
            % (width, height, content_num))
        lines = []
        for k in range(marks_per_page):
            x = 20.0 + 30.0 * k
            y = 20.0
            lines.append(MARK_COMMENT)
            lines.append("%.3f %.3f m %.3f %.3f l %.3f %.3f m %.3f %.3f l S"
                         % (x - 4, y, x + 4, y, x, y - 4, x, y + 4))
        lines.append(BAND_COMMENT)
        lines.append("0.000 0.000 %.6f 100.000 re S" % band)
        packed = zlib.compress(("\n".join(lines) + "\n").encode("latin-1"))
        add(content_num, b"<< /Length %d /Filter /FlateDecode >>\nstream\n" % len(packed) + packed + b"\nendstream")
    xref_pos = len(out)
    size = 3 + 2 * page_count
    out.extend(b"xref\n0 %d\n" % size)
    out.extend(b"0000000000 65535 f \n")
    for num in range(1, size):
        out.extend(b"%010d 00000 n \n" % offsets[num])
    out.extend(b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (size, xref_pos))
    return bytes(out)


def selftest():
    good = build_test_pdf(2, 5.0, 2)
    cases = [
        ("valid file", good, Expect(2, "A4", 5.0, 2), True),
        ("wrong page count", good, Expect(3, None, None, None), False),
        ("wrong overlap", good, Expect(None, None, 6.0, None), False),
        ("wrong page size", good, Expect(None, "A3", None, None), False),
        ("too few marks", good, Expect(None, None, None, 3), False),
        ("broken xref offset", good.replace(b"\n3 0 obj", b"\n9 0 obj", 1), Expect(2, "A4", 5.0, 2), False),
    ]
    for name, data, expect, should_pass in cases:
        _, failures = check_file(data, expect)
        if (failures == 0) != should_pass:
            print("selftest FAILED: %s (failed checks: %d)" % (name, failures))
            return 1
    print("selftest ok: %d cases" % len(cases))
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="pdf_check.py",
        description="Independent checker of the PDF templates written by Loomora (standard library only). "
                    "Reads the object structure, the page tree and the markers of the content streams "
                    "(see the module docstring for the exact operators).")
    parser.add_argument("pdf", nargs="?", help="PDF file to check")
    parser.add_argument("--pages", type=int, metavar="N", help="expected number of pages")
    parser.add_argument("--page-size", choices=sorted(PAGE_SIZES_MM),
                        help="expected page size, A4 or A3, either orientation (tolerance 0.01 mm)")
    parser.add_argument("--overlap-mm", type=float, metavar="X",
                        help="expected width of every overlap band, in mm (tolerance 0.01 mm)")
    parser.add_argument("--min-marks-per-page", type=int, metavar="N",
                        help="expected minimum number of registration marks on each page")
    parser.add_argument("--selftest", action="store_true",
                        help="check a PDF built in memory with known answers, then exit")
    args = parser.parse_args(argv)
    if args.selftest:
        return selftest()
    if args.pdf is None:
        parser.error("a PDF file is required (or --selftest)")
    try:
        with open(args.pdf, "rb") as handle:
            data = handle.read()
    except OSError as exc:
        print("FAIL file: %s" % exc)
        return 1
    expect = Expect(args.pages, args.page_size, args.overlap_mm, args.min_marks_per_page)
    lines, failures = check_file(data, expect)
    for line in lines:
        print(line)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
