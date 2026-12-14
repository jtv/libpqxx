#! /usr/bin/env python3

"""Run all the fuzz targets for a while."""

import sys
from argparse import (
    ArgumentParser,
    Namespace,
)
from pathlib import Path
from subprocess import run

# Location of the libpqxx source tree containing this script.
SOURCE_TREE = Path(__file__).parent.parent.absolute()


class Fail(Exception):
    """A well-defined error, needing no traceback."""


def parse_args() -> Namespace:
    """Parse the command line."""
    parser = ArgumentParser(description=__doc__)
    parser.add_argument(
        "--runs",
        "-r",
        type=int,
        default=1000,
        help="Number of runs per target.",
    )
    parser.add_argument(
        "--source",
        "-s",
        type=Path,
        default=SOURCE_TREE,
        help="Path to libpqxx source tree, defaulting to %(default)s.",
    )
    parser.add_argument(
        "--time",
        "-t",
        type=int,
        default=120,
        help="Maximum seconds to run each target.  Defaults to %(default)s.",
    )
    parser.add_argument(
        "--build",
        "-b",
        type=Path,
        default="",
        help="Path to libpqxx build tree, defaulting to %(default)s.",
    )
    parser.add_argument(
        "--verbose", "-v", action="store_true", help="Print what's happening."
    )
    return parser.parse_args()


def find_targets(args: Namespace) -> list[Path]:
    """List fuzz targets in the build directory."""
    fuzz_dir = Path(args.build) / "fuzz"
    return [name for name in fuzz_dir.glob("fuzz_*") if name.is_file()]


def run_target(executable: Path, args: Namespace) -> None:
    """Run fuzz target `executable`."""
    cmd = [
        str(executable),
        f"-runs={args.runs}",
        f"-max_total_time={args.time}",
    ]
    dictionary = args.source / "fuzz" / f"{executable.name}.dict"
    if dictionary.is_file():
        cmd.append(f"-dict={dictionary!s}")

    out = run(cmd, check=False)
    if out.returncode != 0:
        raise Fail(f"*** FAILED: {executable} (status = {out.returncode}) ***")


def main() -> int:
    """Main entry point."""
    try:
        args = parse_args()
        targets = find_targets(args)
        if targets == []:
            raise Fail(
                f"No fuzz targets found in {args.build!s}.  Build first?"
            )
        for target in targets:
            if args.verbose:
                print(target)
            run_target(target, args)
        if args.verbose:
            print("Done.")
    except Fail as error:
        print("FAILED", error, file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
