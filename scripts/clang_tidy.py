#!/usr/bin/env python3
"""Lint first-party application, platform and ThreadX port code with Pneumo's compiler.

Each source runs directly through clang-tidy; its raw output goes to the console.
Parallel runs keep each file's output together. Reports are saved separately.
Lint findings in parsed files fail the run. --strict also fails on blocked files.
No fixes are applied. Neither the GCC database nor application sources are edited.
"""

import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Lock

ROOT = Path(__file__).resolve().parents[1]
# Keep the compiler, clang-tidy and reflection headers from the same toolchain.
# Use its installed libstdc++ for the remaining standard library facilities.
IMAGE = (
    "ghcr.io/daleondev/pneumo-devcontainer@"
    "sha256:1c10d580f47f4fa402da038896027629ded2d94de4ddd0f382f8a63830fae3e7"
)
COMPILER = "/opt/clang-p2996/bin/clang++"
C_COMPILER = "/opt/clang-p2996/bin/clang"
TIDY = "/opt/clang-p2996/bin/clang-tidy"
STYLE_PLUGIN = ROOT / "build/clang-tidy-plugin/protomate-style.so"
CACHED_VERIFIER = ROOT / "build/clang-tidy-plugin/reflection-tools/bin/clang-tidy"
REFLECTION_HEADERS = Path("/opt/clang-p2996/include/c++/v1")
DIAGNOSTIC = re.compile(
    r"^(.+?):(\d+):(\d+): (?:warning|error|fatal error): (.*?) \[([^\]]+)\]$", re.MULTILINE
)
OUTPUT_LOCK = Lock()
SOURCE_ROOTS = (
    ROOT / "src",
    ROOT / "platform/hal",
    ROOT / "platform/network",
    ROOT / "platform/runtime",
    ROOT / "platform/simulation",
    ROOT / "external/threadx_port/linux/gnu/src",
)
SOURCE_EXTENSIONS = (".c", ".cc", ".cpp", ".cxx")
EXCLUDED_DIRECTORIES = ("test", "tests", "vendor")
EXCLUDED_HEADERS = r"(^|/)(" + "|".join(EXCLUDED_DIRECTORIES) + r")/"


def in_scope(source):
    return any(
        source.is_relative_to(directory)
        and not set(EXCLUDED_DIRECTORIES).intersection(source.relative_to(directory).parts[:-1])
        for directory in SOURCE_ROOTS
    )


def header_filter():
    return "^(" + "|".join(re.escape(str(directory)) for directory in SOURCE_ROOTS) + ")/"


