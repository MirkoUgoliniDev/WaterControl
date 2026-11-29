import io
def tokenize(s):
    i, n = 0, len(s)
    while i < n:
        c = s[i]
        if c.isspace(): i += 1; continue
        if c in "()": yield c; i += 1; continue
        if c == '"':
            j = i + 1
            while True:
                if s[j] == "\\": j += 2; continue
                if s[j] == '"': break
                j += 1
            yield s[i+1:j]; i = j + 1; continue
        j = i
        while j < n and not s[j].isspace() and s[j] not in "()": j += 1
        yield s[i:j]; i = j
def parse(s):
    stack = [[]]
    for t in tokenize(s):
        if t == "(": stack.append([])
        elif t == ")":
            l = stack.pop(); stack[-1].append(l)
        else: stack[-1].append(t)
    return stack[0][0]
def kids(node, key): return [x for x in node if isinstance(x, list) and x and x[0] == key]
def kid(node, key):
    k = kids(node, key); return k[0] if k else None
def load(path):
    root = parse(io.open(path, encoding="utf8").read())
    comps = {}
    for c in kids(kid(root, "components"), "comp"):
        ref = kid(c, "ref")[1]
        sp = kid(c, "sheetpath"); tst = kid(c, "tstamps")
        comps[ref] = dict(value=kid(c, "value")[1], footprint=(kid(c, "footprint") or ["", ""])[1],
                          sheetpath=sp[1][1] if sp else "", sheettst=sp[2][1] if sp else "", tstamp=tst[1] if tst else "",
                          fields={kid(f, "name")[1]: (f[2] if len(f) > 2 and isinstance(f[2], str) else "") for f in kids(kid(c, "fields") or [], "field")})
    nets = {}
    for n in kids(kid(root, "nets"), "net"):
        name = kid(n, "name")[1]
        nets[name] = [(kid(x, "ref")[1], kid(x, "pin")[1]) for x in kids(n, "node")]
    return comps, nets
if __name__ == "__main__":
    import sys
    comps, nets = load(sys.argv[1])
    print(len(comps), "componenti")
    for r, c in sorted(comps.items()): print("  %-5s %-22s %s  [%s]" % (r, c["value"][:22], c["footprint"], c["sheetpath"]))
    for name, nodes in nets.items():
        if not name.startswith("unconnected"): print("%-22s %s" % (name, " ".join("%s.%s" % n for n in nodes)))
    print("unconnected:", sum(1 for n in nets if n.startswith("unconnected")))
