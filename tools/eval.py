#!/usr/bin/env python3
"""Offline quantitative evaluator comparing Sugeno Fuzzy Logic vs single-sensor baselines.

Usage examples:
  python tools/eval.py --input articles/dataset_fire_smoldering_and_nuisance_replay.csv --base-init-ms 2000 --ols-min-span-ms 4000 --compare-rule5
  python tools/eval.py --input data/raw/ --split holdout
"""

import argparse
import csv
import math
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile


FIRE_STATES = ("ST_WARNING", "ST_FIRE")


def parse_opt_float(val):
    s = val.strip()
    return float(s) if s != "" else math.nan


def find_default_replay_bin():
    repo_root = Path(__file__).resolve().parent.parent
    for rel in ("build_host/fusion_replay.exe", "build_host/fusion_replay"):
        cand = repo_root / rel
        if cand.is_file():
            return cand
    return repo_root / "build_host/fusion_replay.exe"


def parse_args():
    p = argparse.ArgumentParser(
        description="Compare lib_fusion Sugeno Fuzzy vs B1/B2/B3 single-sensor baselines"
    )
    p.add_argument("--input", type=Path, required=True,
                   help="CSV file or directory of *.csv files")
    p.add_argument("--replay-bin", type=Path, default=None,
                   help="Path to fusion_replay executable")
    p.add_argument("--base-init-ms", type=int, default=120000)
    p.add_argument("--ols-min-span-ms", type=int, default=20000)
    p.add_argument("--ols-min-samples", type=int, default=3)
    p.add_argument("--flame-inverted", action="store_true")
    p.add_argument("--compare-rule5", action="store_true",
                   help="Compare Fuzzy_v1 default vs Fuzzy_v2_R5NL (--rule5-nl)")
    p.add_argument("--compare-tree", action="store_true",
                   help="Compare Fuzzy vs Lightweight Random Forest (--engine tree)")
    p.add_argument("--split", choices=["loor", "holdout"], default="loor",
                   help="Run-level split: Leave-One-Run-Out (loor) or 60/40 stratified (holdout)")
    p.add_argument("--out-csv", type=Path, default=None,
                   help="Optional path to write per-run summary CSV")
    return p.parse_args()


def replay_csv(replay_bin, csv_path, args, rule5_nl=False, engine="fuzzy"):
    with tempfile.NamedTemporaryFile(suffix=".csv", delete=False) as tmp:
        tmp_path = Path(tmp.name)
    try:
        cmd = [
            str(replay_bin),
            str(csv_path),
            str(tmp_path),
            "--base-init-ms", str(args.base_init_ms),
            "--ols-min-span-ms", str(args.ols_min_span_ms),
            "--ols-min-samples", str(args.ols_min_samples),
            "--engine", engine,
        ]
        if rule5_nl:
            cmd.append("--rule5-nl")
        if args.flame_inverted:
            cmd.append("--flame-inverted")

        res = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if res.returncode != 0:
            raise RuntimeError(
                f"fusion_replay failed on {csv_path} (rc={res.returncode}): {res.stderr.strip()}"
            )
        rows = []
        with tmp_path.open("r", encoding="utf-8", errors="replace") as f:
            reader = csv.DictReader(f)
            for row in reader:
                row["t_ms"] = int(row["t_ms"])
                row["temp"] = parse_opt_float(row["temp"])
                row["hum"] = parse_opt_float(row["hum"])
                row["eco2"] = parse_opt_float(row["eco2"])
                row["tvoc"] = parse_opt_float(row["tvoc"])
                row["mq2_mv"] = parse_opt_float(row["mq2_mv"])
                row["flame_mv"] = parse_opt_float(row["flame_mv"])
                row["flags"] = int(row["flags"])
                row["pred_risk"] = parse_opt_float(row["pred_risk"])
                row["warmup"] = int(row["warmup"])
                row["insufficient"] = int(row["insufficient"])
                rows.append(row)
        return rows
    finally:
        tmp_path.unlink(missing_ok=True)


def load_runs(replay_bin, input_path, args, rule5_nl=False, engine="fuzzy"):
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
        rows = replay_csv(replay_bin, fp, args, rule5_nl=rule5_nl, engine=engine)
        for row in rows:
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