def configure_database(output, name, arguments):
    """Obtain real CMake commands without building or changing firmware presets."""
    build = output / "configurations" / name
    result = subprocess.run(
        ["cmake", *arguments, "-B", str(build), "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],
        cwd=ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        check=False,
    )
    (output / f"configure-{name}.log").write_text(result.stdout)
    if result.returncode:
        raise ValueError(f"CMake configuration {name} failed:\n{result.stdout}")
    return name, build


def generate_headers(output, name, build):
    result = subprocess.run(
        [
            "cmake",
            "--build",
            str(build),
            "--target",
            "gui-assets",
            "scene3d-assets",
            "scene3d-robot-assets",
            "open62541-code-generation",
            "opcua-standard-metadata",
        ],
        cwd=ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        check=False,
    )
    (output / f"assets-{name}.log").write_text(result.stdout)
    if result.returncode:
        raise ValueError(f"Header generation {name} failed:\n{result.stdout}")


def arm_include_directories(build):
    """Ask the real cross-compiler for its C++ multilib and newlib headers."""
    entry = next(
        entry
        for entry in json.loads((build / "compile_commands.json").read_text())
        if source_file(entry).is_relative_to(ROOT / "platform/hal")
    )
    arguments = entry.get("arguments") or shlex.split(entry["command"])
    architecture = [
        arg for arg in arguments if arg.startswith(("-mcpu=", "-mfpu=", "-mfloat-abi=", "-mthumb"))
    ]
    result = subprocess.run(
        [arguments[0], *architecture, "-E", "-x", "c++", "-v", "/dev/null"],
        capture_output=True,
        text=True,
        check=True,
        env={**os.environ, "LC_ALL": "C"},
    )
    marker = "#include <...> search starts here:\n"
    if marker not in result.stderr or "End of search list." not in result.stderr:
        raise ValueError("The Arm compiler did not report its header search paths")
    search = result.stderr.split(marker, 1)[1].split("End of search list.", 1)[0]
    # Clang provides its own builtin headers. GCC's arm intrinsics must not
    # replace those; retain the target's actual standard library and C headers.
    builtins = {
        Path(subprocess.check_output([arguments[0], f"-print-file-name={name}"], text=True).strip()).resolve()
        for name in ("include", "include-fixed")
    }
    includes = [Path(line.strip()).resolve() for line in search.splitlines() if line.strip()]
    includes = [directory for directory in includes if directory not in builtins]
    if not includes or any(not directory.is_dir() for directory in includes):
        raise ValueError("Cannot locate the Arm compiler's standard library headers")
    return includes


def adapt_reflection_header(source, replacements):
    """Adjust library plumbing only; retain the compiler's real reflection code."""
    for original, replacement in replacements.items():
        if original not in source:
            raise ValueError(f"Reflection header changed; missing {original!r}. Revalidate the adapter.")
        source = source.replace(original, replacement)
    return "// Generated for linting from the pinned compiler's headers.\n" + source


def prepare_reflection_headers(output, library=REFLECTION_HEADERS):
    # GCC's <meta> uses different compiler intrinsics. Clang's implementation
    # works with libstdc++ when its includes and namespace wrappers are adapted.
    # Do not replace reflection functions, standard types or application code.
    namespace = {"_LIBCPP_BEGIN_NAMESPACE_STD": "namespace std {", "_LIBCPP_END_NAMESPACE_STD": "}"}
    meta = adapt_reflection_header(
        (library / "meta").read_text(),
        {
            "#include <__config>": '#include <climits>\n#include <concepts>\n#include <ranges>\n'
            '#include "clang_consteval_traits.hpp"',
            "#include <__ranges/access.h>": "",
            "#include <__ranges/concepts.h>": "",
            "#include <__ranges/size.h>": "",
            "_LIBCPP_BEGIN_NAMESPACE_REFLECTION_V2": "namespace std { namespace meta { inline namespace reflection_v2 {",
            "_LIBCPP_END_NAMESPACE_REFLECTION_V2": "} } }",
            **namespace,
        },
    )
    trait = adapt_reflection_header(
        (library / "__type_traits/is_consteval_only.h").read_text(),
        {
            "#include <__config>": "",
            "#include <__type_traits/integral_constant.h>": "#include <type_traits>",
            "#if _LIBCPP_STD_VER >= 26": "#if __cplusplus > 202302L",
            "_LIBCPP_NO_SPECIALIZATIONS": "",
            **namespace,
        },
    )
    includes = output / "reflection-include"
    includes.mkdir(exist_ok=True)
    # This fork predates current_function(). Its access-context intrinsic records
    # the enclosing declaration at the call site, including in default arguments.
    # Implement the missing query with the compiler's own reflection of that scope.
    meta = (
        "#pragma once\n"
        + meta
        + """
#if __has_feature(reflection)
namespace std::meta {
consteval info current_function(access_context context = access_context::current()) {
    auto scope = context.scope();
    if (!is_function(scope))
        throw "current scope does not represent a function";
    return scope;
}
}
#endif
"""
    )
    (includes / "meta").write_text(meta)
    (includes / "clang_consteval_traits.hpp").write_text(trait)


def source_file(entry):
    return (Path(entry["directory"]) / entry["file"]).resolve()


def linux_context(arguments, output):
    for core in ("M4", "M7"):
        if f"-DPROTOMATE_SIMULATED_CORE={core}" in arguments:
            return f"linux-{core.lower()}"
    return "linux-native" if "src/simulation/CMakeFiles/" in str(output) else "linux"


def prepare_database(build, output, extra_databases=(), arm_includes=()):
    selected = []
    host_entries = json.loads((build / "compile_commands.json").read_text())
    contexts = set()
    for entry in host_entries:
        arguments = entry.get("arguments") or shlex.split(entry["command"])
        contexts.add(linux_context(arguments, entry.get("output") or arguments))
    databases = [(context, build) for context in sorted(contexts)] + list(extra_databases)
    for context, directory in databases:
        entries = json.loads((directory / "compile_commands.json").read_text())
        commands = []
        for entry in entries:
            source = source_file(entry)
            if source.suffix not in SOURCE_EXTENSIONS or not in_scope(source):
                continue
            arguments = entry.get("arguments") or shlex.split(entry["command"])
            # Hardware-model tests also compile production files with fakes.
            # Keep the actual production command for each platform.
            object_file = entry.get("output")
            if object_file is None and "-o" in arguments:
                object_file = arguments[arguments.index("-o") + 1]
            if object_file:
                relative_output = Path(os.path.relpath(Path(entry["directory"]) / object_file, directory))
                if {"test", "tests"}.intersection(relative_output.parts):
                    continue
                # Some tests live beside the library CMakeLists and recompile
                # production sources (for example scene3d_robot_tests). Their
                # target directory, rather than the source path, identifies them.
                if any(re.search(r"(?:^|_)tests?\.dir$", part) for part in relative_output.parts):
                    continue
            # runtime_attach also compiles this hook into tests and examples.
            # Analyze its actual Application configuration once per platform.
            if source == ROOT / "platform/runtime/startup.cpp":
                object_file = entry.get("output")
                if object_file is None and "-o" in arguments:
                    object_file = arguments[arguments.index("-o") + 1]
                if object_file is None:
                    raise ValueError("Runtime startup command has no output; cannot identify Application")
                relative_output = os.path.relpath(Path(entry["directory"]) / object_file, directory)
                if not relative_output.startswith(
                    (
                        "CMakeFiles/Application.dir/",
                        "CMakeFiles/protomate_m4.dir/",
                        "CMakeFiles/protomate_m7.dir/",
                    )
                ):
                    continue
            # Keep each core's actual startup/catalog definitions separate, as
            # well as native recompilations of ThreadX sources such as the ICC codec.
            if context in contexts and context != linux_context(arguments, object_file):
                continue
            arm = any(arg.startswith("-mcpu=") for arg in arguments)
            cxx = source.suffix != ".c"
            if arm and not arm_includes:
                raise ValueError("Arm compilation commands require the cross-compiler's headers")
            target = ["--target=arm-none-eabi"] if arm else []
            if cxx:
                target.append("-nostdinc++" if arm else "-stdlib=libstdc++")
            includes = arm_includes if arm else [output / "system-include", output / "system-include/SDL2"]
            for include in includes:
                # libstdc++ also ships C compatibility headers such as stdatomic.h.
                if arm and not cxx and "c++" in include.parts:
                    continue
                target.extend(["-isystem", str(include)])
            commands.append(
                {
                    "directory": entry["directory"],
                    "file": str(source),
                    "arguments": [
                        *(
                            [
                                COMPILER,
                                "-fexpansion-statements",
                                "-fannotation-attributes",
                                *(["-fparameter-reflection"] if "-freflection" in arguments else []),
                                "-fconstexpr-steps=33554432",
                            ]
                            if cxx
                            else [C_COMPILER]
                        ),
                        "-isystem",
                        str(output / "reflection-include"),
                        "-Wno-c23-extensions",
                        *target,
                        *arguments[1:],
                    ],
                }
            )
        if len({item["file"] for item in commands}) != len(commands):
            raise ValueError(f"Multiple commands for one source in {context}")
        database = output / "databases" / context
        database.mkdir(parents=True, exist_ok=True)
        (database / "compile_commands.json").write_text(json.dumps(commands, indent=2) + "\n")
        selected.extend({**command, "context": context, "database": str(database)} for command in commands)
    if not selected:
        raise ValueError(
            "No application, HAL or runtime sources found; configure the debug-linux preset first"
        )
    # An explicit inventory prevents new platform-only files from silently
    # falling outside the selected build configurations.
    if extra_databases:
        expected = {
            source.resolve()
            for directory in SOURCE_ROOTS
            if directory != ROOT / "src"
            for source in directory.rglob("*")
            if source.suffix in SOURCE_EXTENSIONS
            and in_scope(source.resolve())
            and (
                not source.is_relative_to(ROOT / "platform/hal/board")
                or source.parent.name in ("linux", "arduino_giga")
            )
        }
        missing = expected - {Path(item["file"]) for item in selected}
        if missing:
            raise ValueError(
                "Platform sources missing compilation commands: "
                + ", ".join(str(source.relative_to(ROOT)) for source in sorted(missing))
            )
    (output / "analysis.json").write_text(json.dumps(selected, indent=2) + "\n")
    # Older versions wrote one host-only database here. Keep editors and manual
    # invocations from accidentally selecting that obsolete analysis context.
    (output / "compile_commands.json").unlink(missing_ok=True)


def collect_diagnostics(log):
    diagnostics = []
    for match in DIAGNOSTIC.finditer(log):
        filename, line, column, message, checks = match.groups()
        filename = Path(filename).resolve()
        if not in_scope(filename) or "clang-diagnostic-error" in checks:
            continue
        diagnostics.append(
            {
                "file": str(filename.relative_to(ROOT)),
                "line": int(line),
                "column": int(column),
                "message": message,
                "checks": checks.replace(",-warnings-as-errors", ""),
            }
        )
    return diagnostics


def classify(code, log):
    if code not in (0, 1):
        return "tool-failure"
    if "[clang-diagnostic-error]" in log or "Error while processing " in log:
        return "blocked"
    # A nonzero status is normal with WarningsAsErrors, but a command-line error,
    # invalid config, or missing compilation database must not pass unnoticed.
    if code and not DIAGNOSTIC.search(log):
        return "tool-failure"
    return "parsed"


def run_command(command, directory, timeout):
    started = time.monotonic()
    try:
        process = subprocess.run(
            command,
            cwd=directory,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=timeout,
            check=False,
        )
        code, log = process.returncode, process.stdout
    except subprocess.TimeoutExpired as error:

        def decoded(value):
            return value.decode(errors="replace") if isinstance(value, bytes) else (value or "")

        code = 124
        log = decoded(error.stdout) + decoded(error.stderr) + "\nANALYSIS TIMED OUT\n"
    except OSError as error:
        code, log = 127, f"Could not run analysis tool: {error}\n"
    return code, log, time.monotonic() - started


def exit_status(reports, findings, strict):
    if any(report["status"] == "tool-failure" for report in reports):
        return 2
    if not any(report["status"] == "parsed" for report in reports):
        return 2
    if strict and any(report["status"] == "blocked" for report in reports):
        return 2
    # A diagnostic can be anchored at an SDK declaration with a note at our definition.
    # Its primary location is outside our findings table, but strict mode must retain the failure.
    if strict and any(report.get("exit_code") for report in reports if report["status"] == "parsed"):
        return 1
    return 1 if findings else 0


def reflection_sources():
    # Match the syntax the optional frontend patch changes, including unqualified queries.
    pattern = re.compile(r"\b(?:template\s+for\b|(?:annotations_of|parameters_of)\s*\()")
    return {
        str(path)
        for directory in SOURCE_ROOTS
        for path in directory.rglob("*")
        if path.suffix in (".hpp", ".h", ".inl", ".inc", ".cc", ".cpp", ".cxx")
        and in_scope(path)
        and pattern.search(path.read_text())
    }


def include_trace(log, entry, affected):
    dependencies = set()
    lines = []
    for line in log.splitlines(keepends=True):
        match = re.match(r"^\.+ (.+?)\s*$", line)
        if match:
            name = os.path.normpath(os.path.join(entry["directory"], match[1]))
            if name in affected:
                dependencies.add(name)
        else:
            lines.append(line)
    if entry["file"] in affected:
        dependencies.add(entry["file"])
    return "".join(lines), sorted(dependencies)


def check(entry, args):
    source = Path(entry["file"])
    filename = str(source.relative_to(ROOT))
    context = entry.get("context", "linux")
    output = args.output / context / filename.replace("/", "__")
    output.parent.mkdir(parents=True, exist_ok=True)
    fixes = output.with_suffix(output.suffix + ".yaml")
    primary = output.with_suffix(output.suffix + ".primary.log")
    primary_fixes = output.with_suffix(output.suffix + ".primary.yaml")
    for previous in (fixes, primary, primary_fixes):
        previous.unlink(missing_ok=True)
    command = [
        getattr(args, "clang_tidy", TIDY),
        f"--load={STYLE_PLUGIN}",
        "-p",
        entry.get("database", str(args.output)),
        "--config-file=" + str(ROOT / ".clang-tidy"),
        "--header-filter=" + header_filter(),
        "--exclude-header-filter=" + EXCLUDED_HEADERS,
        "--export-fixes=" + str(fixes),
        str(source),
    ]
    if getattr(args, "checks", None):
        command.insert(1, f"--checks={args.checks}")
    verifier = getattr(args, "reflection_verifier", None)
    trace = verifier and "-freflection" in entry.get("arguments", [])

    def invoke(executable, *, trace_includes=False):
        invocation = [str(executable), *command[1:]]
        if str(executable) != TIDY:
            if getattr(args, "host_triple", None) and context.startswith("linux"):
                invocation.insert(1, f"--extra-arg-before=--target={args.host_triple}")
            if getattr(args, "resource_directory", None):
                invocation.insert(1, f"--extra-arg-before=-resource-dir={args.resource_directory}")
        if trace_includes:
            invocation.insert(1, "--extra-arg-before=-H")
        return run_command(invocation, entry["directory"], args.timeout)

    executable = command[0]
    code, log, tidy_seconds = invoke(executable, trace_includes=trace)
    dependencies = []
    if trace:
        log, dependencies = include_trace(log, entry, args.reflection_sources)
    attempts = [{"tool": str(executable), "exit_code": code, "seconds": tidy_seconds}]
    if verifier and (code or dependencies or classify(code, log) != "parsed" or collect_diagnostics(log)):
        primary.write_text(log)
        if fixes.is_file():
            fixes.replace(primary_fixes)
        attempts[0]["log"] = str(primary.relative_to(args.output))
        attempts[0]["status"] = classify(code, log)
        code, log, seconds = invoke(verifier)
        tidy_seconds += seconds
        attempts.append({"tool": str(verifier), "exit_code": code, "seconds": seconds})
    with OUTPUT_LOCK:
        print(log, end="", flush=True)
    output.with_suffix(output.suffix + ".log").write_text(log)
    blockers = sorted(
        {
            line.strip()
            for line in log.splitlines()
            if "[clang-diagnostic-error]" in line or ("error:" in line and "[clang-diagnostic-" in line)
        }
    )
    return {
        "file": filename,
        "context": context,
        "status": classify(code, log),
        "exit_code": code,
        "tidy_seconds": tidy_seconds,
        "attempts": attempts,
        "reflection_dependencies": dependencies,
        "blockers": blockers,
        "diagnostics": collect_diagnostics(log),
    }


def run_inside(args):
    try:
        prepare_reflection_headers(args.output)
    except (OSError, ValueError) as error:
        print(f"Clang-tidy reflection setup failed: {error}", file=sys.stderr)
        return 2
    executable = getattr(args, "clang_tidy", TIDY)
    verifier = getattr(args, "reflection_verifier", None)
    if verifier:
        args.reflection_sources = reflection_sources()
    if str(executable) != TIDY or verifier:
        args.host_triple = subprocess.check_output([COMPILER, "-dumpmachine"], text=True).strip()
        args.resource_directory = subprocess.check_output(
            [COMPILER, "-print-resource-dir"], text=True
        ).strip()
    version = subprocess.check_output([executable, "--version"], text=True).strip()
    for tool in filter(None, (executable, verifier)):
        verification = subprocess.run(
            [tool, f"--load={STYLE_PLUGIN}", "--verify-config", f"--config-file={ROOT / '.clang-tidy'}"],
            capture_output=True,
            text=True,
            check=False,
        )
        if verification.returncode:
            print(verification.stdout + verification.stderr, file=sys.stderr)
            return 2
    entries = json.loads((args.output / "analysis.json").read_text())
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        reports = list(pool.map(lambda entry: check(entry, args), entries))
    return write_report(args, reports, version)


def write_report(args, reports, version):
    executable = getattr(args, "clang_tidy", TIDY)
    verifier = getattr(args, "reflection_verifier", None)
    parsed = [report for report in reports if report["status"] == "parsed"]
    unique = {}
    for report in parsed:
        for diagnostic in report["diagnostics"]:
            unique[json.dumps(diagnostic, sort_keys=True)] = diagnostic
    findings = sorted(unique.values(), key=lambda item: (item["file"], item["line"], item["checks"]))
    partial = {}
    for report in reports:
        if report["status"] != "blocked":
            continue
        for diagnostic in report["diagnostics"]:
            key = json.dumps(diagnostic, sort_keys=True)
            if key not in unique:
                partial[key] = diagnostic

    def formatted(items):
        return (
            "\n".join(
                f"{item['file']}:{item['line']}:{item['column']}: {item['message']} [{item['checks']}]"
                for item in items
            )
            + "\n"
        )

    findings_text = formatted(findings)
    (args.output / "findings.txt").write_text(findings_text)
    (args.output / "partial-findings.txt").write_text(
        "REVIEW ONLY: these files did not parse successfully; diagnostics can be misleading.\n"
        + formatted(partial.values())
    )
    blocked = [report for report in reports if report["status"] == "blocked"]
    failures = [report for report in reports if report["status"] == "tool-failure"]
    summary = (
        f"Clang-tidy: {len(parsed)}/{len(reports)} translation units fully parsed; "
        f"{len(blocked)} blocked; {len(failures)} tool failures.\n"
        f"{len(findings)} unique first-party findings in fully parsed units.\n"
        f"{len(partial)} additional diagnostics from blocked units (review only).\n"
        f"Coverage: {'PARTIAL' if blocked or failures else 'COMPLETE'}. "
        f"Mode: {'strict' if args.strict else 'partial coverage accepted'}.\n"
    )
    unmatched = [report for report in parsed if report.get("exit_code") and not report["diagnostics"]]
    if unmatched:
        summary += "Nonzero analyzer results without a first-party primary location are in these logs.\n"
        summary += "".join(
            f"  {report['context']}/{report['file'].replace('/', '__')}.log\n" for report in unmatched
        )
    blocked_text = "\n".join(
        report["context"] + ": " + report["file"] + "\n  " + "\n  ".join(report["blockers"])
        for report in blocked
    )
    (args.output / "summary.txt").write_text(summary + "\nBlocked files:\n" + blocked_text + "\n")
    verifier_digest = None
    if verifier:
        with Path(verifier).open("rb") as binary:
            verifier_digest = hashlib.file_digest(binary, "sha256").hexdigest()
    (args.output / "report.json").write_text(
        json.dumps(
            {
                "image": IMAGE,
                "compiler": version,
                "clang_tidy": str(executable),
                "reflection_verifier": str(verifier) if verifier else None,
                "reflection_verifier_sha256": verifier_digest,
                "checks": getattr(args, "checks", None),
                "standard_library": "libstdc++",
                "reflection_headers": "Clang/P2996; libstdc++ wrappers and access-context current_function",
                "scope": [str(directory.relative_to(ROOT)) for directory in SOURCE_ROOTS],
                "excluded_directories": list(EXCLUDED_DIRECTORIES),
                "coverage": "partial" if blocked or failures else "complete",
                "findings": findings,
                "partial_findings": list(partial.values()),
                "files": reports,
            },
            indent=2,
        )
        + "\n"
    )
    return exit_status(reports, findings, args.strict)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--clang-tidy",
        type=Path,
        default=Path(TIDY),
        help="use a compatible pinned-ABI executable inside the project or the lint container",
    )
    parser.add_argument(
        "--reflection-verifier",
        type=Path,
        help="recheck affected reflection contexts and every unsuccessful primary result with this pinned tool",
    )
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/debug-linux")
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    parser.add_argument(
        "--timeout", type=int, help="seconds per invocation (180 stock, 1200 with a verifier)"
    )
    parser.add_argument("--strict", action="store_true")
    parser.add_argument("--checks", help="Optional clang-tidy check filter for focused verification")
    parser.add_argument("--inside-container", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    args.build_dir = args.build_dir.resolve()
    args.output = args.build_dir / "clang-tidy"
    if (
        args.strict
        and not args.reflection_verifier
        and args.clang_tidy == Path(TIDY)
        and CACHED_VERIFIER.is_file()
    ):
        args.reflection_verifier = CACHED_VERIFIER
    if args.timeout is None:
        args.timeout = 1200 if args.reflection_verifier or args.clang_tidy != Path(TIDY) else 180
    if args.jobs < 1 or args.timeout < 1:
        parser.error("jobs and timeout must be positive")
    if args.inside_container:
        return run_inside(args)
    try:
        if not args.build_dir.is_relative_to(ROOT / "build"):
            raise ValueError("Use a build directory under the project's build/ directory")
        if not shutil.which("docker"):
            raise ValueError("Docker is required for the reflection-capable Pneumo toolchain")
        # Bootstrap the native declaration check against this exact compiler ABI.
        # The cached plugin is then loaded by the existing offline lint container.
        subprocess.run(["bash", str(ROOT / "scripts/clang-tidy/build-style-check.sh")], cwd=ROOT, check=True)
        args.output.mkdir(parents=True, exist_ok=True)
        for name in ("findings.txt", "partial-findings.txt", "summary.txt", "report.json"):
            (args.output / name).unlink(missing_ok=True)
        for stale in args.output.glob("*.preflight.log"):
            stale.unlink()
        includes = args.output / "system-include"
        includes.mkdir(exist_ok=True)
        # The Pneumo image has no ncurses development headers. Use the genuine
        # headers of the host Linux build, without importing host C++ headers.
        for name in ("curses.h", "ncurses_dll.h", "unctrl.h"):
            shutil.copyfile(Path("/usr/include") / name, includes / name)
        for name in ("SDL2", "epoxy", "glm", "assimp", "KHR", "GL"):
            shutil.copytree(Path("/usr/include") / name, includes / name, dirs_exist_ok=True)
        databases = [
            configure_database(args.output, f"stm32-{core}", ["--preset", f"giga-{core}-debug"])
            for core in ("io", "ui")
        ]
        for name, build in [("linux", args.build_dir), *databases]:
            if name != "stm32-io":
                generate_headers(args.output, name, build)
        arm_includes = arm_include_directories(databases[0][1])
        prepare_database(args.build_dir, args.output, databases, arm_includes)
        # Mount only header trees, never the host /usr over the image toolchain.
        mounts = [
            directory
            for directory in arm_includes
            if not any(directory != parent and directory.is_relative_to(parent) for parent in arm_includes)
        ]
        # A shared FetchContent cache can live outside the source-tree mount.
        # Expose only the external header trees used by each compilation database.
        for directory in [args.build_dir, *(build for _, build in databases)]:
            cache = (directory / "CMakeCache.txt").read_text()
            for path in re.findall(
                r"^FETCHCONTENT_SOURCE_DIR_(?:STDEXEC|GLAZE):PATH=(.+)$", cache, re.MULTILINE
            ):
                headers = (Path(path) / "include").resolve()
                if headers.is_dir() and not headers.is_relative_to(ROOT) and headers not in mounts:
                    mounts.append(headers)
        header_mounts = [
            argument
            for directory in mounts
            for argument in ("--mount", f"type=bind,src={directory},dst={directory},readonly")
        ]
        command = [
            "docker",
            "run",
            "--rm",
            "--pull=never",
            "--network=none",
            "--read-only",
            "--cap-drop=ALL",
            "--security-opt=no-new-privileges",
            "--tmpfs",
            "/tmp",
            "--user",
            f"{os.getuid()}:{os.getgid()}",
            "--mount",
            f"type=bind,src={ROOT},dst={ROOT},readonly",
            "--mount",
            f"type=bind,src={args.output},dst={args.output}",
            *header_mounts,
            "--workdir",
            str(ROOT),
            IMAGE,
            "python3",
            str(Path(__file__).resolve()),
            "--inside-container",
            "--build-dir",
            str(args.build_dir),
            "--jobs",
            str(args.jobs),
            "--timeout",
            str(args.timeout),
            "--clang-tidy",
            str(args.clang_tidy.resolve()),
        ]
        if args.reflection_verifier:
            command.extend(["--reflection-verifier", str(args.reflection_verifier.resolve())])
        if args.strict:
            command.append("--strict")
        if args.checks:
            command.append(f"--checks={args.checks}")
        return subprocess.run(command, check=False).returncode
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"Clang-tidy setup failed: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
