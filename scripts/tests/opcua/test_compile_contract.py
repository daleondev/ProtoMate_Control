"""The reflection contract must reject invalid catalogs at compile time."""

import json
import os
import shlex
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[3]


@pytest.fixture(scope='module')
def compiler():
    directory = Path(os.environ.get('PROTOMATE_BUILD', ROOT / 'build/debug-linux'))
    entries = json.loads((directory / 'compile_commands.json').read_text())
    entry = next(e for e in entries if e['file'].endswith('/catalog/Manifest.cpp'))
    command = shlex.split(entry['command']) if 'command' in entry else entry['arguments']
    result = []
    skip = False
    for arg in command:
        if skip:
            skip = False
            continue
        if arg == '-o':
            skip = True
            continue
        if arg in ('-c', entry['file']):
            continue
        result.append(arg)
    return result, entry['directory']


@pytest.mark.parametrize(
    'body,message',
    [
        (
            'struct X { [[= c::Variable{"Value","Missing physical meaning"}]] double value; };',
            'Numeric leaf requires',
        ),
        (
            'struct X { [[= c::Variable{"Velocity"}]] pnm::units::AngularVelocity velocity; };',
            'Quantity variables require an explicit engineering unit',
        ),
        (
            'struct X { [[= c::Variable{"Position"}]] std::array<pnm::units::Distance,3> position; };',
            'Quantity variables require an explicit engineering unit',
        ),
        (
            (
                'struct Feedback { [[= c::Variable{"Feedback", c::Quality::ObjectFeedback}]] bool valid; };'
                'struct X : Feedback {};'
            ),
            'Object feedback requires FEEDBACK_QUALITY on the owning object',
        ),
        (
            (
                'struct X { static constexpr auto FEEDBACK_QUALITY = c::Quality::ObjectFeedback;'
                '[[= c::Variable{"Feedback", c::Quality::ObjectFeedback}]] bool valid; };'
            ),
            'FEEDBACK_QUALITY must resolve to a concrete quality',
        ),
        (
            (
                'struct [[= c::Record{"Request"}]] R { [[= c::Field{"Length",c::Units::mm}]] double length; };'
                'struct X { [[= c::Method{"Run","Run"}]] static bool run(c::Call&, [[= c::Field{"Nested request"}]] R request); };'
            ),
            'requires bounds',
        ),
        (
            'struct X { [[= c::Method{"Run","Run"}]] static bool run(c::Call&, [[= c::Field{"Choice"}]] bool); };',
            'arguments require names',
        ),
        (
            'struct X { [[= c::Method{"Run","Run"}]] static bool run(c::Call&, [[= c::Field{"Choice"}]] bool result); };',
            'collides with generated',
        ),
        (
            (
                'struct [[= c::Record{"Request"}]] R { [[= c::Field{"Wrong dimension",c::Units::s}]] pnm::units::Distance length; };'
                'struct X { [[= c::Variable{"Value","Record"}]] R value; };'
            ),
            'engineering unit disagree',
        ),
        (
            (
                'struct [[= c::Record{"Same"}]] A { [[= c::Field{"First"}]] bool a; };'
                'struct [[= c::Record{"Same"}]] B { [[= c::Field{"Second"}]] bool b; };'
                'struct X { [[= c::Variable{"A","A"}]] A a; [[= c::Variable{"B","B"}]] B b; };'
            ),
            'share a public DataType identity',
        ),
        (
            'struct X { [[= c::Variable{"Same","A"}]] bool a; [[= c::Variable{"Same","B"}]] bool b; };',
            'Duplicate OPC UA node identity',
        ),
        ('struct X { [[= c::Variable{"Position",c::Units::mm}]] float position; };', 'Unsupported OPC UA'),
        (
            'struct X { [[= c::Variable{"Flags",c::Role::Flags}]] std::uint16_t flags; };',
            'Unsupported OPC UA',
        ),
        (
            'struct X { [[= c::Variable{"Invalid string unit",c::Units::mm}]] std::array<char,10> label; };',
            'Units and bounds may only describe numeric leaves',
        ),
        (
            'struct X { [[= c::Variable{"Measured"}]] bool ready; [[= c::Variable{"Ready","Other"}]] bool other; };',
            'Duplicate OPC UA node identity',
        ),
        (
            'enum class LocalState { Idle }; struct X { [[= c::Variable{"State"}]] LocalState state; };',
            'Exported enums require a stable public identity',
        ),
        (
            (
                'struct X { [[= c::Method{"Run"}]] static bool run(c::CommandCall&, '
                '[[= c::Field{"Choice"}]] bool generation); };'
            ),
            'Duplicate OPC UA method argument identity',
        ),
    ],
)
def test_invalid_schema_does_not_compile(compiler, tmp_path, body, message):
    source = tmp_path / 'invalid.cpp'
    source.write_text(
        '#include "ui/opcua/catalog/Schema.hpp"\nnamespace c=ui::opcua::catalog;\n'
        + body
        + '\nstatic_assert(c::valid_schema<X>());\n'
    )
    command, directory = compiler
    result = subprocess.run(
        [*command, '-fsyntax-only', str(source)],
        cwd=directory,
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert result.returncode != 0
    assert message in result.stderr, result.stderr


def test_explicit_unitless_quantity(compiler, tmp_path):
    source = tmp_path / 'unitless.cpp'
    source.write_text(
        '#include "ui/opcua/catalog/Schema.hpp"\nnamespace c = ui::opcua::catalog;\n'
        'struct X { [[= c::Variable{"Multiplier", c::Units::unitless}]] pnm::units::Unitless value; };\n'
        'static_assert(c::valid_schema<X>());\n'
        'static_assert(c::used_units<X>().size() == 1 && c::used_units<X>()[0] == c::Units::unitless);\n'
    )
    command, directory = compiler
    subprocess.run([*command, '-fsyntax-only', str(source)], cwd=directory, check=True, timeout=60)
