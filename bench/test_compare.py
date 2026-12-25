"""Checks of bench/compare.py on small Google Benchmark JSON files.

    python bench/test_compare.py        (ctest: bench_compare)
    uv run pytest bench/test_compare.py

Each case writes a baseline and a current file in the format bdsm_bench writes (iteration
rows, or the aggregates of --benchmark_report_aggregates_only) and checks what compare.py
prints and returns, with and without BDSM_BENCH_STRICT=1.
"""

from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import os
import re
import statistics
import sys
import tempfile
import traceback
from pathlib import Path

_spec = importlib.util.spec_from_file_location("compare", Path(__file__).with_name("compare.py"))
assert _spec is not None and _spec.loader is not None
compare = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(compare)


def _iteration(
    name: str, real_time: float, time_unit: str = "ns", repetitions: int = 1, index: int = 0
) -> dict:
    """One iteration row (one repetition of one benchmark)."""
    return {
        "name": name,
        "family_index": 0,
        "per_family_instance_index": 0,
        "run_name": name,
        "run_type": "iteration",
        "repetitions": repetitions,
        "repetition_index": index,
        "threads": 1,
        "iterations": 1000,
        "real_time": real_time,
        "cpu_time": real_time,
        "time_unit": time_unit,
    }


def _repetitions(name: str, times: tuple[float, ...]) -> list[dict]:
    """The iteration rows of --benchmark_repetitions=len(times)."""
    return [_iteration(name, t, repetitions=len(times), index=i) for i, t in enumerate(times)]


def _aggregates(name: str, times: tuple[float, ...]) -> list[dict]:
    """The aggregate rows Google Benchmark writes for repetitions that took these times."""
    mean, stddev = statistics.mean(times), statistics.stdev(times)
    values = {
        "mean": (mean, "time"),
        "median": (statistics.median(times), "time"),
        "stddev": (stddev, "time"),
        "cv": (stddev / mean, "percentage"),
    }
    return [
        {
            "name": f"{name}_{aggregate}",
            "family_index": 0,
            "per_family_instance_index": 0,
            "run_name": name,
            "run_type": "aggregate",
            "repetitions": len(times),
            "threads": 1,
            "aggregate_name": aggregate,
            "aggregate_unit": unit,
            "iterations": len(times),
            "real_time": value,
            "cpu_time": value,
            "time_unit": "ns",
        }
        for aggregate, (value, unit) in values.items()
    ]


def _run(
    baseline: list[dict] | None,
    current: list[dict],
    *,
    strict: bool,
    threshold: float = 0.15,
    sample_types: tuple[str | None, str | None] = ("double", "double"),
) -> tuple[int, str]:
    """compare.main on the two files (no baseline file when baseline is None), each with
    bdsm_bench's bdsm_sample_type in its context (none for None)."""
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for (name, rows), sample_type in zip(
            (("baseline.json", baseline), ("current.json", current)), sample_types, strict=True
        ):
            path = Path(tmp) / name
            if rows is not None:
                context = {"library_version": "v1.10.0", "json_schema_version": 1}
                if sample_type is not None:
                    context["bdsm_sample_type"] = sample_type
                path.write_text(json.dumps({"context": context, "benchmarks": rows}))
            paths.append(str(path))
        saved = os.environ.get("BDSM_BENCH_STRICT")
        os.environ["BDSM_BENCH_STRICT"] = "1" if strict else "0"
        out = io.StringIO()
        try:
            with contextlib.redirect_stdout(out):
                rc = compare.main([*paths, "--threshold", str(threshold)])
        finally:
            if saved is None:
                del os.environ["BDSM_BENCH_STRICT"]
            else:
                os.environ["BDSM_BENCH_STRICT"] = saved
    return rc, out.getvalue()


def test_iteration_rows_flag_a_regression_and_fail_only_in_strict_mode() -> None:
    base = [_iteration("BM_A", 100.0), _iteration("BM_B", 200.0)]
    slower = [_iteration("BM_A", 130.0), _iteration("BM_B", 190.0)]
    rc, out = _run(base, slower, strict=False)
    assert rc == 0 and "REGRESSION" in out and "2 benchmark(s) compared" in out, out
    rc, out = _run(base, slower, strict=True)
    assert rc == 1, out
    rc, out = _run(base, [_iteration("BM_A", 110.0), _iteration("BM_B", 190.0)], strict=True)
    assert rc == 0 and "REGRESSION" not in out, out


def test_an_aggregates_only_file_is_compared_through_its_medians() -> None:
    # Repetitions of 90, 125 and 126 ns: the median is 25% above the 100 ns baseline, the
    # mean (113.7) only 13.7%, so only a median comparison flags it.
    times = (90.0, 125.0, 126.0)
    rc, out = _run([_iteration("BM_A", 100.0)], _aggregates("BM_A", times), strict=True)
    assert rc == 1 and "125.0" in out and "+25.0%  REGRESSION" in out, out
    # And as the baseline: the current run is 20% faster.
    rc, out = _run(_aggregates("BM_A", times), [_iteration("BM_A", 100.0)], strict=True)
    assert rc == 0 and "-20.0%" in out and "1 benchmark(s) compared" in out, out


