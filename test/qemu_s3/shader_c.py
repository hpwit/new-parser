#!/usr/bin/env python3
"""A script with shader functions (see ../../src/shader.cpp) as a C program.

The shader is evaluated one pixel at a time, with the arithmetic of the PIE
instructions written out: + and - saturate, a product keeps 32 bits before
its shift, a comparison is all ones or zero. run.py compiles this C on the
computer and compares what it emits with the script run by QEMU's ESP32-S3,
where the same shader is 8 pixels at a time in PIE instructions. It shares
no code with the compiler: where the two disagree, one of them is wrong.

The rest of the script is taken as C, so it stays in what the two languages
agree on: parentheses around every & | << and >>, no ^, results through
emit(int), a `void main()`.

    ./shader_c.py programs/shader_ops.sc     # prints the C
"""
import re
import sys


class Err(Exception):
    pass


# --------------------------------------------------------------- tokens
TOK = re.compile(r"\s+|//[^\n]*|/\*.*?\*/|(0[xX][0-9a-fA-F]+|\d+)|([A-Za-z_]\w*)|"
                 r"(<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^~!<>=?:;,(){}\[\]])", re.S)


def tokenize(s):
    out, i = [], 0
    while i < len(s):
        m = TOK.match(s, i)
        if not m:
            raise Err("unexpected text: %r" % s[i:i + 20])
        i = m.end()
        if m.group(1):
            out.append(("num", int(m.group(1), 0)))
        elif m.group(2):
            out.append(("id", m.group(2)))
        elif m.group(3):
            out.append(("op", m.group(3)))
    out.append(("eof", None))
    return out


# LiveScript's own priorities, not C's: & and | bind like *, << and >> like +,
# && and || alike. (^ is the power there, so a shader has no ^.)
PREC = {"||": 1, "&&": 1, "==": 2, "!=": 2, "<": 2, ">": 2, "<=": 2, ">=": 2,
        "+": 3, "-": 3, "<<": 3, ">>": 3, "*": 4, "/": 4, "%": 4, "&": 4, "|": 4}


class Parser:
    def __init__(self, toks):
        self.t, self.i = toks, 0

    def peek(self):
        return self.t[self.i]

    def next(self):
        tok = self.t[self.i]
        self.i += 1
        return tok

    def accept(self, v):
        if self.t[self.i][0] in ("op", "id") and self.t[self.i][1] == v:
            self.i += 1
            return True
        return False

    def expect(self, v):
        if not self.accept(v):
            raise Err("expected %s, found %s" % (v, self.t[self.i][1]))

    def expr(self):
        c = self.binary(1)
        if self.accept("?"):
            a = self.expr()
            self.expect(":")
            b = self.expr()
            return ("cond", c, a, b)
        return c

    def binary(self, prec):
        left = self.unary()
        while True:
            k, v = self.peek()
            if k == "op" and v == "^":
                raise Err("^ is the power in LiveScript, there is none in a shader: "
                          "compare bits with ==, or use sel()")
            if k == "op" and v in PREC and PREC[v] >= prec:
                self.next()
                left = ("bin", v, left, self.binary(PREC[v] + 1))
            else:
                return left

    def unary(self):
        k, v = self.peek()
        if k == "op" and v in ("-", "~", "!", "+"):
            self.next()
            e = self.unary()
            return e if v == "+" else ("un", v, e)
        return self.postfix()

    def postfix(self):
        k, v = self.next()
        if k == "num":
            e = ("num", v)
        elif k == "id":
            e = ("id", v)
        elif k == "op" and v == "(":
            e = self.expr()
            self.expect(")")
        else:
            raise Err("unexpected %s" % v)
        while True:
            if self.accept("("):
                args = []
                if not self.accept(")"):
                    while True:
                        args.append(self.expr())
                        if self.accept(")"):
                            break
                        self.expect(",")
                if e[0] != "id":
                    raise Err("call of something that is not a name")
                e = ("call", e[1], args)
            elif self.accept("["):
                ix = self.expr()
                self.expect("]")
                e = ("index", e, ix)
            else:
                return e

    def stmt(self):
        k, v = self.peek()
        if k == "op" and v == "{":
            self.next()
            body = []
            while not self.accept("}"):
                body.append(self.stmt())
            return ("block", body)
        if k == "id" and v in ("int", "vint16", "vrgb"):
            self.next()
            name = self.next()[1]
            init = None
            if self.accept("="):
                init = self.expr()
            self.expect(";")
            return ("decl", v, name, init)
        if k == "id" and v == "if":
            self.next()
            self.expect("(")
            c = self.expr()
            self.expect(")")
            a = self.stmt()
            b = self.stmt() if self.accept("else") else None
            return ("if", c, a, b)
        if k == "id" and v == "return":
            self.next()
            e = self.expr()
            self.expect(";")
            return ("return", e)
        name = self.next()[1]
        self.expect("=")
        e = self.expr()
        self.expect(";")
        return ("assign", name, e)


