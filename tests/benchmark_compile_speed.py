#!/usr/bin/env python3

import argparse
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def generate_sources(statements):
    nbu = ["int32 main() {", "    int64 x = 0;"]
    nbu.extend(["    x = x + 1;"] * statements)
    nbu.extend(["    return 0;", "}"])

    c = ["int main(void) {", "    long x = 0;"]
    c.extend(["    x = x + 1;"] * statements)
    c.extend(["    return 0;", "}"])

    rust = ["fn main() {", "    let mut x: i64 = 0;"]
    rust.extend(["    x = x + 1;"] * statements)
    rust.extend(["    let _ = x;", "}"])

    return {
        "nbu": "\n".join(nbu) + "\n",
        "c": "\n".join(c) + "\n",
        "rust": "\n".join(rust) + "\n",
    }


def invoke(command, cwd):
    result = subprocess.run(
        [str(part) for part in command],
        cwd=cwd,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    if result.returncode != 0:
        raise RuntimeError(
            f"command failed: {' '.join(str(part) for part in command)}\n{result.stderr.strip()}"
        )


def measure(command, cwd, runs):
    invoke(command, cwd)
    timings = []
    for _ in range(runs):
        start = time.perf_counter()
        invoke(command, cwd)
        timings.append(time.perf_counter() - start)
    return statistics.median(timings), min(timings)


def benchmark(label, mode, line_count, command, cwd, runs):
    median, minimum = measure(command, cwd, runs)
    return {
        "label": label,
        "mode": mode,
        "lines": line_count,
        "median": median,
        "minimum": minimum,
        "lines_per_second": line_count / median,
    }


def print_results(results):
    print(f"{'compiler':<10} {'mode':<12} {'lines':>7} {'median ms':>12} {'min ms':>10} {'lines/sec':>12}")
    for result in results:
        print(
            f"{result['label']:<10} {result['mode']:<12} {result['lines']:>7} "
            f"{result['median'] * 1000:>12.2f} {result['minimum'] * 1000:>10.2f} "
            f"{result['lines_per_second']:>12.0f}"
        )


def main():
    parser = argparse.ArgumentParser(description="Approximate NebulaCompiler lines-per-second benchmark")
    parser.add_argument("--compiler", required=True, help="Path to the nbu executable")
    parser.add_argument("--lines", type=int, default=2000, help="Number of repeated statements")
    parser.add_argument("--runs", type=int, default=5, help="Measured runs per command")
    parser.add_argument("--compare", action="store_true", help="Also benchmark gcc, clang, and rustc when available")
    parser.add_argument("--min-lines-per-second", type=float, default=0.0)
    args = parser.parse_args()

    if args.lines <= 0:
        parser.error("--lines must be positive")
    if args.runs <= 0:
        parser.error("--runs must be positive")

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        parser.error(f"compiler not found: {compiler}")

    sources = generate_sources(args.lines)
    results = []

    with tempfile.TemporaryDirectory(prefix="nbu_bench_") as temp_directory:
        directory = Path(temp_directory)
        nbu_source = directory / "benchmark.ne"
        c_source = directory / "benchmark.c"
        rust_source = directory / "benchmark.rs"
        nbu_source.write_text(sources["nbu"])
        c_source.write_text(sources["c"])
        rust_source.write_text(sources["rust"])

        nbu_lines = len(sources["nbu"].splitlines())
        c_lines = len(sources["c"].splitlines())
        rust_lines = len(sources["rust"].splitlines())

        results.append(
            benchmark(
                "nbu",
                "-c",
                nbu_lines,
                [compiler, nbu_source, "-c", "-o", directory / "benchmark_nbu.o"],
                directory,
                args.runs,
            )
        )
        results.append(
            benchmark(
                "nbu",
                "-S",
                nbu_lines,
                [compiler, nbu_source, "-S", "-o", directory / "benchmark_nbu.asm"],
                directory,
                args.runs,
            )
        )

        if args.compare:
            gcc = shutil.which("gcc")
            if gcc:
                results.append(
                    benchmark(
                        "gcc",
                        "-O0 -c",
                        c_lines,
                        [gcc, "-O0", "-std=c11", "-c", c_source, "-o", directory / "benchmark_gcc.o"],
                        directory,
                        args.runs,
                    )
                )
            else:
                print("gcc: not found, skipped")

            clang = shutil.which("clang")
            if clang:
                results.append(
                    benchmark(
                        "clang",
                        "-O0 -c",
                        c_lines,
                        [clang, "-O0", "-std=c11", "-c", c_source, "-o", directory / "benchmark_clang.o"],
                        directory,
                        args.runs,
                    )
                )
            else:
                print("clang: not found, skipped")

            rustc = shutil.which("rustc")
            if rustc:
                results.append(
                    benchmark(
                        "rustc",
                        "--emit=obj",
                        rust_lines,
                        [
                            rustc,
                            "--edition",
                            "2021",
                            "--emit=obj",
                            "-C",
                            "opt-level=0",
                            "-o",
                            directory / "benchmark_rust.o",
                            rust_source,
                        ],
                        directory,
                        args.runs,
                    )
                )
            else:
                print("rustc: not found, skipped")

        print(f"source: {args.lines} repeated statements, {args.runs} measured runs")
        print_results(results)

    nbu_rate = next(
        result["lines_per_second"]
        for result in results
        if result["label"] == "nbu" and result["mode"] == "-c"
    )
    if args.min_lines_per_second > 0 and nbu_rate < args.min_lines_per_second:
        print(
            f"nbu -c rate {nbu_rate:.0f} lines/sec is below "
            f"--min-lines-per-second {args.min_lines_per_second:.0f}",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