def find_ignite_ms(rows, run_cls):
    if run_cls != "f":
        return None
    for r in rows:
        if r["event"].strip().lower() in ("i", "ignite"):
            return r["t_ms"]
    for r in rows:
        ph = r["phase"].strip().lower()
        if ph and ph != "baseline":
            return r["t_ms"]
    for r in rows:
        if r["label"].strip().lower() == "f" and r["warmup"] == 0:
            return r["t_ms"]
    return rows[0]["t_ms"]


def fit_baseline_thresholds(train_runs, flame_inverted):
    mq2_vals = []
    temp_vals = []
    flame_vals = []

    for rows in train_runs.values():
        if classify_run(rows) == "f":
            continue
        for r in rows:
            if r["warmup"] == 0:
                if math.isfinite(r["mq2_mv"]):
                    mq2_vals.append(r["mq2_mv"])
                if math.isfinite(r["temp"]):
                    temp_vals.append(r["temp"])
                if math.isfinite(r["flame_mv"]):
                    flame_vals.append(r["flame_mv"])

    if not mq2_vals or not temp_vals or not flame_vals:
        print("[WARN] Missing post-warmup non-fire channel in train split; using fallback thresholds",
              file=sys.stderr)
        return (
            max(mq2_vals) if mq2_vals else 1000.0,
            max(temp_vals) if temp_vals else 45.0,
            (max(flame_vals) if flame_inverted else min(flame_vals))
            if flame_vals else (2500.0 if flame_inverted else 1500.0),
        )

    theta_mq2 = max(mq2_vals)
    theta_temp = max(temp_vals)
    theta_flame = max(flame_vals) if flame_inverted else min(flame_vals)
    return theta_mq2, theta_temp, theta_flame


def eval_detector(rows, run_cls, t_ignite_ms, pred_fn):
    active = [r for r in rows if r["warmup"] == 0]
    alarm_row = None
    pre_ignite = False
    for r in active:
        if pred_fn(r):
            alarm_row = r
            if run_cls == "f" and r["t_ms"] < t_ignite_ms:
                pre_ignite = True
            break

    if alarm_row is None:
        return False, None, pre_ignite

    if run_cls == "f":
        # Measure t_detect strictly from t_ignite onward if alarm starts after ignition.
        post = None
        for r in active:
            if r["t_ms"] >= t_ignite_ms and pred_fn(r):
                post = r
                break
        if post is not None:
            td = max(0.0, (post["t_ms"] - t_ignite_ms) / 1000.0)
            return True, td, pre_ignite
        return True, 0.0, pre_ignite

    return True, None, pre_ignite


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