def unparse(e):
    k = e[0]
    if k == "num":
        return str(e[1]) if e[1] >= 0 else "(%d)" % e[1]
    if k == "id":
        return e[1]
    if k == "call":
        return "%s(%s)" % (e[1], ", ".join(unparse(a) for a in e[2]))
    if k == "index":
        return "%s[%s]" % (unparse(e[1]), unparse(e[2]))
    if k == "un":
        return "(%s%s)" % (e[1], unparse(e[2]))
    if k == "bin":
        return "(%s %s %s)" % (unparse(e[2]), e[1], unparse(e[3]))
    if k == "cond":
        return "(%s ? %s : %s)" % (unparse(e[1]), unparse(e[2]), unparse(e[3]))
    raise Err("unparse %r" % (e,))


def unparse_stmt(st, ind="   "):
    k = st[0]
    if k == "decl":
        return ["%sint %s%s;" % (ind, st[2], " = " + unparse(st[3]) if st[3] is not None else "")]
    if k == "assign":
        return ["%s%s = %s;" % (ind, st[1], unparse(st[2]))]
    if k == "block":
        out = []
        for s in st[1]:
            out += unparse_stmt(s, ind)
        return out
    if k == "if":
        out = ["%sif (%s)" % (ind, unparse(st[1])), ind + "{"] + unparse_stmt(st[2], ind + "   ") + [ind + "}"]
        if st[3] is not None:
            out += [ind + "else", ind + "{"] + unparse_stmt(st[3], ind + "   ") + [ind + "}"]
        return out
    raise Err("statement %s is not allowed here" % k)


def c32(v):
    return ((v + 2 ** 31) & 0xFFFFFFFF) - 2 ** 31


def const_eval(e, defs):
    """The value of an expression of numbers and #defines, or None."""
    k = e[0]
    if k == "num":
        return e[1]
    if k == "id":
        return defs.get(e[1])
    if k == "un":
        a = const_eval(e[2], defs)
        if a is None:
            return None
        return c32({"-": -a, "~": ~a, "!": int(not a)}[e[1]])
    if k == "bin":
        a, b = const_eval(e[2], defs), const_eval(e[3], defs)
        if a is None or b is None:
            return None
        op = e[1]
        if op in ("/", "%"):
            if b == 0:
                return None
            q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
            return c32(q if op == "/" else a - q * b)
        f = {"+": lambda: a + b, "-": lambda: a - b, "*": lambda: a * b, "&": lambda: a & b, "|": lambda: a | b,
             "^": lambda: a ^ b, "<<": lambda: a << (b & 31), ">>": lambda: a >> (b & 31),
             "==": lambda: int(a == b), "!=": lambda: int(a != b), "<": lambda: int(a < b), ">": lambda: int(a > b),
             "<=": lambda: int(a <= b), ">=": lambda: int(a >= b), "&&": lambda: int(bool(a) and bool(b)),
             "||": lambda: int(bool(a) or bool(b))}[op]
        return c32(f())
    return None


