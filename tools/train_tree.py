#!/usr/bin/env python3
"""Offline Lightweight Random Forest trainer & pure-C99 code generator (S2-4).

Extracts Layer-1 normalized features via build_host/fusion_replay, applies the
exact run-level 60/40 stratified holdout split from tools/eval.py to prevent
temporal leakage, trains a depth-constrained RandomForestClassifier, and emits
firmware/lib_fusion/infer_tree.c with static node tables.
"""

import argparse
import csv
from datetime import datetime, timezone
import math
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from sklearn.ensemble import RandomForestClassifier

FEATURE_NAMES = ("n_T", "n_R", "n_S", "n_G", "n_F", "n_H")
RF_N_ESTIMATORS = 5
RF_MAX_DEPTH = 3
RF_MIN_SAMPLES_LEAF = 3
RF_MAX_FEATURES = "sqrt"
RF_CLASS_WEIGHT = "balanced"
RF_RANDOM_STATE = 42
PRE_FIRE_PHASE_HINTS = ("baseline", "ambient")
POST_FIRE_PHASE_HINTS = ("recovery", "rec", "extinguished", "cooling")
INT_COLS = ("t_ms", "flags", "warmup", "insufficient")
FLOAT_COLS = ("temp", "hum", "eco2", "tvoc", "mq2_mv", "flame_mv", *FEATURE_NAMES)


def parse_opt_float(val):
    s = val.strip()
    return float(s) if s != "" else math.nan


def find_default_replay_bin(repo_root):
    for rel in ("build_host/fusion_replay.exe", "build_host/fusion_replay"):
        cand = repo_root / rel
        if cand.is_file():
            return cand
    return repo_root / "build_host/fusion_replay.exe"


def parse_args():
    repo_root = Path(__file__).resolve().parent.parent
    p = argparse.ArgumentParser(
        description="Train Lightweight Random Forest on Layer-1 features -> infer_tree.c"
    )
    p.add_argument("--input", type=Path, required=True,
                   help="CSV file or directory of *.csv files")
    p.add_argument("--out", type=Path,
                   default=repo_root / "firmware/lib_fusion/infer_tree.c",
                   help="Output C99 engine source file")
    p.add_argument("--replay-bin", type=Path, default=None,
                   help="Path to fusion_replay executable")
    p.add_argument("--base-init-ms", type=int, default=120000)
    p.add_argument("--ols-min-span-ms", type=int, default=20000)
    p.add_argument("--ols-min-samples", type=int, default=3)
    p.add_argument("--flame-inverted", action="store_true")
    return p.parse_args()


def replay_csv(replay_bin, csv_path, args):
    with tempfile.NamedTemporaryFile(suffix=".csv", delete=False) as tmp:
        tmp_path = Path(tmp.name)
    try:
        cmd = [
            str(replay_bin), str(csv_path), str(tmp_path),
            "--base-init-ms", str(args.base_init_ms),
            "--ols-min-span-ms", str(args.ols_min_span_ms),
            "--ols-min-samples", str(args.ols_min_samples),
        ]
        if args.flame_inverted:
            cmd.append("--flame-inverted")
        res = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if res.returncode != 0:
            raise RuntimeError(
                f"fusion_replay failed on {csv_path} (rc={res.returncode}): {res.stderr.strip()}"
            )
        rows = []
        with tmp_path.open("r", encoding="utf-8", errors="replace") as f:
            for row in csv.DictReader(f):
                for col in INT_COLS:
                    row[col] = int(row[col])
                for col in FLOAT_COLS:
                    row[col] = parse_opt_float(row[col])
                rows.append(row)
        return rows
    finally:
        tmp_path.unlink(missing_ok=True)