def evaluate_models(runs_v1, runs_v2, runs_tree, runs_hybrid, args):
    run_ids = list(runs_v1.keys())
    run_cls_map = {rid: classify_run(runs_v1[rid]) for rid in run_ids}
    ignite_map = {rid: find_ignite_ms(runs_v1[rid], run_cls_map[rid]) for rid in run_ids}

    if args.split == "holdout":
        by_cls = {"f": [], "u": [], "n": []}
        for rid in run_ids:
            by_cls[run_cls_map[rid]].append(rid)
        train_ids, eval_ids = stratified_holdout_split(by_cls)
        eval_ids = [rid for rid in run_ids if rid in eval_ids]
    else:
        eval_ids = run_ids

    model_names = ["Fuzzy_v1"]
    if runs_v2 is not None:
        model_names.append("Fuzzy_v2_R5NL")
    if runs_tree is not None:
        model_names.append("RF_Tree")
    if runs_hybrid is not None:
        model_names.append("Hybrid")
    model_names.extend(["B1_MQ2", "B2_Temp", "B3_OR"])

    results = {m: [] for m in model_names}
    per_run = []

    for rid in eval_ids:
        cls = run_cls_map[rid]
        t_ign = ignite_map[rid]
        rows1 = runs_v1[rid]

        if args.split == "loor":
            tr = {k: v for k, v in runs_v1.items() if k != rid}
        else:
            tr = {k: v for k, v in runs_v1.items() if k in train_ids}
        th_mq2, th_temp, th_fl = fit_baseline_thresholds(tr, args.flame_inverted)

        def flame_hit(r, thr=th_fl):
            v = r["flame_mv"]
            if not math.isfinite(v):
                return False
            return (v > thr) if args.flame_inverted else (v < thr)

        detectors = {
            "Fuzzy_v1": (rows1, lambda r: r["pred_state"] in FIRE_STATES),
            "B1_MQ2": (rows1, lambda r, t=th_mq2: math.isfinite(r["mq2_mv"]) and r["mq2_mv"] > t),
            "B2_Temp": (rows1, lambda r, t=th_temp: math.isfinite(r["temp"]) and r["temp"] > t),
            "B3_OR": (rows1, lambda r, tm=th_mq2, tt=th_temp:
                      (math.isfinite(r["mq2_mv"]) and r["mq2_mv"] > tm) or
                      (math.isfinite(r["temp"]) and r["temp"] > tt) or flame_hit(r)),
        }
        if runs_v2 is not None:
            detectors["Fuzzy_v2_R5NL"] = (
                runs_v2[rid], lambda r: r["pred_state"] in FIRE_STATES
            )
        if runs_tree is not None:
            detectors["RF_Tree"] = (
                runs_tree[rid], lambda r: r["pred_state"] in FIRE_STATES
            )
        if runs_hybrid is not None:
            detectors["Hybrid"] = (
                runs_hybrid[rid], lambda r: r["pred_state"] in FIRE_STATES
            )

        rec = {"run_id": rid, "class": cls, "t_ign_s": (t_ign / 1000.0) if t_ign is not None else -1.0}
        for m in model_names:
            r_rows, fn = detectors[m]
            alarm, td, pre = eval_detector(r_rows, cls, t_ign, fn)
            results[m].append((rid, cls, alarm, td, pre))
            rec[m] = (alarm, td, pre)
        per_run.append(rec)

    return model_names, results, per_run


def compute_metrics(entries):
    tp = sum(1 for _, cls, al, _, _ in entries if cls == "f" and al)
    fn = sum(1 for _, cls, al, _, _ in entries if cls == "f" and not al)
    fp = sum(1 for _, cls, al, _, _ in entries if cls != "f" and al)
    tn = sum(1 for _, cls, al, _, _ in entries if cls != "f" and not al)
    tds = [td for _, cls, al, td, _ in entries if cls == "f" and al and td is not None]

    n_fire = tp + fn
    n_nonfire = fp + tn
    recall = (100.0 * tp / n_fire) if n_fire else 0.0
    precision = (100.0 * tp / (tp + fp)) if (tp + fp) else 0.0
    f1 = (2.0 * precision * recall / (precision + recall)) if (precision + recall) else 0.0
    med_td = statistics.median(tds) if tds else None
    mean_td = statistics.mean(tds) if tds else None
    return {
        "tp": tp, "fn": fn, "fp": fp, "tn": tn,
        "n_fire": n_fire, "n_nonfire": n_nonfire,
        "recall": recall, "precision": precision, "f1": f1,
        "med_td": med_td, "mean_td": mean_td,
    }


def fmt_cell(res_tuple, cls):
    alarm, td, pre = res_tuple
    if cls == "f":
        if not alarm:
            return "MISS(FN)"
        tag = f"HIT({td:.1f}s)"
        return tag + "*" if pre else tag
    return "FALSE(FP)" if alarm else "OK(TN)"


def print_ablation_diff(runs_v1, runs_v2):
    diffs = []
    for rid, rows1 in runs_v1.items():
        rows2 = runs_v2[rid]
        for r1, r2 in zip(rows1, rows2):
            if abs(r1["pred_risk"] - r2["pred_risk"]) > 1e-6 or r1["pred_state"] != r2["pred_state"]:
                diffs.append((rid, r1, r2))

    print("\n=== Rule 5 Ablation Diff (Fuzzy_v1 [S=M&G=M] vs Fuzzy_v2_R5NL [S=NL&G=M]) ===")
    if not diffs:
        print("  (No sample-level differences)")
        return
    print(f"  {'run_id':<24} {'t_ms':>6}  {'phase':<20} {'n_S':>5} {'n_G':>5}  {'v1 (risk/state)':<20} {'v2_R5NL (risk/state)'}")
    for rid, r1, r2 in diffs:
        s1 = f"{r1['pred_risk']:.1f}/{r1['pred_state']}"
        s2 = f"{r2['pred_risk']:.1f}/{r2['pred_state']}"
        print(f"  {rid:<24} {r1['t_ms']:>6}  {r1['phase'][:20]:<20} {float(r1['n_S']):>5.2f} {float(r1['n_G']):>5.2f}  {s1:<20} {s2}")