# ------------------------------------------------------- macro builtins
def expand(e):
    """lerp, clamp and vabs are written with the other operations."""
    k = e[0]
    if k in ("num", "id"):
        return e
    if k == "call":
        a = [expand(x) for x in e[2]]
        if e[1] == "lerp":
            return ("bin", "+", a[0], ("bin", ">>", ("bin", "*", ("bin", "-", a[1], a[0]), a[2]), ("num", 8)))
        if e[1] == "clamp":
            return ("call", "vmin", [("call", "vmax", [a[0], a[1]]), a[2]])
        if e[1] == "vabs":
            return ("call", "vmax", [a[0], ("bin", "-", ("num", 0), a[0])])
        if e[1] == "vsin":
            # a wave of -127..127, one turn is 1024: two parabolas, no table
            h = ("bin", "&", a[0], ("num", 511))
            w = ("call", "vmin", [("bin", ">>", ("bin", "*", h, ("bin", "-", ("num", 512), h)), ("num", 9)), ("num", 127)])
            return ("call", "sel", [("bin", "==", ("bin", "&", a[0], ("num", 512)), ("num", 0)), w, ("bin", "-", ("num", 0), w)])
        return ("call", e[1], a)
    if k == "index":
        return ("index", expand(e[1]), expand(e[2]))
    if k == "un":
        return ("un", e[1], expand(e[2]))
    if k == "bin":
        return ("bin", e[1], expand(e[2]), expand(e[3]))
    if k == "cond":
        return ("cond", expand(e[1]), expand(e[2]), expand(e[3]))
    raise Err("expand %r" % (e,))