def test_a_file_mixing_iteration_rows_and_aggregates_compares_every_benchmark() -> None:
    # With --benchmark_report_aggregates_only, Google Benchmark still writes the iteration
    # rows of a benchmark that has fewer than two successful repetitions (Repetitions(1), or
    # repetitions that errored), so one file can hold both kinds of row.
    current = [*_aggregates("BM_A", (90.0, 125.0, 126.0)), _iteration("BM_B", 200.0)]
    base = [_iteration("BM_A", 100.0), _iteration("BM_B", 200.0)]
    rc, out = _run(base, current, strict=True)
    assert rc == 1 and "+25.0%  REGRESSION" in out and "2 benchmark(s) compared" in out, out


def test_repetitions_compare_their_median_not_the_last_row() -> None:
    # bdsm_bench --benchmark_repetitions=3 writes three iteration rows and the aggregates.
    times = (105.0, 104.0, 250.0)
    current = [*_repetitions("BM_A", times), *_aggregates("BM_A", times)]
    rc, out = _run([_iteration("BM_A", 100.0)], current, strict=True)
    assert rc == 0 and "105.0" in out and "+5.0%" in out, out


def test_no_common_benchmark_warns_and_fails_only_in_strict_mode() -> None:
    base, current = [_iteration("BM_Old", 100.0)], [_iteration("BM_New", 500.0)]
    rc, out = _run(base, current, strict=False)
    assert rc == 0 and "::warning::" in out and "nothing compared" in out, out
    rc, out = _run(base, current, strict=True)
    assert rc == 1 and "::warning::" in out, out
    rc, out = _run(base, [], strict=True)  # the current run measured nothing
    assert rc == 1 and "::warning::" in out, out


def test_two_sample_types_are_not_compared() -> None:
    # The names say bdsm::sample_t, so a float-configuration run (BDSM_FLOAT) against the double
    # baseline would set float times against double ones under the same names.
    name = "BM_A<bdsm::sample_t>"
    base, current = [_iteration(name, 100.0)], [_iteration(name, 50.0)]
    for types in (("double", "float"), ("float", "double")):
        rc, out = _run(base, current, strict=False, sample_types=types)
        assert rc == 0 and "::warning::" in out and "nothing compared" in out, out
        assert f"a {types[0]} build" in out and "-50.0%" not in out, out
        rc, out = _run(base, current, strict=True, sample_types=types)
        assert rc == 1 and "nothing compared" in out, out
    # One type, or a file without the context entry (written before it): compared.
    for types in (("float", "float"), (None, "double"), ("double", None)):
        rc, out = _run(base, current, strict=True, sample_types=types)
        assert rc == 0 and "-50.0%" in out and "1 benchmark(s) compared" in out, (types, out)


def test_a_missing_baseline_warns_and_fails_only_in_strict_mode() -> None:
    rc, out = _run(None, [_iteration("BM_A", 100.0)], strict=False)
    assert rc == 0 and "::warning::no baseline" in out, out
    rc, out = _run(None, [_iteration("BM_A", 100.0)], strict=True)
    assert rc == 1 and "::warning::no baseline" in out, out


def test_times_are_compared_in_nanoseconds_whatever_the_unit() -> None:
    base = [_iteration("BM_A", 48.0, time_unit="us")]
    rc, out = _run(base, [_iteration("BM_A", 48480.0)], strict=True)
    assert rc == 0 and "+1.0%" in out, out
    rc, out = _run(base, [_iteration("BM_A", 0.06, time_unit="ms")], strict=True)
    assert rc == 1 and "+25.0%  REGRESSION" in out, out


def _errored(name: str, real_time: float) -> dict:
    """A row of a benchmark that called SkipWithError after it ran for a while: Google
    Benchmark v1.10 still writes its (positive) real_time."""
    return {**_iteration(name, real_time), "error_occurred": True, "error_message": "failed"}


def _skipped(name: str, real_time: float) -> dict:
    """A row of a benchmark that called SkipWithMessage, with its real_time."""
    return {**_iteration(name, real_time), "skipped": True, "skip_message": "not measured"}


def test_errored_and_skipped_rows_are_not_compared() -> None:
    # The errored row used to have a 0 time, which the positive-time filter dropped anyway,
    # so the test passed without the error and skip filter. Each row below would be a
    # +100% regression if it were compared.
    base = [_iteration("BM_A", 100.0), _errored("BM_B", 50.0), _skipped("BM_C", 50.0)]
    current = [_iteration("BM_A", 101.0), _iteration("BM_B", 100.0), _iteration("BM_C", 100.0)]
    rc, out = _run(base, current, strict=True)
    assert rc == 0 and "1 benchmark(s) compared" in out and "REGRESSION" not in out, out
    assert re.search(r"BM_B +- +100\.0 +new", out) and re.search(r"BM_C +- +100\.0 +new", out), out
    # The same rows in the current file: they are missing, not compared.
    base = [_iteration("BM_A", 100.0), _iteration("BM_B", 50.0), _iteration("BM_C", 50.0)]
    current = [_iteration("BM_A", 101.0), _errored("BM_B", 100.0), _skipped("BM_C", 100.0)]
    rc, out = _run(base, current, strict=True)
    assert rc == 0 and "1 benchmark(s) compared" in out and "REGRESSION" not in out, out
    assert re.search(r"BM_B +50\.0 +- +missing", out), out
    assert re.search(r"BM_C +50\.0 +- +missing", out), out


def _main() -> int:
    failures = 0
    for name, check in sorted(globals().items()):
        if name.startswith("test_") and callable(check):
            try:
                check()
            except Exception:
                failures += 1
                print(f"FAIL {name}")
                traceback.print_exc(file=sys.stdout)
            else:
                print(f"ok   {name}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(_main())