def write_summary_csv(out_path, model_names, per_run):
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["run_id", "class", "t_ignite_s"] + model_names)
        for rec in per_run:
            row = [rec["run_id"], rec["class"], f"{rec['t_ign_s']:.1f}" if rec["t_ign_s"] >= 0 else ""]
            for m in model_names:
                row.append(fmt_cell(rec[m], rec["class"]))
            w.writerow(row)


def main():
    args = parse_args()
    replay_bin = args.replay_bin if args.replay_bin else find_default_replay_bin()
    if not replay_bin.is_file():
        print(f"[ERROR] fusion_replay binary not found: {replay_bin}", file=sys.stderr)
        return 2

    if args.compare_tree and args.split != "holdout":
        print("[WARN] --compare-tree with --split loor evaluates RF_Tree on runs used during training; use --split holdout to prevent leakage.",
              file=sys.stderr)

    runs_v1 = load_runs(replay_bin, args.input, args, rule5_nl=False)
    runs_v2 = load_runs(replay_bin, args.input, args, rule5_nl=True) if args.compare_rule5 else None
    runs_tree = load_runs(replay_bin, args.input, args, engine="tree") if args.compare_tree else None
    runs_hybrid = load_runs(replay_bin, args.input, args, engine="hybrid") if args.compare_tree else None
    model_names, results, per_run = evaluate_models(runs_v1, runs_v2, runs_tree, runs_hybrid, args)

    print(f"[eval] input={args.input} runs={len(runs_v1)} eval_runs={len(per_run)} "
          f"split={args.split} base_init_ms={args.base_init_ms} ols_min_span_ms={args.ols_min_span_ms}")

    print("\n=== Quantitative Comparison (Section 7.3 Metrics) ===")
    print(f"  {'Model':<16} {'Recall':>14} {'FalseAlarms':>13} {'Prec':>8} {'F1':>8} {'Med_td(s)':>10} {'Mean_td(s)':>10} {'CM(TP/FN/FP/TN)'}")
    for m in model_names:
        mt = compute_metrics(results[m])
        rec_str = f"{mt['recall']:5.1f}% ({mt['tp']}/{mt['n_fire']})"
        fa_str = f"{mt['fp']}/{mt['n_nonfire']}"
        med_str = f"{mt['med_td']:.2f}" if mt["med_td"] is not None else "N/A"
        mean_str = f"{mt['mean_td']:.2f}" if mt["mean_td"] is not None else "N/A"
        cm_str = f"{mt['tp']}/{mt['fn']}/{mt['fp']}/{mt['tn']}"
        print(f"  {m:<16} {rec_str:>14} {fa_str:>13} {mt['precision']:7.1f}% {mt['f1']:7.1f}% {med_str:>10} {mean_str:>10} {cm_str}")

    print("\n=== Per-Run Breakdown ===")
    hdr_models = " ".join(f"{m:<13}" for m in model_names)
    print(f"  {'run_id':<24} {'cls':<3} {'t_ign':>6} {hdr_models}")
    for rec in per_run:
        t_ign_s = f"{rec['t_ign_s']:>5.1f}s" if rec["t_ign_s"] >= 0 else "   N/A"
        cells = " ".join(f"{fmt_cell(rec[m], rec['class']):<13}" for m in model_names)
        print(f"  {rec['run_id']:<24} {rec['class']:<3} {t_ign_s:>6} {cells}")

    if runs_v2 is not None:
        print_ablation_diff(runs_v1, runs_v2)

    if args.out_csv is not None:
        write_summary_csv(args.out_csv, model_names, per_run)
        print(f"\n[eval] wrote summary CSV: {args.out_csv}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