class Shader:
    """One shader function, parsed, and written as C."""

    def __init__(self, name, xname, yname, body_src, defs, pixel="uint16_t"):
        self.name, self.xname, self.yname, self.defs = name, xname, yname, defs
        self.bytes3 = pixel == "CRGB"   # rgb888() / bgr888(): 3 bytes a pixel
        p = Parser(tokenize(body_src))
        self.stmts = []
        while p.peek()[0] != "eof":
            self.stmts.append(p.stmt())
        self.types = {}

    @staticmethod
    def early(st):
        t = st[2]
        if t[0] == "block" and len(t[1]) == 1:
            t = t[1][0]
        return t[1] if t[0] == "return" and st[3] is None else None

    # s: a plain int, v: a vint16, c: a vrgb
    def ty(self, e):
        k = e[0]
        if k == "num" or k == "index":
            return "s"
        if k == "id":
            return self.types.get(e[1], "s")
        if k == "call":
            if e[1] == "rgb":
                return "c"
            if e[1] in ("lut", "rgb565", "rgb565swap", "rgb888", "bgr888"):
                return "v"
            if e[1] in ("sel", "vmin", "vmax"):
                ts = [self.ty(a) for a in (e[2][1:] if e[1] == "sel" else e[2])]
                return "c" if "c" in ts else "v"
            return "s"
        if k == "un":
            return self.ty(e[2])
        if k == "bin":
            ts = (self.ty(e[2]), self.ty(e[3]))
            return "c" if "c" in ts else ("v" if "v" in ts else "s")
        return "s"

    # ---- the same shader in C, one pixel at a time
    def cgen(self, e, ctypes):
        """("s", text) | ("v", text) | ("c", (val, val, val)) for an expanded expression."""
        k = e[0]

        def vec(v):
            if v[0] == "s":
                return "((int16_t)(%s))" % v[1]
            if v[0] == "v":
                return v[1]
            raise Err("colour as vint16")

        def chans(v):
            return v[1] if v[0] == "c" else (v, v, v)

        def map1(f, a):
            return ("c", tuple(f(ch) for ch in a[1])) if a[0] == "c" else f(a)

        def map2(f, a, b):
            if a[0] == "c" or b[0] == "c":
                return ("c", tuple(f(p, q) for p, q in zip(chans(a), chans(b))))
            return f(a, b)

        def op2(op, a, b):
            if a[0] == "s" and b[0] == "s":
                return ("s", "(%s %s %s)" % (a[1], op, b[1]))
            A, B = vec(a), vec(b)
            if op == "+":
                return ("v", "VADD(%s, %s)" % (A, B))
            if op == "-":
                return ("v", "VSUB(%s, %s)" % (A, B))
            if op == "*":
                return ("v", "VMUL(%s, %s, 0)" % (A, B))
            if op in ("&", "|", "^"):
                return ("v", "((int16_t)(%s %s %s))" % (A, op, B))
            return ("v", "((int16_t)(%s %s %s ? -1 : 0))" % (A, op, B))

        if self.ty_c(e, ctypes) == "s":
            return ("s", unparse(e))
        if k == "id":
            t = ctypes[e[1]]
            return ("v", e[1]) if t == "v" else ("c", tuple(("v", "%s_%s" % (e[1], ch)) for ch in "rgb"))
        rec = lambda q: self.cgen(q, ctypes)
        if k == "un":
            a = rec(e[2])
            if e[1] == "-":
                return map1(lambda p: op2("-", ("s", "0"), p), a)
            return map1(lambda p: ("v", "((int16_t)~%s)" % vec(p)), a)
        if k == "bin":
            op = e[1]
            if op in ("<<", ">>"):
                n = const_eval(e[3], self.defs)
                if op == ">>":
                    L = e[2]
                    if L[0] == "bin" and L[1] == "*":
                        return map2(lambda p, q: ("s", "((%s * %s) >> %d)" % (p[1], q[1], n)) if p[0] == "s" and q[0] == "s"
                                    else ("v", "VMUL(%s, %s, %d)" % (vec(p), vec(q), n)), rec(L[2]), rec(L[3]))
                    return map1(lambda p: ("s", "(%s >> %d)" % (p[1], n)) if p[0] == "s"
                                else ("v", "VMUL(%s, 1, %d)" % (vec(p), n)), rec(L))
                return map1(lambda p: ("s", "(%s << %d)" % (p[1], n)) if p[0] == "s"
                            else ("v", "VMUL(%s, %d, 0)" % (vec(p), 1 << n)), rec(e[2]))
            return map2(lambda p, q: op2(op, p, q), rec(e[2]), rec(e[3]))
        if k == "call":
            name, args = e[1], e[2]
            if name == "sel":
                mv = rec(args[0])
                # a plain int (a comparison of ints is 0 or 1): all ones when it is not 0
                m = "((int16_t)-((%s) != 0))" % mv[1] if mv[0] == "s" else vec(mv)
                return map2(lambda p, q: ("v", "VSEL(%s, %s, %s)" % (m, vec(p), vec(q))), rec(args[1]), rec(args[2]))
            if name in ("vmin", "vmax"):
                return map2(lambda p, q: ("v", "%s(%s, %s)" % (name.upper(), vec(p), vec(q))), rec(args[0]), rec(args[1]))
            if name == "lut":
                return ("v", "((int16_t)%s[(uint16_t)%s])" % (args[0][1], vec(rec(args[1]))))
            if name == "rgb":
                if len(args) == 1:
                    c = unparse(args[0])
                    return ("c", (("s", "((%s >> 16) & 255)" % c), ("s", "((%s >> 8) & 255)" % c), ("s", "(%s & 255)" % c)))
                return ("c", tuple(rec(a) for a in args))
            if name in ("rgb888", "bgr888"):
                c = rec(args[0])
                return ("p3", (name == "bgr888",) + tuple(vec(ch) for ch in c[1]))
            if name in ("rgb565", "rgb565swap"):
                c = rec(args[0])
                return ("v", "%s(%s, %s, %s)" % (("PACK565" if name == "rgb565" else "PACK565S",) + tuple(vec(ch) for ch in c[1])))
        raise Err("C for %s" % unparse(e))

    def ty_c(self, e, ctypes):
        saved, self.types = self.types, ctypes
        try:
            return self.ty(e)
        finally:
            self.types = saved

    def store(self, v, ind):
        """The statement that writes pixel x_ of dst."""
        if v[0] == "p3":
            bgr, r, g, b = v[1]
            return "%sPUT888(dst, x_, %s, %s, %s);" % (ind, b if bgr else r, g, r if bgr else b)
        return "%sdst[x_] = (uint16_t)%s;" % (ind, "((int16_t)(%s))" % v[1] if v[0] == "s" else v[1])

    def c_function(self):
        n = self.name
        px = "void" if self.bytes3 else "uint16_t"   # a CRGB or uint8_t picture: bytes
        ctypes = {self.xname: "v", self.yname: "s"}
        L = ["static void sh_%s_ref(%s *dst, int w, int %s)" % (n, px, self.yname), "{",
             "   for (int x_ = 0; x_ < w; x_++)", "   {", "      int16_t %s = (int16_t)x_;" % self.xname]

        def emit(st):
            k = st[0]
            if k == "block":
                for s in st[1]:
                    emit(s)
            elif k == "if" and self.early(st) is not None:
                v = self.cgen(expand(self.early(st)), ctypes)
                L.extend(["      if (%s)" % unparse(st[1]), "      {", self.store(v, "         "),
                          "         continue;", "      }"])
            elif k == "if" or (k == "decl" and st[1] == "int") or (k == "assign" and ctypes.get(st[1], "s") == "s"):
                if k == "decl":
                    ctypes[st[2]] = "s"
                L.extend(unparse_stmt(st, "      "))
            elif k in ("decl", "assign"):
                name = st[2] if k == "decl" else st[1]
                e = st[3] if k == "decl" else st[2]
                if k == "decl":
                    ctypes[name] = {"vint16": "v", "vrgb": "c"}[st[1]]
                v = self.cgen(expand(e), ctypes)
                pre = "int16_t " if k == "decl" else ""
                if ctypes[name] == "v":
                    L.append("      %s%s = %s;" % (pre, name, "((int16_t)(%s))" % v[1] if v[0] == "s" else v[1]))
                else:
                    chs = v[1] if v[0] == "c" else (v, v, v)
                    vals = ["((int16_t)(%s))" % ch[1] if ch[0] == "s" else ch[1] for ch in chs]
                    if k == "decl":
                        for ch, val in zip("rgb", vals):
                            L.append("      int16_t %s_%s = %s;" % (name, ch, val))
                    else:   # all three from the old values
                        L.append("      {")
                        for ch, val in zip("rgb", vals):
                            L.append("         int16_t t_%s = %s;" % (ch, val))
                        for ch in "rgb":
                            L.append("         %s_%s = t_%s;" % (name, ch, ch))
                        L.append("      }")
            elif k == "return":
                v = self.cgen(expand(st[1]), ctypes)
                L.append(self.store(v, "      "))

        for st in self.stmts:
            emit(st)
        L += ["   }", "}", ""]
        L += ["void sh_%s_rows(%s *dst, int w, int y0, int y1)" % (n, px), "{",
              "   for (int y = y0; y < y1; y++)", ("      sh_%s_ref((uint8_t *)dst + (y - y0) * w * 3, w, y);" if self.bytes3 else "      sh_%s_ref(dst + (y - y0) * w, w, y);") % n, "}",
              "void sh_%s_shade(%s *dst, int w, int h)" % (n, px), "{", "   sh_%s_rows(dst, w, 0, h);" % n, "}"]
        return L


