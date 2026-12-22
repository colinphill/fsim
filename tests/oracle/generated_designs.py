# SPDX-License-Identifier: Apache-2.0
"""Running generated designs in fresh workspaces, for the oracle checks."""

import argparse
import concurrent.futures
import pathlib
import shutil
import subprocess
import tempfile


def simulate(fsim, engine, path, work):
    """What elaborating and simulating a design prints, and the problem that
    stopped it."""
    directory = tempfile.mkdtemp(prefix=path.stem + "-", dir=work)
    output = ""
    standard = "2023" if path.suffix == ".sv" else "2008"
    for command in (["compile", "--standard", standard, str(path)],
                    ["elaborate", "--top", "top"],
                    ["simulate", "--engine", engine]):
        result = subprocess.run([fsim, *command], cwd=directory, text=True,
            errors="replace", stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, timeout=300, check=False)
        if result.returncode != 0:
            return output, f"{path}: {command[0]} failed:\n{result.stdout}"
        if command[0] != "compile":
            output += result.stdout
    return output, None


def main(description, name, generate, check, add_arguments=None,
        suffix=".sv"):
    """Write or check generated designs.

    `generate(seed, index, options)` gives a design's text and its answers;
    `check(path, answers, output)` lists what is wrong with its output.
    """
    parser = argparse.ArgumentParser(description=description,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--fsim", help="the fsim executable")
    parser.add_argument("--engine", default="v4")
    parser.add_argument("--work", type=pathlib.Path,
        help="where fresh workspaces are made; removed when all is right")
    parser.add_argument("--write", type=pathlib.Path,
        help="write the designs to this directory and check nothing")
    parser.add_argument("--count", type=int, default=300)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--jobs", type=int, default=1)
    if add_arguments:
        add_arguments(parser)
    options = parser.parse_args()
    if options.write is None:
        if not (options.fsim and options.work):
            parser.error("--fsim and --work are needed to check designs")
        options.work.mkdir(parents=True, exist_ok=True)
        directory = pathlib.Path(tempfile.mkdtemp(dir=options.work))
    else:
        directory = options.write
        directory.mkdir(parents=True, exist_ok=True)

    def one(index):
        text, answers = generate(options.seed, index, options)
        path = directory / f"{name}_{options.seed}_{index:05d}{suffix}"
        path.write_text(text, encoding="utf-8")
        if options.write:
            return []
        output, problem = simulate(
            options.fsim, options.engine, path, directory)
        return [problem] if problem else check(path, answers, output)

    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        results = list(pool.map(one, range(options.count)))
    if options.write:
        return 0
    for result in results:
        for problem in result:
            print(problem)
    right = results.count([])
    print(f"{right} of {len(results)} generated designs are right")
    if right != len(results):
        return 1
    shutil.rmtree(directory)
    return 0