def load_runs(replay_bin, input_path, args):
    if input_path.is_dir():
        files = sorted(p for p in input_path.glob("*.csv") if p.stat().st_size > 0)
    elif input_path.is_file():
        files = [input_path]
    else:
        raise FileNotFoundError(f"Input path not found: {input_path}")
    if not files:
        raise ValueError(f"No non-empty CSV files found in {input_path}")

    runs = {}
    for fp in files:
        for row in replay_csv(replay_bin, fp, args):
            rid = row["run_id"]
            if rid == "run0" and fp.is_file() and input_path.is_dir():
                rid = fp.stem
            runs.setdefault(rid, []).append(row)
    valid_runs = {}
    for rid, rows in runs.items():
        if any(r["warmup"] == 0 for r in rows):
            valid_runs[rid] = rows
        else:
            print(f"[WARN] skip run '{rid}' (no post-warmup samples)", file=sys.stderr)
    return valid_runs


def classify_run(rows):
    labels = {r["label"].strip().lower() for r in rows}
    if "f" in labels:
        return "f"
    if "u" in labels:
        return "u"
    return "n"


def stratified_holdout_split(run_ids_by_cls):
    train_ids = set()
    val_ids = set()
    for cls in ("f", "u", "n"):
        ids = sorted(run_ids_by_cls.get(cls, []))
        if not ids:
            continue
        if len(ids) == 1:
            val_ids.add(ids[0])
            continue
        n_train = max(1, int(round(0.6 * len(ids))))
        if n_train >= len(ids):
            n_train = len(ids) - 1
        train_ids.update(ids[:n_train])
        val_ids.update(ids[n_train:])
    return train_ids, val_ids


def label_run_rows(rows, run_cls):
    has_ignite = any(r["event"].strip().lower() in ("i", "ignite") for r in rows)
    has_phase = any(r["phase"].strip() != "" for r in rows)
    fire_state = "pre"
    seen_fire = False
    xs, ys = [], []

    for r in rows:
        ev = r["event"].strip().lower()
        if ev in ("i", "ignite"):
            fire_state = "active"
        elif ev in ("e", "end"):
            fire_state = "post"

        if r["warmup"] != 0 or r["insufficient"] != 0:
            continue

        if run_cls != "f":
            y = 0
        elif has_ignite:
            if fire_state == "post":
                continue
            if fire_state == "pre":
                y = 0
            else:
                y = 1 if r["label"].strip().lower() not in ("n", "u") else 0
        elif has_phase:
            ph = r["phase"].strip().lower()
            if any(h in ph for h in POST_FIRE_PHASE_HINTS):
                continue
            y = 0 if any(h in ph for h in PRE_FIRE_PHASE_HINTS) else 1
        else:
            lbl = r["label"].strip().lower()
            if lbl == "f":
                seen_fire = True
                y = 1
            elif seen_fire:
                continue
            else:
                y = 0

        xs.append([r[name] for name in FEATURE_NAMES])
        ys.append(y)
    return xs, ys


def flatten_forest(clf):
    classes = list(clf.classes_)
    if 1 not in classes:
        raise ValueError("Trained RandomForest has no positive fire class (1)")
    c1_idx = classes.index(1)

    roots = []
    nodes = []
    for est in clf.estimators_:
        t = est.tree_
        offset = len(nodes)
        roots.append(offset)
        for i in range(t.node_count):
            left = int(t.children_left[i])
            right = int(t.children_right[i])
            if left == right:
                counts = t.value[i][0]
                total = float(counts.sum())
                p_fire = (float(counts[c1_idx]) / total) if total > 0.0 else 0.0
                nodes.append((-1, -1, -1, p_fire))
            else:
                nodes.append((int(t.feature[i]), offset + left, offset + right, float(t.threshold[i])))
    return roots, nodes


def fmt_c_float(val):
    if abs(val) < 1e-12:
        return "0.0f"
    s = f"{val:.7g}"
    if "." not in s and "e" not in s and "E" not in s:
        s += ".0"
    return s + "f"