C_PRELUDE = r"""#include <stdio.h>
#include <stdint.h>
typedef int16_t s_int;
#ifdef QEMU_SAT   /* QEMU's esp32s3 stops the saturating adds at -32767 */
#define SATMIN (-32767)
#else             /* the chip: -32768 */
#define SATMIN (-32768)
#endif
static inline int16_t SAT(int v)
{
   if (v > 32767) return 32767;
   if (v < SATMIN) return SATMIN;
   return (int16_t)v;
}
#define VADD(a, b) SAT((int)(a) + (int)(b))
#define VSUB(a, b) SAT((int)(a) - (int)(b))
#define VMUL(a, b, n) ((int16_t)(((int32_t)(a) * (int32_t)(b)) >> (n)))
#define VMIN(a, b) ((int16_t)((a) < (b) ? (a) : (b)))
#define VMAX(a, b) ((int16_t)((a) > (b) ? (a) : (b)))
#define VSEL(m, a, b) ((int16_t)(((a) & (m)) | ((b) & ~(m))))
static inline int16_t PACK565(int16_t r, int16_t g, int16_t b)
{
   r = VMIN(VMAX(r, 0), 255); g = VMIN(VMAX(g, 0), 255); b = VMIN(VMAX(b, 0), 255);
   return (int16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static inline int16_t PACK565S(int16_t r, int16_t g, int16_t b)
{
   uint16_t p = (uint16_t)PACK565(r, g, b);
   return (int16_t)(uint16_t)((p << 8) | (p >> 8));
}
typedef struct { uint8_t red, green, blue; } CRGB;
/* the 3 bytes of pixel x, in the order given, each from 0 to 255 */
#define PUT888(d, x, a, b, c) do { uint8_t *p_ = (uint8_t *)(d) + 3 * (x); p_[0] = (uint8_t)VMIN(VMAX((a), 0), 255); \
   p_[1] = (uint8_t)VMIN(VMAX((b), 0), 255); p_[2] = (uint8_t)VMIN(VMAX((c), 0), 255); } while (0)
static void emit(int v) { printf("EMIT %d\n", v); }
"""


