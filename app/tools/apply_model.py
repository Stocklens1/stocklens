#!/usr/bin/env python3
"""Copy the marathon deploy model into native/analysis.cpp.

Reads marathon/deploy_model.txt (terms, bias, probability cuts) and rewrites
the kModel table and the cut constants. Run from the project root with:
    python3 tools/apply_model.py
"""
import pathlib
import re
import sys


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    dep_path = root / "marathon" / "deploy_model.txt"
    ana_path = root / "native" / "analysis.cpp"
    dep = dep_path.read_text()
    ana = ana_path.read_text()

    bias = None
    terms = []
    cuts = {}
    for raw in dep.splitlines():
        line = raw.strip()
        if line.startswith("bias="):
            bias = float(line.split("=", 1)[1])
        elif line.startswith("term "):
            parts = line.split()
            name = parts[1]
            kv = dict(p.split("=") for p in parts[2:])
            terms.append((name, float(kv["mu"]), float(kv["sd"]), float(kv["w"])))
        elif line.startswith("cut_"):
            for tok in line.split():
                k, v = tok.split("=")
                cuts[k] = float(v)
    if not terms or bias is None or "cut_p95" not in cuts:
        print("deploy_model.txt is missing terms, bias or cuts", file=sys.stderr)
        return 1

    rows = "\n".join(
        '    {"%s", %+.6f, %.6f, %+.8f},' % (n, mu, sd, w) for n, mu, sd, w in terms
    )
    new_table = "const ModelTerm kModel[] = {\n" + rows + "\n};"
    ana2, count = re.subn(
        r"const ModelTerm kModel\[\] = \{.*?\n\};", new_table, ana, count=1, flags=re.S
    )
    if count != 1:
        print("kModel table not found in analysis.cpp", file=sys.stderr)
        return 1

    def set_const(src: str, name: str, value: float, fmt: str) -> str:
        pattern = rf"(constexpr double {name} = )[^;]+(;)"
        out, n = re.subn(
            pattern, lambda m: m.group(1) + fmt.format(value) + m.group(2), src, count=1
        )
        if n != 1:
            raise SystemExit(f"{name} not found in analysis.cpp")
        return out

    ana2 = set_const(ana2, "kModelBias", bias, "{:+.8f}")
    ana2 = set_const(ana2, "kModelBuyCut", cuts["cut_p95"], "{:.4f}")
    ana2 = set_const(ana2, "kModelUpCut", cuts["cut_p90"], "{:.4f}")
    ana2 = set_const(ana2, "kModelMedian", cuts["cut_p50"], "{:.4f}")
    ana_path.write_text(ana2)
    print(f"applied {len(terms)} terms; bias {bias:+.8f}; "
          f"Buy cut {cuts['cut_p95']:.4f}; Leans up cut {cuts['cut_p90']:.4f}; "
          f"median {cuts['cut_p50']:.4f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