def render_c_source(tag, source_arg, train_ids, roots, nodes):
    ts = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
    roots_str = ", ".join(f"{r}u" for r in roots)
    node_lines = []
    for idx, (feat, left, right, val) in enumerate(nodes):
        node_lines.append(
            f"    {{ {feat:2d}, {left:3d}, {right:3d}, {fmt_c_float(val):>12s} }}"
            + ("," if idx + 1 < len(nodes) else "")
        )
    nodes_block = "\n".join(node_lines)
    train_list = ", ".join(sorted(train_ids))

    return f"""/* Auto-generated by tools/train_tree.py — DO NOT EDIT BY HAND.
 * Dataset Tag : {tag}
 * Source Input: {source_arg}
 * Train Runs  : {train_list}
 * Model       : RandomForestClassifier(n_estimators={RF_N_ESTIMATORS}, max_depth={RF_MAX_DEPTH}, min_samples_leaf={RF_MIN_SAMPLES_LEAF}, max_features="{RF_MAX_FEATURES}", class_weight="{RF_CLASS_WEIGHT}", random_state={RF_RANDOM_STATE})
 * Generated   : {ts}
 */

#include "fusion_infer.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define RF_TREE_COUNT  {len(roots)}u
#define RF_NODE_COUNT  {len(nodes)}u
#define RF_MAX_STEPS   {RF_MAX_DEPTH + 2}u
#define RF_ZERO        0.0f
#define RF_ONE         1.0f
#define RF_VOTE_THRESH 0.5f
#define RF_RISK_MAX    100.0f

typedef struct {{
    int8_t  feat;  /* 0..5 = {{T, R, S, G, F, H}}; -1 = leaf */
    int16_t left;  /* child index if val <= threshold */
    int16_t right; /* child index if val >  threshold */
    float   val;   /* split threshold or P(fire) in [0..1] */
}} rf_node_t;

static const uint16_t k_rf_roots[RF_TREE_COUNT] = {{ {roots_str} }};

static const rf_node_t k_rf_nodes[RF_NODE_COUNT] = {{
{nodes_block}
}};

static float eval_single_tree(uint16_t root, const float vals[FUZZ_COUNT])
{{
    int16_t idx = (int16_t)root;
    uint8_t step;

    for (step = 0u; step < RF_MAX_STEPS; step++) {{
        if (idx < 0 || (uint16_t)idx >= RF_NODE_COUNT) {{
            return RF_ZERO;
        }}
        const rf_node_t *n = &k_rf_nodes[idx];
        if (n->feat < 0) {{
            float p = isfinite(n->val) ? n->val : RF_ZERO;
            if (p < RF_ZERO) return RF_ZERO;
            if (p > RF_ONE)  return RF_ONE;
            return p;
        }}
        if ((uint8_t)n->feat >= (uint8_t)FUZZ_COUNT) {{
            return RF_ZERO;
        }}
        idx = (vals[(uint8_t)n->feat] <= n->val) ? n->left : n->right;
    }}
    return RF_ZERO;
}}

static void tree_engine_reset(void *ctx)
{{
    (void)ctx;
}}

static float tree_engine_infer(void *ctx, const feat_t *f, infer_out_t *out)
{{
    float vals[FUZZ_COUNT];
    uint8_t valid = 0u;
    float prob_sum = RF_ZERO;
    uint32_t fired = 0u;
    float risk;
    size_t t;

    (void)ctx;
    if (out != NULL) {{
        out->risk = RF_ZERO;
        out->fired = 0u;
    }}
    if (f == NULL) {{
        return RF_ZERO;
    }}

    fuzzy_build_inputs(f, vals, &valid);
    (void)valid;

    for (t = 0u; t < RF_TREE_COUNT; t++) {{
        float p = eval_single_tree(k_rf_roots[t], vals);
        prob_sum += p;
        if (p >= RF_VOTE_THRESH) {{
            fired |= ((uint32_t)1u << t);
        }}
    }}

    risk = (prob_sum / (float)RF_TREE_COUNT) * RF_RISK_MAX;
    if (!isfinite(risk) || risk < RF_ZERO) {{
        risk = RF_ZERO;
    }} else if (risk > RF_RISK_MAX) {{
        risk = RF_RISK_MAX;
    }}

    if (out != NULL) {{
        out->risk = risk;
        out->fired = fired;
    }}
    return risk;
}}

const infer_engine_t INFER_TREE = {{
    "tree",
    tree_engine_reset,
    tree_engine_infer,
    NULL
}};
"""