def mask_comments(src):
    return re.sub(r"//[^\n]*|/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), src, flags=re.S)


def read_defines(src):
    defs = {}
    for m in re.finditer(r"^[ \t]*#define[ \t]+(\w+)[ \t]+(.+)$", mask_comments(src), re.M):
        try:
            p = Parser(tokenize(m.group(2)))
            v = const_eval(p.expr(), defs)
            if v is not None and p.peek()[0] == "eof":
                defs[m.group(1)] = v
        except Err:
            pass
    return defs




def to_c(src):
    """The script as a C program that emits the same values."""
    masked = mask_comments(src)
    defs = read_defines(src)
    out, pos, names = [], 0, []
    for m in re.finditer(r"\bshader\s+(uint16_t|CRGB)\s+(\w+)\s*\(\s*vint16\s+(\w+)\s*,\s*int\s+(\w+)\s*\)\s*\{", masked):
        depth, i = 1, m.end()
        while depth:
            depth += {"{": 1, "}": -1}.get(masked[i], 0)
            i += 1
        sh = Shader(m.group(2), m.group(3), m.group(4), src[m.end():i - 1], defs, m.group(1))
        out.append(src[pos:m.start()])
        out.append("\n".join(sh.c_function()))
        names.append(sh.name)
        pos = i
    out.append(src[pos:])
    text = "".join(out)
    for n in names:
        text = re.sub(r"\bshade\s*\(([^;]*),\s*%s\s*\)" % n, r"sh_%s_shade(\1)" % n, text)
        text = re.sub(r"\bshadeRows\s*\(([^;]*),\s*%s\s*\)" % n, r"sh_%s_rows(\1)" % n, text)
    text = re.sub(r"^\s*external\s+[^\n]*\n", "", text, flags=re.M)
    text = re.sub(r"\bvoid\s+main\s*\(\s*\)", "static void script_main()", text)
    return C_PRELUDE + text + '\nint main()\n{\n   script_main();\n   printf("DONE\\n");\n   return 0;\n}\n'


if __name__ == "__main__":
    sys.stdout.write(to_c(open(sys.argv[1]).read()))