def main():
    args = parse_args()
    repo_root = Path(__file__).resolve().parent.parent
    replay_bin = args.replay_bin if args.replay_bin else find_default_replay_bin(repo_root)
    if not replay_bin.is_file():
        print(f"[ERROR] fusion_replay binary not found: {replay_bin}", file=sys.stderr)
        return 2

    runs = load_runs(replay_bin, args.input, args)
    by_cls = {"f": [], "u": [], "n": []}
    run_cls_map = {}
    for rid, rows in runs.items():
        cls = classify_run(rows)
        run_cls_map[rid] = cls
        by_cls[cls].append(rid)

    train_ids, val_ids = stratified_holdout_split(by_cls)
    X_list, y_list = [], []
    for rid in sorted(train_ids):
        xs, ys = label_run_rows(runs[rid], run_cls_map[rid])
        X_list.extend(xs)
        y_list.extend(ys)

    if not X_list or len(set(y_list)) < 2:
        print("[ERROR] Training split must contain both fire (1) and non-fire (0) samples",
              file=sys.stderr)
        return 2

    X_train = np.asarray(X_list, dtype=np.float32)
    y_train = np.asarray(y_list, dtype=np.int32)
    clf = RandomForestClassifier(
        n_estimators=RF_N_ESTIMATORS,
        max_depth=RF_MAX_DEPTH,
        min_samples_leaf=RF_MIN_SAMPLES_LEAF,
        max_features=RF_MAX_FEATURES,
        class_weight=RF_CLASS_WEIGHT,
        random_state=RF_RANDOM_STATE,
    )
    clf.fit(X_train, y_train)

    roots, nodes = flatten_forest(clf)
    tag = "SAMPLE_SMOKE_TEST" if "articles" in str(args.input).lower() else "REAL_M7B"
    c_src = render_c_source(tag, str(args.input), train_ids, roots, nodes)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(c_src, encoding="utf-8")

    n_pos = int(np.sum(y_train == 1))
    n_neg = int(np.sum(y_train == 0))
    print(f"[train_tree] tag={tag} input={args.input}")
    print(f"[train_tree] train_runs({len(train_ids)})={sorted(train_ids)}")
    print(f"[train_tree] val_runs({len(val_ids)})={sorted(val_ids)}")
    print(f"[train_tree] samples={len(y_train)} (pos={n_pos}, neg={n_neg}) trees={len(roots)} nodes={len(nodes)} est_rom={len(nodes) * 12}B")
    print("[train_tree] Feature Importance:")
    for name, imp in zip(FEATURE_NAMES, clf.feature_importances_):
        print(f"  {name:<4s}: {imp:.4f}")

    c1_idx = list(clf.classes_).index(1)
    ref_vecs = (
        ("Ambient   (0,0,0,0,0,0)", [0.0, 0.0, 0.0, 0.0, 0.0, 0.0]),
        ("Smoldering(0.3,0,0.7,0.7,0,0)", [0.3, 0.0, 0.7, 0.7, 0.0, 0.0]),
        ("PeakFire  (1,1,1,1,1,0)", [1.0, 1.0, 1.0, 1.0, 1.0, 0.0]),
    )
    print("[train_tree] Reference Python Risk (predict_proba * 100):")
    for label, vec in ref_vecs:
        prob = float(clf.predict_proba(np.asarray([vec], dtype=np.float32))[0][c1_idx])
        print(f"  {label:<32s} -> {prob * 100.0:6.2f}")
    print(f"[train_tree] wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
